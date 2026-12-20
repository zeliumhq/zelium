"""SHA-256 digests that bind a file, or a set of files, from the job that made it to the job that
uses it.

Jobs hand files to each other as artifacts, and any job of the run can upload an artifact of the
same name. A job output cannot be changed by another job, so the job that makes a file reports its
digest as an output, and the job that downloads the artifact checks the file against that digest
before it unpacks, loads, signs or attests anything (a manifest, a build tree's archive, a Docker
image's tarball, a set of packages).

A set of files has one digest too: the SHA-256 of its manifest, one line per regular file,

    <sha256 in hex>  <path relative to the set's directory, with / between names>

sorted by path, in UTF-8, each line ending in a newline (the format of sha256sum). Checking a set
checks the exact set: a missing file, an extra one, a symbolic link (or any other reparse point),
a special file or a path that climbs out of the directory fails it as surely as a wrong digest.

    python3 ci/zelium_ci artifact hash FILE [--output NAME]
    python3 ci/zelium_ci artifact hash PATH... [--base DIR] [--output NAME] [--manifest-file FILE]
    python3 ci/zelium_ci artifact verify --expected-sha256 HEX FILE
    python3 ci/zelium_ci artifact verify-set --dir DIR
        (--expected-sha256 HEX [--manifest FILE] | --manifest FILE)

`hash` of one regular file prints that file's digest; of a directory or of several paths, the
set's (with --manifest-file, the manifest as well: JSON when its name ends in .json, else
sha256sum's format). The digest is the last line on stdout, and --output writes it to that step
output. `verify` and `verify-set` exit 0 when everything matches and 1 when anything does not.
"""

from __future__ import annotations

import argparse
import dataclasses
import hashlib
import json
import os
import re
import stat
import sys

from . import gha

DIGEST = re.compile(r'[0-9a-f]{64}')
FORMAT = 'zelium-sha256-set-1'
CHUNK = 1 << 20
# The manifest line of sha256sum's text mode: digest, two spaces, path.
_LINE = re.compile(r'([0-9a-f]{64})  (.+)')
# Windows' reparse points (symbolic links, junctions, mount points): never part of a set.
_REPARSE_POINT = getattr(stat, 'FILE_ATTRIBUTE_REPARSE_POINT', 0x400)
# Characters no path of a set may hold: control characters, and those Windows refuses or reads as
# a drive or a stream (:) or a separator (\).
_BAD_CHARS = re.compile(r'[\x00-\x1f\x7f\\:*?"<>|]')


class ArtifactError(Exception):
    """A file or a set of files that is not what the digest says, or that cannot be read as one"""


def check_digest(value, what='digest'):
    """value as a lowercase SHA-256 hex digest; ArtifactError when it is not one"""
    digest = str(value or '').strip().lower()
    if not DIGEST.fullmatch(digest):
        raise ArtifactError(f'the {what} is not a SHA-256 digest: {value!r}')
    return digest


def check_name(name):
    """name, if it is a safe relative path of a set: / between names, none empty, ., .., or with
    a character Windows does not keep (trailing dots and spaces included)"""
    if not isinstance(name, str) or not name or name.startswith('/'):
        raise ArtifactError(f'not a relative path: {name!r}')
    if _BAD_CHARS.search(name):
        raise ArtifactError(f'a path with a character that is not allowed: {name!r}')
    for part in name.split('/'):
        if part in ('', '.', '..') or part != part.rstrip('. '):
            raise ArtifactError(f'not a plain relative path: {name!r}')
    return name


def _is_link(info):
    return stat.S_ISLNK(info.st_mode) or bool(
        getattr(info, 'st_file_attributes', 0) & _REPARSE_POINT)


def _lstat(path):
    try:
        return os.lstat(path)
    except FileNotFoundError:
        raise ArtifactError(f'{path}: no such file') from None
    except OSError as error:
        raise ArtifactError(f'{path}: {error.strerror or error}') from None


def regular_file(path):
    info = _lstat(path)
    if _is_link(info):
        raise ArtifactError(f'{path} is a symbolic link or another reparse point')
    if not stat.S_ISREG(info.st_mode):
        raise ArtifactError(f'{path} is not a regular file')
    return info


def file_sha256(path):
    """The SHA-256 digest of the file at path, read in chunks: it may be gigabytes"""
    digest = hashlib.sha256()
    with open(path, 'rb') as file:
        for chunk in iter(lambda: file.read(CHUNK), b''):
            digest.update(chunk)
    return digest.hexdigest()


def _walk(directory, prefix=''):
    """{relative path: absolute path} of every regular file under directory, links refused"""
    found = {}
    try:
        entries = sorted(os.scandir(directory), key=lambda entry: entry.name)
    except OSError as error:
        raise ArtifactError(f'{directory}: {error.strerror or error}') from None
    for entry in entries:
        name = check_name(prefix + entry.name)
        info = entry.stat(follow_symlinks=False)
        if _is_link(info) or entry.is_symlink():
            raise ArtifactError(f'{entry.path} is a symbolic link or another reparse point')
        if stat.S_ISDIR(info.st_mode):
            found.update(_walk(entry.path, name + '/'))
        elif stat.S_ISREG(info.st_mode):
            found[name] = entry.path
        else:
            raise ArtifactError(f'{entry.path} is neither a regular file nor a directory')
    return found


def list_files(paths, base=None):
    """{relative path: file} of a set: each directory's files by their paths under it, each file
    by its name; with base, everything by its path under base. ArtifactError for links, special
    files, paths outside base, and two files of one name."""
    files = {}

    def add(name, path):
        name = check_name(name)
        if name in files:
            raise ArtifactError(f'two files would be {name!r} in the set: {files[name]} and {path}')
        files[name] = path

    root = os.path.abspath(base) if base is not None else None
    if root is not None and not stat.S_ISDIR(_lstat(root).st_mode):
        raise ArtifactError(f'{base} is not a directory')
    for path in paths:
        path = os.fspath(path)
        info = _lstat(path)
        if _is_link(info):
            raise ArtifactError(f'{path} is a symbolic link or another reparse point')
        if root is not None:
            relative = os.path.relpath(os.path.abspath(path), root)
            if relative == os.curdir:
                relative = ''
            elif relative == os.pardir or relative.startswith(os.pardir + os.sep) \
                    or os.path.isabs(relative):
                raise ArtifactError(f'{path} is not under {base}')
            relative = relative.replace(os.sep, '/')
        else:
            relative = '' if stat.S_ISDIR(info.st_mode) else os.path.basename(path)
        if stat.S_ISDIR(info.st_mode):
            for name, file in _walk(path, relative + '/' if relative else '').items():
                add(name, file)
        elif stat.S_ISREG(info.st_mode):
            add(relative, path)
        else:
            raise ArtifactError(f'{path} is neither a regular file nor a directory')
    return files


@dataclasses.dataclass(frozen=True)
class FileSet:
    """A set of files by their relative paths, with their SHA-256 digests"""

    digests: dict

    def manifest(self):
        """The set's manifest in sha256sum's format, sorted by path"""
        return ''.join(f'{self.digests[name]}  {name}\n' for name in sorted(self.digests))

    @property
    def digest(self):
        """The set's digest: the SHA-256 of its manifest"""
        return hashlib.sha256(self.manifest().encode('utf-8')).hexdigest()

    def to_json(self):
        return json.dumps({'format': FORMAT, 'sha256': self.digest,
                           'files': {name: self.digests[name] for name in sorted(self.digests)}},
                          indent=2) + '\n'

    def __len__(self):
        return len(self.digests)


def hash_set(paths, base=None):
    """The FileSet of paths (see list_files)"""
    return FileSet({name: file_sha256(path) for name, path in list_files(paths, base).items()})


def parse_manifest(text):
    """A FileSet from a manifest in sha256sum's format or as JSON; ArtifactError for anything
    malformed: a bad line or path, a path twice, a JSON digest that is not its files'"""
    if text.lstrip().startswith('{'):
        try:
            data = json.loads(text)
        except ValueError as error:
            raise ArtifactError(f'the manifest is not valid JSON: {error}') from None
        if not isinstance(data, dict) or data.get('format') != FORMAT \
                or not isinstance(data.get('files'), dict):
            raise ArtifactError(f'the manifest is not a {FORMAT} manifest')
        digests = {}
        for name, digest in data['files'].items():
            digests[check_name(name)] = check_digest(digest, f'digest of {name!r}')
        files = FileSet(digests)
        if 'sha256' in data and data['sha256'] != files.digest:
            raise ArtifactError("the manifest's sha256 is not the digest of its files")
        return files
    digests = {}
    for number, line in enumerate(text.split('\n'), 1):
        if not line:
            continue
        match = _LINE.fullmatch(line.rstrip('\r'))
        if not match:
            raise ArtifactError(f'line {number} of the manifest is not "<sha256>  <path>"')
        name = check_name(match[2])
        if name in digests:
            raise ArtifactError(f'the manifest lists {name!r} twice')
        digests[name] = match[1]
    return FileSet(digests)


def read_manifest(path):
    try:
        with open(path, encoding='utf-8', newline='') as file:
            return parse_manifest(file.read())
    except (OSError, UnicodeDecodeError) as error:
        raise ArtifactError(f'{path}: cannot read the manifest: {error}') from None


def write_manifest(files, path):
    """Writes the manifest of files to path: JSON when it ends in .json, else sha256sum's format"""
    text = files.to_json() if str(path).lower().endswith('.json') else files.manifest()
    with open(path, 'w', encoding='utf-8', newline='\n') as file:
        file.write(text)


def verify_file(path, expected):
    """Returns path's digest if it is a regular file with the expected SHA-256, else raises
    ArtifactError"""
    expected = check_digest(expected, 'expected digest')
    regular_file(path)
    actual = file_sha256(path)
    if actual != expected:
        raise ArtifactError(f'{path} has SHA-256 {actual}, not {expected}')
    return actual


def _limited(names, limit=20):
    names = sorted(names)
    shown = ', '.join(names[:limit])
    return shown + (f' and {len(names) - limit} more' if len(names) > limit else '')


def verify_set(directory, expected=None, manifest=None):
    """Checks that directory holds exactly the files of a set, with their digests

    expected: the set's digest (as its job reported it); manifest: the set's FileSet (from a file
    that came with the artifact, which says which file differs). With both, the manifest must be
    the one of that digest. Returns the FileSet of directory; raises ArtifactError otherwise.
    """
    if expected is None and manifest is None:
        raise ArtifactError('nothing to check the files against: give a digest or a manifest')
    if expected is not None:
        expected = check_digest(expected, 'expected digest')
        if manifest is not None and manifest.digest != expected:
            raise ArtifactError(f'the manifest is of the set {manifest.digest}, not {expected}')
    info = _lstat(directory)
    if _is_link(info) or not stat.S_ISDIR(info.st_mode):
        raise ArtifactError(f'{directory} is not a directory')
    files = list_files([directory])
    if manifest is not None:
        missing = set(manifest.digests) - set(files)
        extra = set(files) - set(manifest.digests)
        problems = []
        if missing:
            problems.append(f'missing: {_limited(missing)}')
        if extra:
            problems.append(f'not in the set: {_limited(extra)}')
        if problems:
            raise ArtifactError(f'{directory} does not hold the set\'s files '
                                f'({"; ".join(problems)})')
    actual = FileSet({name: file_sha256(path) for name, path in files.items()})
    if manifest is not None:
        differ = [name for name, digest in manifest.digests.items()
                  if digest != actual.digests[name]]
        if differ:
            raise ArtifactError(f'{directory}: other contents than the set\'s: {_limited(differ)}')
    if expected is not None and actual.digest != expected:
        raise ArtifactError(f'{directory} holds the set {actual.digest} ({len(actual)} files), '
                            f'not {expected}')
    return actual


def _parser():
    parser = argparse.ArgumentParser(prog='artifact', description=__doc__.split('\n\n', 1)[0])
    commands = parser.add_subparsers(dest='command', required=True)
    p = commands.add_parser('hash', help="a file's digest, or a set's")
    p.add_argument('paths', nargs='+', metavar='PATH')
    p.add_argument('--base', help="name a set's files by their paths under this directory")
    p.add_argument('--output', help='the step output to write the digest to')
    p.add_argument('--manifest-file', help="write the set's manifest here (.json: as JSON)")
    p.add_argument('--set', action='store_true', help='a set even of one file')
    p = commands.add_parser('verify', help='check a file against its digest')
    p.add_argument('file')
    p.add_argument('--expected-sha256', required=True)
    p = commands.add_parser('verify-set', help='check a directory against a set')
    p.add_argument('--dir', required=True)
    p.add_argument('--expected-sha256', help="the set's digest")
    p.add_argument('--manifest', help="the set's manifest")
    return parser


def main(argv=None):
    parser = _parser()
    args = parser.parse_args(argv)
    if getattr(args, 'output', None) and not gha._OUTPUT_NAME.fullmatch(args.output):
        parser.error(f'not a step output name: {args.output!r}')
    try:
        if args.command == 'hash':
            single = (len(args.paths) == 1 and not args.set and not args.base
                      and stat.S_ISREG(_lstat(args.paths[0]).st_mode))
            if single:
                regular_file(args.paths[0])
                digest = file_sha256(args.paths[0])
                print(f'{digest}  {os.path.basename(args.paths[0])}', file=sys.stderr)
            else:
                files = hash_set(args.paths, args.base)
                sys.stderr.write(files.manifest())
                digest = files.digest
                print(f'set of {len(files)} file{"" if len(files) == 1 else "s"}: {digest}',
                      file=sys.stderr)
                if args.manifest_file:
                    write_manifest(files, args.manifest_file)
            if args.manifest_file and single:
                write_manifest(hash_set(args.paths), args.manifest_file)
            print(digest, flush=True)
            if args.output:
                gha.set_output(args.output, digest)
        elif args.command == 'verify':
            verify_file(args.file, args.expected_sha256)
            print(f'{args.file}: verified', file=sys.stderr)
        else:
            manifest = read_manifest(args.manifest) if args.manifest else None
            files = verify_set(args.dir, args.expected_sha256, manifest)
            print(f'{args.dir}: verified, {len(files)} file{"" if len(files) == 1 else "s"} '
                  f'({files.digest})', file=sys.stderr)
    except ArtifactError as error:
        gha.error(str(error), title='SECURITY: artifact check failed'
                  if args.command != 'hash' else None)
        return 1
    return 0
