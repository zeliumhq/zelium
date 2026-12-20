"""The ThinLTO cache directory of a tree: which entries a build used, packing and restoring them.

lld keeps the native object it generated for each ThinLTO module in out/Default/thinlto-cache as
llvmcache-<KEY>. A link whose modules mostly did not change reads most of them from there.

Which entries go into the archive: mark() sets every entry's times two days back before a part
or stage builds; the link then moves the access time of each entry it reads (lld-link sets it
itself on Windows, OF_UpdateAtime; on Linux the kernel does, when the file system keeps access
times) and writes a new entry for each module it generates. note() (after a part or stage that
did not finish) and pack() (after the one that did) take the entries with a later time and add
them to zelium-thinlto-state.json, which the tree carries from one job to the next: the job that
links is not always the last. Without access times (noatime), nothing tells used entries from
unused ones, and pack takes them all.

restore() unpacks an archive whose salt is the tree's, and writes zelium-thinlto-base either way:
'restored <SHA-256 of the archive>' or 'cold', which every later job of the build reports, so
that the job that publishes the cache knows what the link started from.
"""

from __future__ import annotations

import json
import os
import shutil
import stat
import time
from pathlib import Path

from . import archive as archives
from . import salt as salts
from .files import (Refused, open_regular, read_regular, real_dir, regular, set_times,
                    sha256_file, write_text)

CACHE_DIR = 'thinlto-cache'
# In OUT_DIR, carried by the tree from job to job.
BASE_FILE = 'zelium-thinlto-base'
STATE_FILE = 'zelium-thinlto-state.json'
MAX_STATE = 64 << 20
# mark sets every entry's times this far back; an entry with a time after half of it was read or
# written since. Not further: lld prunes entries it has not read for a week (prune_after), and two
# links can run at the same time, so the one that ends first would delete entries that the other
# has yet to read.
MARK_BACK = 2 * 86400


def cache_entries(cache_dir):
    """Regular files of the cache directory named as lld names them, by name, with their stat

    Not DirEntry.stat(): on Windows that is the directory listing's copy of the times, which NTFS
    may not have brought up to date with the access time lld-link set on the file.
    """
    if not real_dir(cache_dir):
        return {}
    with os.scandir(cache_dir) as listing:
        names = [entry.name for entry in listing if archives.ENTRY.fullmatch(entry.name)]
    entries = {}
    for name in names:
        try:
            info = os.lstat(os.path.join(cache_dir, name))
        except FileNotFoundError:
            continue  # lld pruned it
        if stat.S_ISREG(info.st_mode):
            entries[name] = info
    return entries


def lld_sets_access_times():
    """Whether lld sets an entry's access time itself when it reads one: on Windows
    (OF_UpdateAtime in llvm/lib/Support/Windows/Path.inc)"""
    return os.name == 'nt'


# --- What the build used, across jobs. ---

def load_state(out_dir):
    """What mark and note recorded in the tree: {'mode', 'touched_after', 'used', 'written'}"""
    path = Path(out_dir) / STATE_FILE
    try:
        state = json.loads(read_regular(path, MAX_STATE))
        mode, after = state['mode'], float(state['touched_after'])
        used, written = set(state['used']), set(state['written'])
        if mode not in ('atime', 'all') or not all(
                isinstance(name, str) and archives.ENTRY.fullmatch(name)
                for name in used | written):
            raise ValueError(mode)
    except (OSError, Refused, ValueError, KeyError, TypeError):
        return None
    return {'mode': mode, 'touched_after': after, 'used': used, 'written': written}


def save_state(out_dir, state):
    write_text(Path(out_dir) / STATE_FILE, json.dumps({
        'mode': state['mode'],
        'touched_after': state['touched_after'],
        'used': sorted(state['used']),
        'written': sorted(state['written']),
    }) + '\n')


def mark(out_dir, now=None, sets_access_times=None):
    """Sets every entry's times MARK_BACK back and records when; returns (mode, entry count)

    On Windows lld-link moves an entry's access time when it reads it. Elsewhere the file system
    has to show that it keeps access times; with noatime, nothing could tell the entries the link
    read from unused ones, so then pack takes them all ('all').
    """
    out_dir = Path(out_dir)
    cache_dir = out_dir / CACHE_DIR
    entries = cache_entries(cache_dir)
    previous = load_state(out_dir)
    now = time.time() if now is None else now
    back = now - MARK_BACK
    sets_access_times = lld_sets_access_times() if sets_access_times is None else sets_access_times
    mode = 'atime'
    if entries and not sets_access_times:
        probe = cache_dir / min(entries)
        set_times(probe, back)
        with os.fdopen(open_regular(probe), 'rb') as stream:
            stream.read(1)
        if os.lstat(probe).st_atime <= now - MARK_BACK / 2:
            mode = 'all'
    for name in entries:
        set_times(cache_dir / name, back if mode == 'atime' else now)
    save_state(out_dir, {
        'mode': mode,
        'touched_after': now - MARK_BACK / 2,
        'used': previous['used'] if previous else set(),
        'written': previous['written'] if previous else set(),
    })
    return mode, len(entries)


def note(out_dir):
    """Adds the entries this job read or wrote to the state; returns (state, entries, used now)"""
    out_dir = Path(out_dir)
    entries = cache_entries(out_dir / CACHE_DIR)
    state = load_state(out_dir)
    if state is None:
        raise Refused(f'no {STATE_FILE}: the cache was not marked before the build')
    after = state['touched_after']
    if state['mode'] == 'atime':
        used = {name for name, info in entries.items()
                if max(info.st_atime, info.st_mtime) > after}
        written = {name for name in used if entries[name].st_mtime > after}
    else:
        used, written = set(entries), set()
    state['used'] |= used
    state['written'] |= written
    save_state(out_dir, state)
    return state, entries, used


# --- The base: what the link started from. ---

def read_base(out_dir):
    """zelium-thinlto-base: 'restored <SHA-256>' or 'cold'; 'cold' when it is not there"""
    path = Path(out_dir) / BASE_FILE
    if not regular(path):
        return 'cold'
    text = read_regular(path, 128).decode('ascii', 'replace').strip()
    parts = text.split()
    if text == 'cold' or (len(parts) == 2 and parts[0] == 'restored'
                          and archives.SALT.fullmatch(parts[1])):
        return text
    return 'cold'


def base_digest(base):
    """'cold', or the SHA-256 of the archive a base says the link restored"""
    return base.split()[1] if base.startswith('restored ') else 'cold'


def write_base(out_dir, base):
    write_text(Path(out_dir) / BASE_FILE, base + '\n')


# --- Packing and restoring. ---

def pack(out_dir, archive, slot, format_name, key=None, zstd=('zstd',), environ=None):
    """Archives the entries the build read or wrote; returns what the outputs report

    {'entries', 'hits', 'bytes', 'sha256', 'base'}; entries 0 and sha256 '' when there was
    nothing to pack.
    """
    out_dir = Path(out_dir)
    cache_dir = out_dir / CACHE_DIR
    state, entries, _ = note(out_dir)
    used = sorted(name for name in state['used'] if name in entries)
    hits = sum(1 for name in used if name not in state['written'])
    if len(used) > archives.MAX_ENTRIES:
        raise Refused(f'{len(used)} entries, over {archives.MAX_ENTRIES}')
    base = base_digest(read_base(out_dir))
    print(f'{len(entries)} entries in {cache_dir}; {len(used)} read or written by this build '
          f'({hits} read and not written again); it started from '
          + (f'the archive {base[:12]}' if base != 'cold' else 'an empty cache'))
    if not used:
        return {'entries': 0, 'hits': 0, 'bytes': 0, 'sha256': '', 'base': base}
    total = archives.write(archive, format_name, slot,
                           salts.salt(out_dir, format_name, key, environ),
                           cache_dir, used, zstd=zstd)
    size = os.path.getsize(archive)
    if size > archives.MAX_ARCHIVE:
        os.remove(archive)
        raise Refused(f'the archive is {size} bytes, over {archives.MAX_ARCHIVE}: not published')
    print(f'{archive}: {size} bytes, {total} unpacked')
    return {'entries': len(used), 'hits': hits, 'bytes': total, 'sha256': sha256_file(archive),
            'base': base}


def restore(archive, slot, out_dir, format_name, expected_sha256=None, key=None,
            zstd=('zstd',), environ=None):
    """Unpacks the archive into OUT_DIR/thinlto-cache when its salt is the tree's

    Returns {'status': restored|stale|reset, 'restored': count, 'sha256': ...}. Writes
    zelium-thinlto-base first as 'cold' and as 'restored <SHA-256>' only once the complete cache
    is in place, so that a failed restore never looks like a warm link.
    """
    out_dir = Path(out_dir)
    cache_dir = out_dir / CACHE_DIR
    staging = out_dir / (CACHE_DIR + '.restore')
    if not real_dir(out_dir):
        raise Refused(f'{out_dir} is not a directory')
    write_base(out_dir, 'cold')
    if os.path.lexists(cache_dir) and not real_dir(cache_dir):
        raise Refused(f'{cache_dir} is not a directory')
    digest = sha256_file(archive)
    if expected_sha256 and digest != expected_sha256.lower():
        raise Refused('the archive is not the one that was verified')
    if archives.is_reset_marker(archive):
        print('Not restored: the slot holds the reset marker; the build links without a cache')
        return {'status': 'reset', 'restored': 0, 'sha256': digest}
    current = salts.salt(out_dir, format_name, key, environ)
    if os.path.lexists(staging):
        shutil.rmtree(staging)  # refuses a link
    meta = archives.extract(archive, format_name, slot, staging,
                            accept_meta=lambda meta: meta['salt'] == current, zstd=zstd)
    try:
        if meta['salt'] != current:
            print(f'Not restored: the archive was linked with another configuration (salt '
                  f'{meta["salt"][:12]}, this tree {current[:12]})')
            return {'status': 'stale', 'restored': 0, 'sha256': digest}
        names = os.listdir(staging)
        if os.path.lexists(cache_dir):
            cache_dir.rmdir()  # only an empty directory gives way
        staging.rename(cache_dir)
        write_base(out_dir, f'restored {digest}')
    finally:
        shutil.rmtree(staging, ignore_errors=True)
    print(f'Restored {len(names)} ThinLTO cache entries ({meta["bytes"]} bytes) into {cache_dir}')
    return {'status': 'restored', 'restored': len(names), 'sha256': digest}
