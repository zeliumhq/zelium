#!/usr/bin/env python3
"""Brings zelium's patches in a source tree up to date with the patches directory.

Reverses the patches applied last time (copies are kept in the state directory), applies the
current series, and puts back the modification time of every file whose content ended up the
same, so an incremental build only recompiles what really changed. If a patch fails, the tree is
returned to how it was. Patches apply without fuzz, as Helium's do: a hunk whose context has moved
is refused instead of landing near the place it was written for. The copies of what was applied
before are reversed with patch's default fuzz, since they may have gone in with it.

    sync_patches.py TREE PATCHES_DIR STATE_DIR
"""

import hashlib
import os
import shutil
import subprocess
import sys
from pathlib import Path


def read_series(patches_dir):
    series = patches_dir / 'series'
    if not series.is_file():
        return []
    names = []
    for line in series.read_text().splitlines():
        line = line.split('#', 1)[0].strip()
        if line:
            names.append(line)
    return names


def touched_files(patch_path):
    files = set()
    for line in patch_path.read_text(errors='replace').splitlines():
        for prefix in ('--- a/', '+++ b/'):
            if line.startswith(prefix):
                files.add(line[len(prefix):].split('\t', 1)[0])
    return files


def run_patch(tree, patch_path, reverse=False):
    cmd = ['patch', '-p1', '--no-backup-if-mismatch', '--reverse' if reverse else '--forward', '-s',
           '-d', str(tree), '-i', str(patch_path)]
    if not reverse:
        cmd.append('--fuzz=0')
    # patch applies the hunks that fit even when others fail, and the failed patch is not among
    # the ones reversed afterwards: a dry run first keeps such a patch out of the tree entirely.
    for attempt in (cmd + ['--dry-run'], cmd):
        result = subprocess.run(attempt, capture_output=True, text=True, check=False)
        if result.returncode != 0:
            sys.stderr.write(result.stdout + result.stderr)
            return False
    return True


def snapshot(tree, files):
    state = {}
    for name in files:
        path = tree / name
        if path.is_file():
            state[name] = (hashlib.sha256(path.read_bytes()).digest(), path.stat().st_mtime_ns)
    return state


def apply_all(tree, patches_dir, names):
    """Applies names in order; on failure reverses the ones applied and returns the failed name"""
    applied = []
    for name in names:
        if not run_patch(tree, patches_dir / name):
            for done in reversed(applied):
                run_patch(tree, patches_dir / done, reverse=True)
            return name
        applied.append(name)
    return None


def main():
    if len(sys.argv) != 4:
        sys.exit(__doc__)
    tree, patches_dir, state_dir = (Path(arg) for arg in sys.argv[1:])

    old_names = read_series(state_dir)
    new_names = read_series(patches_dir)
    old = {name: (state_dir / name).read_bytes() for name in old_names}
    new = {name: (patches_dir / name).read_bytes() for name in new_names}
    if old_names == new_names and old == new:
        print('zelium patches are up to date')
        return

    files = set()
    for name in old_names:
        files |= touched_files(state_dir / name)
    for name in new_names:
        files |= touched_files(patches_dir / name)
    before = snapshot(tree, files)

    for name in reversed(old_names):
        if not run_patch(tree, state_dir / name, reverse=True):
            sys.exit(f'could not reverse {name}; the tree needs a look')

    failed = apply_all(tree, patches_dir, new_names)
    if failed:
        if apply_all(tree, state_dir, old_names):
            sys.exit(f'{failed} does not apply, and the old patches no longer apply either')
        sys.exit(f'{failed} does not apply; the tree is unchanged')

    # Keep the timestamps of files that ended up with the same content.
    after = snapshot(tree, files)
    for name, (digest, mtime_ns) in before.items():
        if name in after and after[name][0] == digest:
            os.utime(tree / name, ns=(mtime_ns, mtime_ns))

    shutil.rmtree(state_dir, ignore_errors=True)
    state_dir.mkdir(parents=True)
    for name in new_names:
        (state_dir / name).parent.mkdir(parents=True, exist_ok=True)
        (state_dir / name).write_bytes(new[name])
    (state_dir / 'series').write_text(''.join(f'{name}\n' for name in new_names))
    changed = sorted(name for name in files if before.get(name, (None, ))[0] != after.get(
        name, (None, ))[0])
    print(f'applied {len(new_names)} zelium patches; {len(changed)} files changed')
    for name in changed:
        print(f'  {name}')


if __name__ == '__main__':
    main()
