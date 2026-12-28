"""zelium in the tree of a newer Helium, as much of it as goes in without a conflict.

zelium's patches are written against the Helium it pins; some of them no longer apply to a newer
Helium until someone ports them. Every file that zelium changes and that the port will leave as it
is should still be compiled the way the port will compile it, so that the first zelium build on
that Helium finds those compiles in the remote cache. So each series is applied file by file:

- all sections of all patches for one file go in with `patch --fuzz=0`, as the builds apply whole
  patches. A file of which one section does not apply is put back as Helium has it: half of
  zelium's changes to a file would match neither Helium nor the port.
- an overlay's files (zelium's chromium/, a platform's own) go in where Helium has no file of
  that name.
- with no_build_files, the sections for BUILD.gn, *.gni and *.gn files are left out, for when
  gn gen fails with them (a target that one file defines and another names, of which only one
  applied).

With a state directory, every file that apply() changes is copied there first, so that revert()
puts the tree back as Helium has it. The report says what went in and what did not.
"""

from __future__ import annotations

import json
import os
import shutil
import subprocess
from pathlib import Path, PurePosixPath

BUILD_FILE_SUFFIXES = ('BUILD.gn', '.gni', '.gn')


class WarmError(RuntimeError):
    """The warm-up cannot go on"""


def read_series(patches_dir):
    """The patch names of a quilt series, without comments; [] when there is no series file"""
    series = Path(patches_dir) / 'series'
    if not series.is_file():
        return []
    names = []
    for line in series.read_text(encoding='utf-8').splitlines():
        line = line.split('#', 1)[0].strip()
        if line:
            if not safe_path(line):
                raise WarmError(f'{series}: refusing the patch name {line!r}')
            names.append(line)
    return names


def lines_of(data):
    """The lines of data (bytes), each with its line feed: split at line feeds only"""
    start = 0
    while start < len(data):
        end = data.find(b'\n', start)
        end = len(data) if end < 0 else end + 1
        yield data[start:end]
        start = end


def sections(patch_data):
    """(path, data, plain) for each file of a git-style patch (bytes), in order

    plain is False for a section that is not a plain text change of one file (a rename, a binary
    patch, a quoted path); path then describes it. A preamble before the first file (a commit
    message) belongs to no file. A deletion is named by its --- line.
    """
    current = []
    path = None
    header = None

    def flush():
        if current:
            yield ((path if path is not None else f'(unsupported) {header}'), b''.join(current),
                   path is not None)

    for line in lines_of(patch_data):
        if line.startswith(b'diff --git '):
            yield from flush()
            current = [line]
            path = None
            header = line[11:].rstrip(b'\r\n').decode('utf-8', 'replace')
            continue
        if not current:
            continue
        current.append(line)
        if path is None and line.startswith(b'+++ '):
            target = line[4:].rstrip(b'\r\n').split(b'\t', 1)[0]
            if target.startswith(b'b/'):
                path = target[2:].decode('utf-8', 'surrogateescape')
            elif target == b'/dev/null':
                for prev in current:
                    if prev.startswith(b'--- a/'):
                        path = prev[6:].rstrip(b'\r\n').split(b'\t', 1)[0].decode(
                            'utf-8', 'surrogateescape')
    yield from flush()


def safe_path(path):
    """Whether path stays inside the tree: relative, no .., no drive or NUL, on any system"""
    if not path or '\0' in path or ':' in path or '\\' in path:
        return False
    pure = PurePosixPath(path)
    return not pure.is_absolute() and '..' not in pure.parts


def find_patch(patch_bin=None):
    """GNU patch: patch_bin when given, else the one on PATH"""
    found = patch_bin or shutil.which('patch')
    if not found or not Path(found).exists():
        raise WarmError(f'GNU patch not found: {patch_bin or "patch on PATH"}')
    return str(found)


def run_patch(patch_bin, tree, text, dry_run):
    # MSYS patch otherwise strips CR from hunks even when the source has CRLF.
    command = [patch_bin, '-p1', '--binary', '--forward', '--fuzz=0', '--no-backup-if-mismatch',
               '--batch', '-s', '-r', '-', '-d', str(tree)]
    if dry_run:
        command.append('--dry-run')
    return subprocess.run(command, input=text, capture_output=True, check=False).returncode == 0


def _is_file(path):
    return path.is_file() and not path.is_symlink()


class State:
    """Helium's copies of what apply() changed, so that revert() can put them back"""

    def __init__(self, tree, state_dir):
        self.tree = Path(tree)
        self.dir = Path(state_dir)
        self.orig = self.dir / 'orig'
        self.index_path = self.dir / 'index.json'
        self.index = {}
        if self.index_path.exists():
            self.index = json.loads(self.index_path.read_text(encoding='utf-8'))

    def save(self, path):
        """Keeps Helium's copy of path (once); records that path was absent if it was"""
        if path in self.index:
            return
        src = self.tree / path
        if _is_file(src):
            dst = self.orig / path
            dst.parent.mkdir(parents=True, exist_ok=True)
            shutil.copy2(src, dst)
            self.index[path] = 'file'
        elif src.exists() or src.is_symlink():
            raise WarmError(f'{path} is not a regular file')
        else:
            self.index[path] = 'absent'
        self.write()

    def restore(self, path):
        kind = self.index.get(path)
        dst = self.tree / path
        if kind == 'file':
            dst.parent.mkdir(parents=True, exist_ok=True)
            shutil.copy2(self.orig / path, dst)
        elif kind == 'absent' and (dst.is_file() or dst.is_symlink()):
            dst.unlink()

    def write(self):
        self.dir.mkdir(parents=True, exist_ok=True)
        tmp = self.index_path.with_suffix('.tmp')
        tmp.write_text(json.dumps(self.index, sort_keys=True), encoding='utf-8')
        os.replace(tmp, self.index_path)

    def revert_all(self):
        for path in sorted(self.index):
            if not safe_path(path):
                raise WarmError(f'{self.index_path} names the path {path!r}')
            self.restore(path)
        shutil.rmtree(self.dir, ignore_errors=True)


class _Undo:
    """Puts one file back after its sections failed: from the state, or from memory"""

    def __init__(self, tree, path, state):
        self.target, self.path, self.state = Path(tree) / path, path, state
        if state is not None:
            state.save(path)
            self.saved = None
        else:
            self.saved = self.target.read_bytes() if _is_file(self.target) else None

    def __call__(self):
        if self.state is not None:
            self.state.restore(self.path)
        elif self.saved is None:
            if self.target.is_file() or self.target.is_symlink():
                self.target.unlink()
        else:
            self.target.write_bytes(self.saved)


def apply_series(tree, patches_dir, label, report, *, patch_bin, state=None,
                 no_build_files=False):
    """One series, file by file; appends to report['applied'] and report['skipped']"""
    tree, patches_dir = Path(tree), Path(patches_dir)
    files, order = {}, []
    for name in read_series(patches_dir):
        for path, data, plain in sections((patches_dir / name).read_bytes()):
            if not plain:
                report['skipped'].append({'series': label, 'file': path, 'patches': [name],
                                          'why': 'not a plain change of one file'})
                continue
            if not safe_path(path):
                raise WarmError(f'{label}: {name} names the path {path!r}; refusing the path')
            if path not in files:
                files[path] = []
                order.append(path)
            files[path].append((name, data))

    for path in order:
        patches = [name for name, _ in files[path]]
        target = tree / path
        if no_build_files and path.endswith(BUILD_FILE_SUFFIXES):
            report['skipped'].append({'series': label, 'file': path, 'patches': patches,
                                      'why': 'build file'})
            continue
        if target.is_symlink() or (target.exists() and not target.is_file()):
            report['skipped'].append({'series': label, 'file': path, 'patches': patches,
                                      'why': 'not a regular file in the tree'})
            continue
        undo = _Undo(tree, path, state)
        failed = None
        for name, text in files[path]:
            if not (run_patch(patch_bin, tree, text, True)
                    and run_patch(patch_bin, tree, text, False)):
                failed = name
                break
        if failed:
            undo()
            report['skipped'].append({'series': label, 'file': path, 'patches': patches,
                                      'why': f'{failed} does not apply'})
        else:
            report['applied'].append({'series': label, 'file': path, 'patches': patches})


def copy_new_files(tree, overlay, label, report, *, state=None):
    """Copies an overlay's files where the tree has none of that name"""
    tree, overlay = Path(tree), Path(overlay)
    if not overlay.is_dir():
        return
    for source in sorted(overlay.rglob('*')):
        if not _is_file(source):
            continue
        rel = source.relative_to(overlay).as_posix()
        target = tree / rel
        if target.exists() or target.is_symlink():
            report['clashing'].append(f'{label}: {rel}')
            report['new_files_clashing'].append(rel)
            continue
        if state is not None:
            state.save(rel)
        target.parent.mkdir(parents=True, exist_ok=True)
        shutil.copy2(source, target)
        report['new_files'] += 1


def apply(tree, layers, *, state_dir=None, report_path=None, no_build_files=False,
          patch_bin=None):
    """Applies layers (label, patches directory, overlay directory or None), in order

    Returns the report: applied and skipped ({series, file, patches[, why]}), new_files (a
    count), clashing ('label: path') and new_files_clashing (paths), and the counts
    files_applied and files_skipped.
    """
    tree = Path(tree)
    state = None
    if state_dir is not None:
        state = State(tree, state_dir)
        if state.index:
            raise WarmError(f'{state_dir} holds an earlier apply; revert it first')
    patch_bin = find_patch(patch_bin)
    report = {'no_build_files': no_build_files, 'applied': [], 'skipped': [], 'clashing': [],
              'new_files_clashing': [], 'new_files': 0}
    for label, patches_dir, overlay in layers:
        if patches_dir is not None:
            apply_series(tree, patches_dir, label, report, patch_bin=patch_bin, state=state,
                         no_build_files=no_build_files)
        if overlay is not None:
            copy_new_files(tree, overlay, label, report, state=state)
    report['files_applied'] = len(report['applied'])
    report['files_skipped'] = len(report['skipped'])
    if report_path:
        report_path = Path(report_path)
        report_path.parent.mkdir(parents=True, exist_ok=True)
        report_path.write_text(json.dumps(report, indent=1, sort_keys=True) + '\n',
                               encoding='utf-8')
    print(f'zelium for the warm-up: {report["files_applied"]} patched files applied, '
          f'{report["files_skipped"]} left as Helium has them, {report["new_files"]} new files'
          f'{", build files left out" if no_build_files else ""}', flush=True)
    for item in report['skipped']:
        print(f'  skipped {item["series"]} {item["file"]}: {item["why"]}', flush=True)
    for item in report['clashing']:
        print(f'  not copied (Helium has it): {item}', flush=True)
    return report


def zelium_layers(zelium_dir, extra=()):
    """zelium's own layer, then extra ones (label, patches, overlay): what apply() takes"""
    zelium_dir = Path(zelium_dir)
    if not (zelium_dir / 'patches' / 'series').is_file():
        raise WarmError(f'no zelium checkout at {zelium_dir} (patches/series is missing)')
    return [('zelium', zelium_dir / 'patches', zelium_dir / 'chromium'), *extra]


def revert(tree, state_dir):
    """Puts every file apply() changed back as Helium has it, and removes the state"""
    State(tree, state_dir).revert_all()
