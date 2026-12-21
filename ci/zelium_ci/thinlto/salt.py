"""The salt of a ThinLTO cache archive: the digest of the link configuration of a tree.

LLVM's cache key (computeLTOCacheKey in llvm/lib/LTO/LTO.cpp) hashes a module's bitcode, what it
imports and exports, the symbol resolutions and the code generation options, but not all of the
link's options ("FIXME: Hash more of Options"). The salt covers the rest that matters here:
Helium's version and helium-chromium commit, clang's revision, the link rules, and the ldflags and
libs of the links of the binaries the cache serves. An archive of another salt is not unpacked.

Each archive format has its own scheme, frozen: a change of any byte that goes into a digest turns
every cache that the builds published away. So the schemes below hold their own copies of the link
edge patterns (test_thinlto checks them against the platforms' adapters) and keep the quirks they
always had, such as the Windows scheme's PYTHON pattern, which leaves `pythonexe` of
`python.exe`. A different digest is a new format: a new scheme, never an edit of one of these.

The macOS scheme also covers the frameworks a link names, and the SDK's and Xcode's versions and
builds that the tree's toolchain.ninja passes to its Info.plist steps (the links take the SDK's
stubs through -isysroot, whose path names only its version). It leaves out what changes with no
change to the link: TOOL_VERSION in the link rules (the mtime of linker_driver.py, new with every
checkout) and the absolute build directory of -Wcrl,unstripped. Its link targets are Ninja's paths
unescaped (`Zelium Helper (GPU)`, not `Zelium$ Helper$ (GPU)`).
"""

from __future__ import annotations

import dataclasses
import hashlib
import os
import re
import sys
import time
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

from .files import Refused, read_regular, regular, sha256_file

# The Helium a tree is of: <version>-<12 hex digits of its helium-chromium commit>.
HELIUM_KEY = re.compile(r'[0-9]{1,4}(?:\.[0-9]{1,4}){3}-[0-9a-f]{12}')
LINK_VARS = re.compile(rb'^  (ldflags|libs) = (.*)$')
# A Ninja path's escapes: `$ `, `$:` and `$$`.
NINJA_ESCAPE = re.compile(rb'\$([ :$])')
MAX_NINJA = 256 << 20
MAX_TOOLCHAIN = 1 << 30


@dataclasses.dataclass(frozen=True)
class Scheme:
    """How one archive format's salt is computed"""

    format: str
    prefix: bytes
    link_edge: re.Pattern
    # (rule name, whether the digest names it): the rules of toolchain.ninja that link.
    rules: tuple
    named_rules: bool
    # The binaries whose link edge must be there: any target that starts with one of these.
    required: tuple
    # clang's stamp, or else (when set) the SHA-256 of this linker in the toolchain's bin.
    linker_fallback: str | None = None
    # Taken out of a link rule (to b'python') and out of each ldflags and libs value.
    rule_python: re.Pattern | None = None
    value_timestamp: re.Pattern | None = None
    # Line ends: True takes \r out of the rule and of each indented line of an edge.
    strip_cr: bool = False
    # The edge variables the digest covers, in order (LINK_VARS' when these two).
    link_vars: tuple = (b'ldflags', b'libs')
    # Taken out of each link rule, and out of each value (after value_timestamp).
    rule_drop: re.Pattern | None = None
    value_drop: re.Pattern | None = None
    # NAME of `-s=NAME=VALUE` in toolchain.ninja: each must have one value there, which the
    # digest covers after the rules.
    toolchain_values: tuple = ()
    # Whether a target is Ninja's path unescaped.
    unescape: bool = False

    @property
    def link_var(self):
        if self.link_vars == (b'ldflags', b'libs'):
            return LINK_VARS
        return re.compile(rb'^  (' + b'|'.join(map(re.escape, self.link_vars)) + rb') = (.*)$')


LINUX = Scheme(
    format='zelium-thinlto-1',
    prefix=b'zelium-thinlto-salt-2\0',
    link_edge=re.compile(
        rb'^build \./((?:zelium|helium|chromedriver)(?:\.unstripped)?): link ', re.M),
    rules=(b'link',),
    named_rules=False,
    # The browser: zelium since zelium's branding patch of 2026-12-18, helium before.
    required=('zelium', 'helium'),
)

WINDOWS = Scheme(
    format='zelium-thinlto-win-1',
    prefix=b'zelium-thinlto-win-salt-1\0',
    link_edge=re.compile(
        rb'^build (?:\./)?((?:chrome|setup|mini_installer)\.(?:dll|exe))(?=[ :|])[^\n]*?: '
        rb'(?:link|solink) ', re.M),
    rules=(b'link', b'solink'),
    named_rules=True,
    required=('chrome.dll',),
    linker_fallback='lld-link.exe',
    # The Python that runs the link wrapper, by the absolute path of the runner image's, which an
    # image update moves. As it always matched: `python[0-9.]*` takes the dot of `.exe`.
    rule_python=re.compile(rb'"?[A-Za-z]:[\\/][^"\s]*[\\/]python[0-9.]*(?:\.exe)?"?', re.I),
    # The build's date (build/compute_build_timestamp.py), new with every Chromium; it has no say
    # in code generation.
    value_timestamp=re.compile(rb'\s*/TIMESTAMP:[0-9]+'),
    strip_cr=True,
)

MACOS = Scheme(
    format='zelium-thinlto-mac-1',
    prefix=b'zelium-thinlto-mac-salt-1\0',
    link_edge=re.compile(
        rb'^build (?:\./)?((?:obj/chrome/chrome_(?:framework_shared_library|app_executable|'
        rb'helper_app_[a-z_]+_executable)/(?:[^\s$:|]|\$[ $:])+|chrome_crashpad_handler|'
        rb'app_mode_loader|web_app_shortcut_copier|libaperitif\.dylib|libvulkan\.dylib))'
        rb'(?=[ :|])[^\n]*?: (?:link|solink) ', re.M),
    rules=(b'link', b'solink'),
    named_rules=True,
    required=('obj/chrome/chrome_framework_shared_library/',),
    # ld64.lld is a link to lld, which files.py does not follow.
    linker_fallback='lld',
    link_vars=(b'ldflags', b'libs', b'frameworks'),
    rule_drop=re.compile(rb'TOOL_VERSION=[0-9]+ '),
    value_drop=re.compile(rb'(?<=-Wcrl,unstripped,)(?:\\\$ |\S)+'),
    toolchain_values=(b'MAC_SDK_NAME', b'MAC_SDK_BUILD', b'XCODE_VERSION', b'XCODE_BUILD'),
    unescape=True,
)

SCHEMES = {scheme.format: scheme for scheme in (LINUX, WINDOWS, MACOS)}


def scheme_of(format_name):
    try:
        return SCHEMES[format_name]
    except KeyError:
        raise Refused(f'no salt scheme for the archive format {format_name!r}') from None


def helium_key(key=None, environ=None):
    """The tree's Helium key: key, else HELIUM_KEY from the environment"""
    environ = os.environ if environ is None else environ
    key = environ.get('HELIUM_KEY', '') if key is None else key
    if not HELIUM_KEY.fullmatch(key or ''):
        raise Refused('missing or invalid Helium version and revision (HELIUM_KEY)')
    return key


def edge_values(data, scheme):
    """(target, {b'ldflags': ..., b'libs': ...}) for each link edge of a .ninja file's bytes"""
    found = []
    link_var = scheme.link_var
    for edge in scheme.link_edge.finditer(data):
        values = {}
        pos = data.find(b'\n', edge.end()) + 1
        while pos and data.startswith(b'  ', pos):
            end = data.find(b'\n', pos)
            line = data[pos:end if end >= 0 else None]
            if scheme.strip_cr:
                line = line.removesuffix(b'\r')
            match = link_var.match(line)
            if match:
                values[match.group(1)] = match.group(2)
            pos = end + 1
        target = edge.group(1)
        if scheme.unescape:
            target = NINJA_ESCAPE.sub(rb'\1', target)
        found.append((target.decode(), values))
    return found


def _ninja_files(obj_dir):
    def fail(error):
        raise error

    for root, dirs, files in os.walk(obj_dir, onerror=fail, followlinks=False):
        dirs.sort()
        yield [Path(root) / name for name in sorted(files) if name.endswith('.ninja')]


def link_edges(out_dir, scheme, workers=4):
    """The link edges of the tree's obj/**/*.ninja: target -> its ldflags and libs"""
    edges = {}
    count = 0
    started = time.monotonic()

    def read(path):
        return edge_values(read_regular(path, MAX_NINJA), scheme)

    # A directory at a time bounds the work in flight; only the small sets of variables come back.
    with ThreadPoolExecutor(max_workers=workers) as readers:
        for paths in _ninja_files(Path(out_dir) / 'obj'):
            count += len(paths)
            for found in readers.map(read, paths):
                for target, values in found:
                    if target in edges:
                        raise Refused(f'two link edges for {target}')
                    edges[target] = values
    print(f'ThinLTO: scanned {count} Ninja files in {time.monotonic() - started:.2f}s',
          file=sys.stderr, flush=True)
    return edges


def salt(out_dir, format_name, key=None, environ=None):
    """The salt of the tree whose build directory is out_dir (src/out/Default), in hex"""
    scheme = scheme_of(format_name)
    out_dir = Path(out_dir)
    src_dir = out_dir.parent.parent
    digest = hashlib.sha256(scheme.prefix)
    digest.update(helium_key(key, environ).encode() + b'\0')
    llvm = src_dir / 'third_party' / 'llvm-build' / 'Release+Asserts'
    if scheme.linker_fallback and not regular(llvm / 'cr_build_revision'):
        # A tree without clang's stamp: the linker itself, then.
        linker = scheme.linker_fallback
        digest.update(linker.encode() + b' ' + sha256_file(llvm / 'bin' / linker).encode())
    else:
        digest.update(read_regular(llvm / 'cr_build_revision', 4096))
    digest.update(b'\0')

    toolchain = read_regular(out_dir / 'toolchain.ninja', MAX_TOOLCHAIN)
    for name in scheme.rules:
        rule = re.search(rb'^rule ' + name + rb'\n((?:  .*\n)+)', toolchain, re.M)
        if not rule:
            raise Refused(f'toolchain.ninja has no {name.decode()} rule')
        body = rule.group(1)
        if scheme.rule_python is not None:
            body = scheme.rule_python.sub(b'python', body)
        if scheme.rule_drop is not None:
            body = scheme.rule_drop.sub(b'', body)
        if scheme.strip_cr:
            body = body.replace(b'\r', b'')
        digest.update(name + b'\0' + body if scheme.named_rules else body)
    for name in scheme.toolchain_values:
        values = set(re.findall(rb'(?<=\s)-s=' + name + rb'=([^\s"\'\\]+)', toolchain))
        if len(values) != 1:
            raise Refused(f'toolchain.ninja passes {len(values)} values of {name.decode()}, '
                          'not one')
        digest.update(name + b'=' + values.pop() + b'\0')

    edges = link_edges(out_dir, scheme)
    if not any(target.startswith(scheme.required) for target in edges):
        raise Refused(f'no link edge for {" or ".join(scheme.required)} under '
                      f'{out_dir.name}/obj')
    for target in sorted(edges):
        digest.update(target.encode() + b'\0')
        for var in scheme.link_vars:
            value = edges[target].get(var, b'')
            if scheme.value_timestamp is not None:
                value = scheme.value_timestamp.sub(b'', value)
            if scheme.value_drop is not None:
                value = scheme.value_drop.sub(b'', value)
            digest.update(var + b'=' + value + b'\0')
    return digest.hexdigest()
