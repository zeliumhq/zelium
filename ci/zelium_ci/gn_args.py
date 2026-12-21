"""Merging GN args files into one args.gn: a later file's value for an arg replaces earlier ones.

GN refuses a second assignment of an arg, so Helium's flags.gn, the platform's flags and zelium's
can't simply be concatenated. Each line is `name = value` (one line each, which is all that
Helium's and zelium's flag files hold); a comment runs from a # outside a string to the line's
end. A line that is not an assignment is an error, as GN would make it later.

Where an overridden arg ends up and how a line is spelled differ by caller, and both are kept so
that an unchanged args.gn stays byte for byte the same (gn gen runs again on any change):

    order   first: an arg stays where it was first set (zelium-windows, zelium-macos,
                   scripts/build)
            last:  it moves to where its final value came from (zelium-linux)
    style   compact: name=value (zelium-windows, zelium-macos, scripts/build)
            spaced:  name = value (zelium-linux)

    python3 ci/zelium_ci gn-args [--platform linux|windows|macos | --order first|last
        --style compact|spaced] [--set NAME=VALUE]... [-o OUT [--if-changed]] FILE...
"""

from __future__ import annotations

import argparse
import os
import re
import sys

ORDERS = ('first', 'last')
STYLES = ('compact', 'spaced')
NAME = re.compile(r'[A-Za-z_][A-Za-z0-9_]*')


class GnArgsError(ValueError):
    """A line that is not `name = value`"""


def strip_comment(line):
    """line without its comment: from a # that is not inside a "string" to the end"""
    quoted = escaped = False
    for index, char in enumerate(line):
        if escaped:
            escaped = False
        elif char == '\\' and quoted:
            escaped = True
        elif char == '"':
            quoted = not quoted
        elif char == '#' and not quoted:
            return line[:index]
    return line


def parse_lines(text, source='<args>'):
    """The (name, value) assignments of args.gn text, in order, duplicates included"""
    assignments = []
    for number, line in enumerate(text.splitlines(), 1):
        line = strip_comment(line).strip()
        if not line:
            continue
        name, sep, value = line.partition('=')
        name, value = name.strip(), value.strip()
        if not sep or not NAME.fullmatch(name) or not value:
            raise GnArgsError(f'{source}:{number}: expected "name = value", not {line!r}')
        assignments.append((name, value))
    return assignments


def parse(text, source='<args>'):
    """The args of args.gn text as a dict, a later assignment winning"""
    return dict(parse_lines(text, source))


def merge(*layers, order='first'):
    """The args of layers (args.gn texts, dicts or (name, value) lists) merged, later ones win"""
    if order not in ORDERS:
        raise ValueError(f'unknown order {order!r}')
    args = {}
    for layer in layers:
        if isinstance(layer, str):
            items = parse_lines(layer)
        elif isinstance(layer, dict):
            items = layer.items()
        else:
            items = layer
        for name, value in items:
            if order == 'last':
                args.pop(name, None)
            args[name] = str(value)
    return args


def format_args(args, style='compact'):
    """args.gn text of args, one line each"""
    if style not in STYLES:
        raise ValueError(f'unknown style {style!r}')
    separator = ' = ' if style == 'spaced' else '='
    return ''.join(f'{name}{separator}{value}\n' for name, value in args.items())


def merge_files(paths, *, order='first', style='compact', overrides=()):
    """args.gn text of the files at paths merged, then overrides ((name, value) pairs) over them"""
    layers = []
    for path in paths:
        with open(path, encoding='utf-8') as file:
            layers.append(parse_lines(file.read(), str(path)))
    layers.append(list(overrides))
    return format_args(merge(*layers, order=order), style)


def write_if_changed(path, text):
    """Writes text to path unless it holds exactly that; whether it wrote"""
    try:
        with open(path, encoding='utf-8', newline='') as file:
            if file.read() == text:
                return False
    except FileNotFoundError:
        pass
    temporary = f'{path}.new'
    with open(temporary, 'w', encoding='utf-8', newline='\n') as file:
        file.write(text)
    os.replace(temporary, path)
    return True


def _override(text):
    try:
        (pair,) = parse_lines(text, '--set')
    except (GnArgsError, ValueError) as error:
        raise argparse.ArgumentTypeError(f'expected NAME=VALUE, not {text!r}') from error
    return pair


def main(argv=None):
    from . import platforms  # pylint: disable=import-outside-toplevel

    parser = argparse.ArgumentParser(prog='gn-args', description=__doc__.split('\n\n', 1)[0])
    parser.add_argument('files', nargs='+', metavar='FILE')
    parser.add_argument('--platform', choices=platforms.names(),
                        help="the platform's order and style")
    parser.add_argument('--order', choices=ORDERS)
    parser.add_argument('--style', choices=STYLES)
    parser.add_argument('--set', type=_override, action='append', default=[], dest='overrides',
                        metavar='NAME=VALUE', help='an arg over all files (repeatable)')
    parser.add_argument('-o', '--output', help='write here instead of stdout')
    parser.add_argument('--if-changed', action='store_true',
                        help='with -o: leave the file alone when it holds the result already')
    args = parser.parse_args(argv)
    order, style = 'first', 'compact'
    if args.platform:
        adapter = platforms.get(args.platform)
        order, style = adapter.gn_order, adapter.gn_style
    order, style = args.order or order, args.style or style
    if args.if_changed and not args.output:
        parser.error('--if-changed needs -o')
    try:
        text = merge_files(args.files, order=order, style=style, overrides=args.overrides)
    except (GnArgsError, OSError) as error:
        print(f'gn-args: error: {error}', file=sys.stderr)
        return 1
    if not args.output:
        # Bytes where there are, so that Windows writes no \r before each \n.
        buffer = getattr(sys.stdout, 'buffer', None)
        if buffer is None:
            sys.stdout.write(text)
        else:
            sys.stdout.flush()
            buffer.write(text.encode('utf-8'))
            buffer.flush()
    elif args.if_changed:
        write_if_changed(args.output, text)
    else:
        with open(args.output, 'w', encoding='utf-8', newline='\n') as file:
            file.write(text)
    return 0
