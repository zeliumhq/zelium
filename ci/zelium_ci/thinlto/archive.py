"""The ThinLTO cache archive: tar in zstd, a metadata member first, then lld's cache entries.

    zelium-thinlto.json   {"format", "slot", "salt", "entries", "bytes"}, sorted keys
    llvmcache-<KEY>       one regular file per entry, mode 0644, owner 0, time 0

read() streams an archive and checks it on the way: the metadata first, of the expected format
and slot; then only regular files named as lld names its entries (no directory, link, device or
path: the name pattern has no separator), each once, as many and as big as the metadata says. An
entry is handed on as a stream; extract() writes each to a new file (O_EXCL, O_NOFOLLOW) in a
fresh directory, so nothing in an archive can write outside it or over anything.

Both platforms write this layout; only the format name differs (zelium-thinlto-1 on Linux,
zelium-thinlto-win-1 on Windows), and each reads its own.
"""

from __future__ import annotations

import json
import os
import re
import shutil
import subprocess
import tarfile
from pathlib import Path

from .files import Refused, open_regular

META = 'zelium-thinlto.json'
ENTRY = re.compile(r'llvmcache-[0-9A-Fa-f]{40,64}')
SALT = re.compile(r'[0-9a-f]{64}')
MAX_META = 64 << 10
# The biggest archive pack writes; the jobs that fetch one take none bigger.
MAX_ARCHIVE = 8 << 30
MAX_ENTRY = 4 << 30
MAX_TOTAL = 64 << 30
MAX_ENTRIES = 400000
# What a slot holds after a check found that its cache changed a build's output: builds take it
# for "no cache".
RESET_MARKER = b'zelium-thinlto-reset-1'


def tarinfo(name, size):
    info = tarfile.TarInfo(name)
    info.size = size
    info.mode = 0o644
    info.mtime = 0
    info.uid = info.gid = 0
    info.uname = info.gname = ''
    return info


class _Bytes:
    def __init__(self, data):
        self.data, self.offset = data, 0

    def read(self, size=-1):
        end = len(self.data) if size < 0 else self.offset + size
        chunk = self.data[self.offset:end]
        self.offset += len(chunk)
        return chunk


def metadata(format_name, slot, salt_digest, entries, total):
    return json.dumps({
        'format': format_name,
        'slot': slot,
        'salt': salt_digest,
        'entries': entries,
        'bytes': total,
    }, sort_keys=True).encode() + b'\n'


def write(archive, format_name, slot, salt_digest, cache_dir, names, zstd=('zstd',)):
    """Writes the archive of the entries names of cache_dir; returns their total size"""
    cache_dir = Path(cache_dir)
    for name in names:
        if not ENTRY.fullmatch(name):
            raise Refused(f'{name!r} is not a cache entry')
    total = sum(os.lstat(cache_dir / name).st_size for name in names)
    meta = metadata(format_name, slot, salt_digest, len(names), total)
    archive = Path(archive)
    archive.parent.mkdir(parents=True, exist_ok=True)
    partial = archive.with_name(archive.name + '.partial')
    with open(partial, 'wb') as out:
        compressor = subprocess.Popen([*zstd, '-q', '-T0', '-3', '-c'], stdin=subprocess.PIPE,
                                      stdout=out)
        try:
            with tarfile.open(fileobj=compressor.stdin, mode='w|',
                              format=tarfile.PAX_FORMAT) as tar:
                tar.addfile(tarinfo(META, len(meta)), fileobj=_Bytes(meta))
                for name in names:
                    with os.fdopen(open_regular(cache_dir / name), 'rb') as stream:
                        size = os.fstat(stream.fileno()).st_size
                        tar.addfile(tarinfo(name, size), fileobj=stream)
        finally:
            compressor.stdin.close()
            if compressor.wait() != 0:
                raise Refused('zstd failed')
    partial.replace(archive)
    return total


def _check_meta(meta, format_name, slot):
    if not isinstance(meta, dict) or meta.get('format') != format_name:
        raise Refused(f'the archive is not {format_name}')
    if meta.get('slot') != slot:
        raise Refused(f'the archive is of slot {meta.get("slot")!r}, not {slot!r}')
    for key in ('entries', 'bytes'):
        if not isinstance(meta.get(key), int) or isinstance(meta.get(key), bool) or meta[key] < 0:
            raise Refused(f"the archive's {key} is not a count")
    if not SALT.fullmatch(str(meta.get('salt'))):
        raise Refused('the archive has no salt')
    if meta['entries'] > MAX_ENTRIES or meta['bytes'] > MAX_TOTAL:
        raise Refused('the archive is too big')


def read(archive, format_name, slot, on_meta=None, on_entry=None, zstd=('zstd',)):
    """Streams an archive and checks it on the way; returns its metadata

    on_meta(meta) may return False to stop after the metadata; on_entry(name, stream, size) gets
    each entry.
    """
    reader = subprocess.Popen([*zstd, '-q', '-d', '-c', '--', str(archive)],
                              stdout=subprocess.PIPE)
    try:
        with tarfile.open(fileobj=reader.stdout, mode='r|') as tar:
            meta = None
            seen = set()
            total = 0
            for member in tar:
                if meta is None:
                    if (member.name != META or not member.isreg() or member.issparse()
                            or member.size > MAX_META):
                        raise Refused(f'the archive does not start with {META}')
                    meta = json.loads(tar.extractfile(member).read())
                    _check_meta(meta, format_name, slot)
                    if on_meta is not None and on_meta(meta) is False:
                        return meta
                    continue
                if not member.isreg() or member.issparse() or not ENTRY.fullmatch(member.name):
                    raise Refused(f'unexpected member {member.name!r} in the archive')
                if member.name in seen:
                    raise Refused(f'{member.name} is twice in the archive')
                if member.size > MAX_ENTRY:
                    raise Refused(f'{member.name} is over {MAX_ENTRY} bytes')
                seen.add(member.name)
                total += member.size
                if len(seen) > meta['entries'] or total > meta['bytes']:
                    raise Refused('the archive holds more than its metadata says')
                if on_entry is not None:
                    on_entry(member.name, tar.extractfile(member), member.size)
            if meta is None:
                raise Refused('the archive is empty')
            if len(seen) != meta['entries'] or total != meta['bytes']:
                raise Refused('the archive holds less than its metadata says')
            return meta
    except (tarfile.TarError, ValueError, UnicodeDecodeError) as error:
        raise Refused(f'not a readable archive: {error}') from error
    finally:
        reader.stdout.close()
        reader.kill()
        reader.wait()


def extract(archive, format_name, slot, directory, accept_meta=None, zstd=('zstd',)):
    """Unpacks a checked archive's entries into directory, which must not exist yet

    accept_meta(meta) returning False stops after the metadata: nothing is unpacked. Returns the
    metadata. On any error the directory is removed again.
    """
    directory = Path(directory)
    directory.mkdir()
    flags = os.O_WRONLY | os.O_CREAT | os.O_EXCL

    def on_entry(name, stream, size):
        with os.fdopen(open_regular(directory / name, flags), 'wb') as out:
            shutil.copyfileobj(stream, out, 1 << 20)
            if out.tell() != size:
                raise Refused(f'{name} is cut short')

    try:
        return read(archive, format_name, slot, accept_meta, on_entry, zstd=zstd)
    except BaseException:
        shutil.rmtree(directory, ignore_errors=True)
        raise


def is_reset_marker(path):
    """Whether the file a slot held is the reset marker, not an archive"""
    try:
        if os.path.getsize(path) != len(RESET_MARKER):
            return False
        with os.fdopen(open_regular(path), 'rb') as stream:
            return stream.read(len(RESET_MARKER) + 1) == RESET_MARKER
    except (OSError, Refused):
        return False
