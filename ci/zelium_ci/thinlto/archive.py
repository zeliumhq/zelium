"""The ThinLTO cache archive: tar in zstd, a metadata member first, then lld's cache entries.

    zelium-thinlto.json   {"format", "slot", "salt", "entries", "bytes"}, sorted keys
    llvmcache-<KEY>       one regular file per entry, mode 0644, owner 0, time 0

read() streams an archive and checks it on the way: a regular file of at most MAX_ARCHIVE bytes;
the metadata first, of the expected format and slot; then only regular files named as lld names
its entries (no directory, link, device or path: the name pattern has no separator), each once, as
many and as big as the metadata says; then tar's end-of-archive blocks and nothing after them but
NUL padding; and zstd must decompress the whole file without an error, its checksums included. So
an archive that was cut short, has bytes appended or holds a second frame is refused, not taken
for the part of it that reads well. An entry is handed on as a stream; extract() writes each to a
new file (O_EXCL, O_NOFOLLOW) in a fresh directory, so nothing in an archive can write outside it
or over anything.

Both platforms write this layout; only the format name differs (zelium-thinlto-1 on Linux,
zelium-thinlto-win-1 on Windows), and each reads its own.
"""

from __future__ import annotations

import json
import os
import re
import shutil
import stat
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
# What may follow the last entry: tar's two end-of-archive blocks and the padding of its last
# record (tarfile.RECORDSIZE), all NUL.
END_BLOCKS = 2 * tarfile.BLOCKSIZE
MAX_TAIL = 1 << 20
# What a slot holds after a check found that its cache changed a build's output: builds take it
# for "no cache". RESET_MARKER alone is the marker of old, which nobody signed; reset_marker(slot)
# is the one the publishing job attests, bound to the slot it resets.
RESET_MARKER = b'zelium-thinlto-reset-1'
_SLOT = re.compile(rb'[A-Za-z0-9_.-]{1,64}')
_BOUND_MARKER = re.compile(rb'zelium-thinlto-reset-1 slot=([A-Za-z0-9_.-]{1,64})\n')
MAX_MARKER = len(RESET_MARKER) + len(b' slot=') + 64 + 1


def tarinfo(name, size):
    info = tarfile.TarInfo(name)
    info.size = size
    info.mode = 0o644
    info.mtime = 0
    info.uid = info.gid = 0
    info.uname = info.gname = ''
    return info


class _Tracked:
    """A stream that counts what was read from it, and where its last byte other than NUL was"""

    def __init__(self, stream):
        self.stream, self.size, self.data_end = stream, 0, 0

    def read(self, size=-1):
        chunk = self.stream.read(size)
        if chunk:
            data = len(chunk.rstrip(b'\0'))
            if data:
                self.data_end = self.size + data
            self.size += len(chunk)
        return chunk

    def drain(self, limit):
        """Reads to the end; False when there is more than limit bytes in all"""
        while self.read(1 << 16):
            if self.size > limit:
                return False
        return True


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


def _check_file(archive):
    try:
        info = os.lstat(archive)
    except OSError as error:
        raise Refused(f'{archive}: {error.strerror or error}') from error
    if not stat.S_ISREG(info.st_mode):
        raise Refused(f'{archive} is not a regular file')
    if info.st_size > MAX_ARCHIVE:
        raise Refused(f'{archive} is {info.st_size} bytes, over {MAX_ARCHIVE}')


def read(archive, format_name, slot, on_meta=None, on_entry=None, zstd=('zstd',)):
    """Streams an archive and checks it on the way; returns its metadata

    on_meta(meta) may return False to stop after the metadata; on_entry(name, stream, size) gets
    each entry. Read to the end, the archive must end as tar does, with nothing but NUL padding
    after it, and zstd must have decompressed all of it without an error.
    """
    _check_file(archive)
    reader = subprocess.Popen([*zstd, '-q', '-d', '-c', '--', str(archive)],
                              stdout=subprocess.PIPE, stderr=subprocess.PIPE)
    stream = _Tracked(reader.stdout)
    try:
        with tarfile.open(fileobj=stream, mode='r|') as tar:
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
            # Where the block that ended the members starts: tarfile stops at an invalid header
            # or at the end of the data as well as at an end-of-archive block.
            end = tar.offset
        if not stream.drain(end + MAX_TAIL):
            raise Refused('the archive goes on after its end')
        reader.wait()
        failed = _zstd_failed(reader)
        if failed:
            raise Refused(f'zstd could not decompress all of the archive: {failed}')
        if stream.size < end + END_BLOCKS:
            raise Refused('the archive is cut short: it does not end as tar does')
        if stream.data_end > end:
            raise Refused('the archive holds data after its end')
        return meta
    except (tarfile.TarError, ValueError, UnicodeDecodeError) as error:
        # zstd's own message says more when it stopped first: a bad checksum, a cut frame.
        raise Refused(f'not a readable archive: {_zstd_failed(reader) or error}') from error
    finally:
        if reader.poll() is None:
            reader.kill()
        reader.wait()
        reader.stdout.close()
        reader.stderr.close()


def _zstd_failed(reader):
    """zstd's error when it exited by itself with one (before this process stopped reading),
    else ''"""
    status = reader.poll()
    if not status:
        return ''
    message = reader.stderr.read(4096).decode('utf-8', 'replace').strip().splitlines()
    return f'{message[-1] if message else "no message"} (exit {status})'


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


def reset_marker(slot):
    """The reset marker of slot (a ThinLTO cache slot), byte for byte: the same for every job
    that writes it, so that the bytes one job attests are the bytes another pushes"""
    encoded = str(slot).encode('ascii', 'replace')
    if not _SLOT.fullmatch(encoded):
        raise Refused(f'invalid slot {slot!r} for a reset marker')
    return RESET_MARKER + b' slot=' + encoded + b'\n'


def reset_marker_slot(path):
    """What reset marker the file a slot held is: None when it is none (an archive, or nothing
    readable), '' for the unbound marker of old, else the slot a bound marker names"""
    try:
        if os.path.getsize(path) > MAX_MARKER:
            return None
        with os.fdopen(open_regular(path), 'rb') as stream:
            data = stream.read(MAX_MARKER + 1)
    except (OSError, Refused):
        return None
    if data == RESET_MARKER:
        return ''
    match = _BOUND_MARKER.fullmatch(data)
    return match[1].decode('ascii') if match else None


def is_reset_marker(path):
    """Whether the file a slot held is a reset marker (of old, or bound to a slot), not an
    archive"""
    return reset_marker_slot(path) is not None
