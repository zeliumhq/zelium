#!/usr/bin/env python3
"""Writes zelium's logo over Helium's in a Chromium tree.

    apply_branding.py SRC   (on every sync of the tree, docs/development.md)

Helium's resources go into a tree once, when it is made; this runs after them on every
start, with the list in branding/resources.txt. A file is written only when its content differs
and keeps its timestamp otherwise, so a sync that changes nothing rebuilds nothing. Helium's mount
tool can't do this: a file Helium's resources put there is not its own, and it refuses to replace
it. See docs/branding.md.
"""

import os
import sys
from pathlib import Path

BRANDING = Path(__file__).resolve().parent.parent / 'branding'


def entries():
    for line in (BRANDING / 'resources.txt').read_text(encoding='utf-8').splitlines():
        line = line.split('#', 1)[0].strip()
        if line:
            source, target = line.split()
            yield BRANDING / source, target


def main():
    if len(sys.argv) != 2:
        sys.exit(__doc__.strip().split('\n\n')[1])
    tree = Path(sys.argv[1])
    written = 0
    for source, target in entries():
        data = source.read_bytes()
        path = tree / target
        if not path.parent.is_dir():
            sys.exit(f'apply_branding.py: {target}: no such directory in the tree')
        if path.exists() and path.read_bytes() == data:
            continue
        temporary = path.with_name(path.name + '.zelium-new')
        temporary.write_bytes(data)
        os.replace(temporary, path)
        written += 1
    print(f'apply_branding.py: {written} files written')


if __name__ == '__main__':
    main()
