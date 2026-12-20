#!/usr/bin/env python3
"""Checks that zelium's patches remove no line of Helium's beyond those in patches/helium-removals.

A line of Helium's is one that Helium's patch series adds to a file, or a line of a file Helium
brings in its own chromium/ directory. zelium's patches are applied on top of Helium's, so a
conflict resolved in one of them can quietly drop a Helium change (a privacy default, a removed
Google service) while every patch still applies and the build passes. Each such removal has to be
listed in patches/helium-removals, line for line, so a new one, or one that is gone, fails here.

    check_patches.py           compare the series with the list, exit 1 on any difference
    check_patches.py --write   rewrite the list from the current series

    --helium PATH              Helium's helium-chromium checkout (default:
                               helium-linux/helium-chromium), e.g. helium-windows' copy of the
                               same commit

Lines without a letter or digit (braces, blank lines) are not compared. After --write, read the
list's diff: every line it adds is a Helium line that a patch now removes.
"""

import re
import sys
from collections import Counter
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
HELIUM = ROOT / 'helium-linux' / 'helium-chromium'
PATCHES = ROOT / 'patches'
LIST = PATCHES / 'helium-removals'

HUNK_HEADER = re.compile(r'^@@ -\d+(?:,(\d+))? \+\d+(?:,(\d+))? @@')
WORD = re.compile(r'\w')


def read_series(series):
    names = []
    for line in series.read_text(encoding='utf-8').splitlines():
        line = line.split('#', 1)[0].strip()
        if line:
            names.append(line)
    return names


def hunks(patch_path):
    """Yields (file, lines) for each hunk of a unified diff, the lines with their +, - or space"""
    lines = patch_path.read_text(encoding='utf-8', errors='replace').splitlines()
    old_path = path = None
    i = 0
    while i < len(lines):
        line = lines[i]
        i += 1
        if line.startswith('--- '):
            name = line[4:].split('\t', 1)[0]
            old_path = name[2:] if name.startswith('a/') else None
            continue
        if line.startswith('+++ '):
            name = line[4:].split('\t', 1)[0]
            # A deleted file's hunks remove the lines of its old name.
            path = name[2:] if name.startswith('b/') else old_path
            continue
        match = HUNK_HEADER.match(line)
        if not match or path is None:
            continue
        old_left = int(match.group(1) or 1)
        new_left = int(match.group(2) or 1)
        body = []
        while i < len(lines) and (old_left > 0 or new_left > 0):
            line = lines[i]
            i += 1
            if line.startswith('\\'):
                continue
            kind = line[:1] or ' '
            if kind in ' -':
                old_left -= 1
            if kind in ' +':
                new_left -= 1
            body.append(line)
        yield path, body


def normalize(text):
    text = text.strip()
    return text if WORD.search(text) else None


def helium_lines(helium=HELIUM):
    """Returns {file: set of normalized lines} that Helium adds or brings

    Helium's series is read in order. A line that one of its patches shows as context or removes
    before Helium has added that text to the file is Chromium's as well, so a removal of it can't
    be told apart from a removal of Chromium's copy and is left out. A line Helium removes after
    adding it is no longer Helium's.
    """
    lines = {}
    chromium = {}
    for name in read_series(helium / 'patches' / 'series'):
        for path, body in hunks(helium / 'patches' / name):
            ours = lines.setdefault(path, set())
            theirs = chromium.setdefault(path, set())
            added = set()
            for line in body:
                if not (text := normalize(line[1:])):
                    continue
                if line.startswith('+'):
                    added.add(text)
                elif text not in ours:
                    theirs.add(text)
                elif line.startswith('-'):
                    ours.discard(text)
            ours |= added
    for path, theirs in chromium.items():
        lines[path] -= theirs
    own = helium / 'chromium'
    for file in own.rglob('*'):
        if not file.is_file():
            continue
        try:
            content = file.read_text(encoding='utf-8')
        except UnicodeDecodeError:
            continue
        found = lines.setdefault(file.relative_to(own).as_posix(), set())
        for line in content.splitlines():
            if text := normalize(line):
                found.add(text)
    return lines


def removals(helium=HELIUM):
    """Returns a Counter of (patch, file, line) for each Helium line zelium's series removes"""
    helium = helium_lines(helium)
    found = Counter()
    for name in read_series(PATCHES / 'series'):
        for path, body in hunks(PATCHES / name):
            theirs = helium.get(path)
            if not theirs:
                continue
            for line in body:
                if line.startswith('-') and (text := normalize(line[1:])) in theirs:
                    found[(name, path, text)] += 1
    return found


def read_list():
    listed = Counter()
    if not LIST.is_file():
        return listed
    key = None
    for number, line in enumerate(LIST.read_text(encoding='utf-8').splitlines(), 1):
        if not line.strip() or line.startswith('#'):
            continue
        if line.startswith('    '):
            if key is None:
                sys.exit(f'{LIST}:{number}: a line before any "<patch> <file>" heading')
            listed[(*key, line.strip())] += 1
        else:
            parts = line.split()
            if len(parts) != 2:
                sys.exit(f'{LIST}:{number}: expected "<patch> <file>"')
            key = tuple(parts)
    return listed


def format_list(entries):
    out = []
    key = None
    for (patch, path, text), count in sorted(entries.items()):
        if (patch, path) != key:
            key = (patch, path)
            out.append(f'{patch} {path}')
        out.extend([f'    {text}'] * count)
    return out


def parse_args(argv):
    """(write, helium) from the command line; exits with the usage on anything else"""
    write, helium = False, HELIUM
    args = list(argv)
    while args:
        arg = args.pop(0)
        if arg == '--write' and not write:
            write = True
        elif arg == '--helium' and args:
            helium = Path(args.pop(0))
        elif arg.startswith('--helium=') and len(arg) > len('--helium='):
            helium = Path(arg[len('--helium='):])
        else:
            sys.exit(__doc__)
    if not (helium / 'patches' / 'series').is_file():
        sys.exit(f'{helium}: no Helium checkout (patches/series is missing)')
    return write, helium


def main(argv=None):
    write, helium = parse_args(sys.argv[1:] if argv is None else argv)
    found = removals(helium)
    if write:
        header = ['# Lines of Helium that zelium\'s patches remove, written by scripts/check_patches.py.',
                  '# A rebase that changes this list changes what zelium takes out of Helium.']
        LIST.write_text('\n'.join(header + format_list(found)) + '\n', encoding='utf-8')
        print(f'{LIST.relative_to(ROOT)}: {sum(found.values())} lines')
        return
    listed = read_list()
    new = found - listed
    gone = listed - found
    if not new and not gone:
        print(f'zelium patches remove only the {sum(listed.values())} listed Helium lines')
        return
    if new:
        print('zelium patches remove Helium lines that patches/helium-removals does not list:')
        print('\n'.join(format_list(new)))
    if gone:
        print('patches/helium-removals lists Helium lines that no patch removes any more:')
        print('\n'.join(format_list(gone)))
    print('Fix the patch, or run scripts/check_patches.py --write if the change is meant.')
    sys.exit(1)


if __name__ == '__main__':
    main()
