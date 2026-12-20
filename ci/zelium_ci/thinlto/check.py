"""Whether the ThinLTO cache changed a build's output: the same link once more, without it.

Chromium warns that the cache can make builds non-deterministic (build/config/compiler/BUILD.gn,
crbug.com/1486045); this measures whether it does here.

    aside     moves OUT_DIR/thinlto-cache and the binaries linked with it to CHECK_DIR (warm/ and
              the binaries by name) and lists them in CHECK_DIR/aside.json; the job then links
              those binaries again, with an empty cache (`thinlto targets CHECK_DIR` names them)
    verdict   compares every binary set aside with the one the link without the cache wrote, and
              every entry that link wrote with the one of the same key the build's link used
    put-back  after a link without the cache that did not finish: the cache and binaries as they
              were, so that the build can go on (and package) from them

The verdict is one of

    identical   every binary and every entry the same: the cache changed nothing
    differ      a binary or an entry differs, or the link without the cache made an entry the
                build's link neither read nor wrote: the cache changed the output
    incomplete  the comparison could not be made (a binary was not linked again, or the link
                without the cache wrote no entry): it says nothing about the cache

Only `differ` resets the slot's cache; `incomplete` leaves it as it is (and publishes nothing).

Which binaries: by default every one of the platform's linked binaries (PlatformAdapter.linked)
and the other shipped binaries it links with ThinLTO (EXTRA_BINARIES) that the tree has; or the
ones given, such as chrome.dll alone as before. A binary in ADVISORY is compared and reported,
but a difference in it alone does not make the verdict `differ`: the mini installer embeds an
archive of the files it installs, with their times, which no relink keeps.
"""

from __future__ import annotations

import json
import os
import shutil
from pathlib import Path

from .cache import CACHE_DIR, cache_entries
from .files import Refused, read_regular, real_dir, regular, same_file, write_text

ASIDE = 'aside.json'
WARM = 'warm'
VERDICTS = ('identical', 'differ', 'incomplete')

# Shipped binaries that lld links with the ThinLTO cache, besides PlatformAdapter.linked.
EXTRA_BINARIES = {
    'linux': ('zelium_crashpad_handler', 'helium_crashpad_handler', 'libEGL.so',
              'libGLESv2.so', 'libvk_swiftshader.so', 'libvulkan.so.1', 'libqt5_shim.so',
              'libqt6_shim.so'),
    'windows': ('chrome_elf.dll', 'chrome_proxy.exe', 'chrome_pwa_launcher.exe',
                'elevation_service.exe', 'notification_helper.exe', 'libEGL.dll',
                'libGLESv2.dll', 'vk_swiftshader.dll', 'vulkan-1.dll'),
}
ADVISORY = {
    'windows': ('mini_installer.exe',),
}


def default_binaries(adapter):
    """The binaries the check compares by default, in order: linked first, then the others"""
    names = list(adapter.linked)
    names += [name for name in EXTRA_BINARIES.get(adapter.name, ()) if name not in names]
    return tuple(names)


def _plain_name(name):
    if not name or name in ('.', '..') or '/' in name or '\\' in name or ':' in name:
        raise Refused(f'{name!r} is not the name of a binary in the build directory')
    return name


def aside(out_dir, check_dir, binaries, advisory=()):
    """Sets the cache and the binaries of binaries that out_dir has aside; returns their names"""
    out_dir, check_dir = Path(out_dir), Path(check_dir)
    cache_dir = out_dir / CACHE_DIR
    if not real_dir(cache_dir):
        raise Refused(f'{cache_dir} is not a directory')
    present = [name for name in map(_plain_name, binaries) if os.path.lexists(out_dir / name)]
    for name in present:
        if not regular(out_dir / name):
            raise Refused(f'{out_dir / name} is not a regular file')
    if not present:
        raise Refused(f'none of {", ".join(binaries)} is in {out_dir}')
    check_dir.mkdir()
    write_text(check_dir / ASIDE, json.dumps({
        'binaries': present,
        'advisory': [name for name in present if name in advisory],
    }, indent=1) + '\n')
    cache_dir.rename(check_dir / WARM)
    for name in present:
        (out_dir / name).rename(check_dir / name)
    print(f'Set aside {len(cache_entries(check_dir / WARM))} entries and '
          f'{", ".join(present)} in {check_dir}')
    return present


def read_aside(check_dir):
    """The binaries aside() set aside, and which of them are advisory"""
    try:
        data = json.loads(read_regular(Path(check_dir) / ASIDE, 1 << 20))
        binaries = [_plain_name(name) for name in data['binaries']]
        advisory = {name for name in data.get('advisory', []) if name in binaries}
    except (OSError, ValueError, KeyError, TypeError) as error:
        raise Refused(f'{Path(check_dir) / ASIDE} is not what aside wrote: {error}') from error
    if not binaries:
        raise Refused(f'{Path(check_dir) / ASIDE} names no binary')
    return binaries, advisory


def put_back(check_dir, out_dir):
    """After a check that could not link: the cache and the binaries as they were"""
    check_dir, out_dir = Path(check_dir), Path(out_dir)
    binaries, _ = read_aside(check_dir)
    cache_dir = out_dir / CACHE_DIR
    if real_dir(check_dir / WARM):
        if real_dir(cache_dir):
            shutil.rmtree(cache_dir)
        (check_dir / WARM).rename(cache_dir)
    for name in binaries:
        if regular(check_dir / name):
            os.replace(check_dir / name, out_dir / name)
    print(f'Put the ThinLTO cache and {", ".join(binaries)} back in {out_dir}')
    return binaries


def compare_entries(warm_dir, cold_dir):
    """Every entry of the link without the cache (cold) against the one of the same key that the
    link with the cache used or wrote (warm): (identical, [differ], [missing], cold count)"""
    warm, cold = cache_entries(warm_dir), cache_entries(cold_dir)
    same, differ, missing = 0, [], []
    for name in sorted(cold):
        if name not in warm:
            missing.append(name)
        elif same_file(Path(warm_dir) / name, Path(cold_dir) / name):
            same += 1
        else:
            differ.append(name)
    print(f'{len(cold)} entries without the cache, {len(warm)} with it: {same} identical, '
          f'{len(differ)} differ, {len(missing)} only without the cache')
    for name in differ[:50]:
        print(f'DIFFERS: {name}')
    return same, differ, missing, len(cold)


def verdict(check_dir, out_dir):
    """Compares what aside() set aside with what the link without the cache wrote

    Returns a dict: result (identical, differ or incomplete), binary (the first binary's
    identical or differ, as the single-binary check reported it), binaries {name: identical,
    differ or missing}, identical, differ and missing (entry counts), advisory-differ.
    """
    check_dir, out_dir = Path(check_dir), Path(out_dir)
    binaries, advisory = read_aside(check_dir)
    same, differ, missing, cold = compare_entries(check_dir / WARM, out_dir / CACHE_DIR)
    states = {}
    for name in binaries:
        if not regular(out_dir / name):
            states[name] = 'missing'
        elif not regular(check_dir / name):
            raise Refused(f'{check_dir / name} is not a regular file')
        else:
            states[name] = 'identical' if same_file(check_dir / name, out_dir / name) else 'differ'
        print(f'{name}: ' + {'identical': 'identical', 'differ': 'DIFFERS',
                             'missing': 'NOT LINKED AGAIN'}[states[name]]
              + ' with and without the cache' + (' (advisory)' if name in advisory else ''))
    strict_differ = [name for name, state in states.items()
                     if state == 'differ' and name not in advisory]
    advisory_differ = [name for name, state in states.items()
                       if state == 'differ' and name in advisory]
    if strict_differ or differ or missing:
        result = 'differ'
    elif cold == 0 or any(state == 'missing' for state in states.values()):
        result = 'incomplete'
    else:
        result = 'identical'
    first = states[binaries[0]]
    return {
        'result': result,
        'binary': first if first != 'missing' else 'differ',
        'binaries': states,
        'identical': same,
        'differ': len(differ),
        'missing': len(missing),
        'advisory-differ': len(advisory_differ),
    }
