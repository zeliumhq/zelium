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
ones given, such as chrome.dll alone as before. --from-release-file adds every .exe and .dll that
a release list ships (release_binaries: the installer's chrome.release, or a FILES.cfg), so that
a binary the list gains is compared without a change here. A binary in ADVISORY is compared and
reported, but a difference in it alone does not make the verdict `differ`: the mini installer
embeds an archive of the files it installs, with their times, which no relink keeps.

A binary the tree does not have is skipped, unless --require-all: then any one missing fails the
check (a binary of ALTERNATIVES counts when the tree has one of its names), so a check never
passes for want of what it should have compared.

A binary's name is a file name in the build directory, except on the platforms of NESTED
(macOS), whose app, framework and helper executables are under obj/: there it is a path from the
build directory, / between its parts, which may hold spaces and parentheses (`obj/chrome/
chrome_helper_app_gpu_executable/Zelium Helper (GPU)`) but no line break, and none of whose parts
is empty, `.`, `..` or has a \\ or a colon. Every directory on the way is a real one, never a
link, in the build directory and in CHECK_DIR alike, which keeps the binaries in the same
directories. `targets` prints one name a line, which is how a job reads them where names hold
spaces (the `binaries` output of `aside` joins them with spaces, for the log).
"""

from __future__ import annotations

import ast
import configparser
import json
import os
import re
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
                'libGLESv2.dll', 'vulkan-1.dll', 'chrome_wer.dll'),
    # Every binary of chrome's graph that the app bundle ships and that links with
    # -cache_path_lto (Chromium 159, arm64): the helpers (Helpers/*.app), the framework's helper
    # tools (Helpers/) and libraries (Libraries/; libvulkan.dylib through
    # vulkan_intermediates/). chrome also links libEGL.dylib and libGLESv2.dylib (link-time stubs
    # of ui/gl, ANGLE being in the framework) and libVkICD_mock_icd.dylib, none of which it ships.
    'macos': ('obj/chrome/chrome_helper_app_default_executable/Zelium Helper',
              'obj/chrome/chrome_helper_app_gpu_executable/Zelium Helper (GPU)',
              'obj/chrome/chrome_helper_app_renderer_executable/Zelium Helper (Renderer)',
              'obj/chrome/chrome_helper_app_alerts_executable/Zelium Helper (Alerts)',
              'obj/chrome/chrome_helper_app_aperitif_executable/Zelium Helper (Aperitif)',
              'obj/chrome/chrome_helper_app_aperitif_gpu_executable/'
              'Zelium Helper (Aperitif GPU)',
              'obj/chrome/chrome_helper_app_aperitif_renderer_executable/'
              'Zelium Helper (Aperitif Renderer)',
              'obj/chrome/chrome_helper_app_aperitif_alerts_executable/'
              'Zelium Helper (Aperitif Alerts)',
              'chrome_crashpad_handler', 'app_mode_loader', 'web_app_shortcut_copier',
              'libaperitif.dylib', 'libvulkan.dylib'),
}
# The platforms whose binaries' names are paths under the build directory.
NESTED = frozenset({'macos'})
ADVISORY = {
    'windows': ('mini_installer.exe',),
}
# One shipped binary under either name: a tree has one of them.
ALTERNATIVES = {
    'linux': (('zelium', 'helium'), ('zelium_crashpad_handler', 'helium_crashpad_handler')),
}
# What release_binaries takes from a release list: the shipped programs and libraries.
SHIPPED = re.compile(r'[A-Za-z0-9_.+-]+\.(?:exe|dll)', re.IGNORECASE)
# chrome.release's sections of files that only Google's own builds ship.
BRANDED_SECTIONS = frozenset({'GOOGLE_CHROME'})
MAX_RELEASE_FILE = 1 << 20


def default_binaries(adapter):
    """The binaries the check compares by default, in order: linked first, then the others"""
    names = list(adapter.linked)
    names += [name for name in EXTRA_BINARIES.get(adapter.name, ()) if name not in names]
    return tuple(names)


def nested(adapter):
    """Whether the names of adapter's binaries are paths under the build directory"""
    return adapter is not None and adapter.name in NESTED


def _plain_name(name):
    if not name or name in ('.', '..') or '/' in name or '\\' in name or ':' in name:
        raise Refused(f'{name!r} is not the name of a binary in the build directory')
    return name


def _binary_name(name, nested_names=False):
    """name, when it names a binary: a file name, or with nested_names a path of them"""
    if not nested_names:
        return _plain_name(name)
    # A line break would split it in `targets`; warm/ and aside.json are CHECK_DIR's own.
    parts = name.split('/') if isinstance(name, str) and name else ['']
    if (parts[0] in ('', WARM, ASIDE) or any(ord(char) < 0x20 or char == '\x7f' for char in name)
            or any(part in ('', '.', '..') or '\\' in part or ':' in part for part in parts)):
        raise Refused(f'{name!r} is not the path of a binary in the build directory')
    return name


def _parents(root, name):
    """The directories of name under root, outermost first"""
    parts = name.split('/')[:-1]
    return [Path(root, *parts[:n]) for n in range(1, len(parts) + 1)]


def _parents_real(root, name):
    """Whether every directory on the way to name under root is there, as a real directory;
    Refused for one that is something else (a link)"""
    for path in _parents(root, name):
        if not real_dir(path):
            if os.path.lexists(path):
                raise Refused(f'{path} is not a directory')
            return False
    return True


def _exists(root, name):
    return _parents_real(root, name) and os.path.lexists(Path(root) / name)


def _is_regular(root, name):
    return _parents_real(root, name) and regular(Path(root) / name)


def _make_parents(root, name):
    """The directories on the way to name under root, made where they are not there"""
    for path in _parents(root, name):
        if not real_dir(path):
            try:
                path.mkdir()
            except FileExistsError:
                raise Refused(f'{path} is not a directory') from None


def _release_ini(text, path):
    parser = configparser.ConfigParser(delimiters=(':',), comment_prefixes=('#', ';'),
                                       interpolation=None, strict=False,
                                       allow_no_value=True)
    parser.optionxform = str  # file names keep their case
    try:
        parser.read_string(text, source=str(path))
    except configparser.Error as error:
        raise Refused(f'{path} is not a release file: {error}') from error
    names = []
    for section in parser.sections():
        if section.upper() not in BRANDED_SECTIONS:
            names += parser.options(section)
    return names


def _files_cfg(text, path, arch):
    try:
        tree = ast.parse(text, filename=str(path))
        values = [node.value for node in tree.body if isinstance(node, ast.Assign)
                  and any(isinstance(target, ast.Name) and target.id == 'FILES'
                          for target in node.targets)]
        if len(values) != 1:
            raise ValueError('no single FILES = [...]')
        files = ast.literal_eval(values[0])
        if not isinstance(files, list):
            raise ValueError('FILES is not a list')
    except (SyntaxError, ValueError) as error:
        raise Refused(f'{path} is not a FILES.cfg: {error}') from error
    names = []
    for entry in files:
        if not isinstance(entry, dict) or not isinstance(entry.get('filename'), str):
            raise Refused(f'{path}: an entry without a file name: {entry!r}')
        if 'official' not in entry.get('buildtype', ()) or 'official' in entry.get('optional', ()):
            continue
        if 'arch' in entry and arch not in entry['arch']:
            continue
        names.append(entry['filename'])
    return names


def release_binaries(path, arch=None):
    """The .exe and .dll files of the build directory a release list ships, in its order

    path: chrome.release (an INI file of name: destination lines; Google's branded sections are
    left out) or FILES.cfg (a Python list of entries; those of the official build type that are
    not optional there, and of arch when an entry names its architectures). Names with a
    directory or a wildcard are not of the build directory itself and are left out. Refused
    when the file is not one of these, or ships none.
    """
    path = Path(path)
    try:
        text = read_regular(path, MAX_RELEASE_FILE).decode('utf-8')
    except UnicodeDecodeError as error:
        raise Refused(f'{path} is not text: {error}') from error
    if path.name.lower() == 'files.cfg':
        names = _files_cfg(text, path, arch)
    else:
        names = _release_ini(text, path)
    found = list(dict.fromkeys(name.strip() for name in names
                               if SHIPPED.fullmatch(name.strip())))
    if not found:
        raise Refused(f'{path} ships no .exe or .dll of the build directory')
    return tuple(found)


def missing_binaries(out_dir, binaries, alternatives=(), *, nested_names=False):
    """Which binaries out_dir does not have: names, or 'a or b' for an alternative of none"""
    out_dir = Path(out_dir)
    names = [_binary_name(name, nested_names) for name in binaries]
    grouped = {name for group in alternatives for name in group}
    missing = [name for name in names
               if name not in grouped and not _exists(out_dir, name)]
    for group in alternatives:
        members = [name for name in group if name in names]
        if members and not any(_exists(out_dir, name) for name in members):
            missing.append(' or '.join(members))
    return missing


def aside(out_dir, check_dir, binaries, advisory=(), *, require_all=False, alternatives=(),
          nested_names=False):
    """Sets the cache and the binaries of binaries that out_dir has aside; returns their names

    require_all: Refused when out_dir lacks any of them (see missing_binaries), before anything
    is moved. nested_names: the names are paths under out_dir (NESTED).
    """
    out_dir, check_dir = Path(out_dir), Path(check_dir)
    cache_dir = out_dir / CACHE_DIR
    if not real_dir(cache_dir):
        raise Refused(f'{cache_dir} is not a directory')
    if require_all:
        missing = missing_binaries(out_dir, binaries, alternatives, nested_names=nested_names)
        if missing:
            raise Refused(f'{out_dir} lacks {", ".join(missing)}: the check compares every '
                          'binary it is given')
    present = [name for name in (_binary_name(name, nested_names) for name in binaries)
               if _exists(out_dir, name)]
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
        _make_parents(check_dir, name)
        (out_dir / name).rename(check_dir / name)
    print(f'Set aside {len(cache_entries(check_dir / WARM))} entries and '
          f'{", ".join(present)} in {check_dir}')
    return present


def read_aside(check_dir, *, nested_names=False):
    """The binaries aside() set aside, and which of them are advisory"""
    try:
        data = json.loads(read_regular(Path(check_dir) / ASIDE, 1 << 20))
        binaries = [_binary_name(name, nested_names) for name in data['binaries']]
        advisory = {name for name in data.get('advisory', []) if name in binaries}
    except (OSError, ValueError, KeyError, TypeError, AttributeError) as error:
        raise Refused(f'{Path(check_dir) / ASIDE} is not what aside wrote: {error}') from error
    if not binaries:
        raise Refused(f'{Path(check_dir) / ASIDE} names no binary')
    return binaries, advisory


def put_back(check_dir, out_dir, *, nested_names=False):
    """After a check that could not link: the cache and the binaries as they were"""
    check_dir, out_dir = Path(check_dir), Path(out_dir)
    binaries, _ = read_aside(check_dir, nested_names=nested_names)
    cache_dir = out_dir / CACHE_DIR
    if real_dir(check_dir / WARM):
        if real_dir(cache_dir):
            shutil.rmtree(cache_dir)
        (check_dir / WARM).rename(cache_dir)
    for name in binaries:
        if _is_regular(check_dir, name):
            _make_parents(out_dir, name)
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


def verdict(check_dir, out_dir, *, nested_names=False):
    """Compares what aside() set aside with what the link without the cache wrote

    Returns a dict: result (identical, differ or incomplete), binary (the first binary's
    identical or differ, as the single-binary check reported it), binaries {name: identical,
    differ or missing}, identical, differ and missing (entry counts), advisory-differ.
    """
    check_dir, out_dir = Path(check_dir), Path(out_dir)
    binaries, advisory = read_aside(check_dir, nested_names=nested_names)
    same, differ, missing, cold = compare_entries(check_dir / WARM, out_dir / CACHE_DIR)
    states = {}
    for name in binaries:
        if not _is_regular(out_dir, name):
            states[name] = 'missing'
        elif not _is_regular(check_dir, name):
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
