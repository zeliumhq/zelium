"""The platforms zelium builds on, by name: get('linux'), get('windows'), get('macos').

Another platform is a module here with its PlatformAdapter, registered below or with register().

    python3 ci/zelium_ci platform NAME      prints the adapter's data as JSON
"""

import json
import sys

from .base import PlatformAdapter
from .linux import LINUX
from .macos import MACOS
from .windows import WINDOWS

_ADAPTERS = {}


def register(adapter):
    """Makes adapter known by its name and aliases; a name may be registered once"""
    if not isinstance(adapter, PlatformAdapter):
        raise TypeError(f'not a PlatformAdapter: {adapter!r}')
    for name in (adapter.name, *adapter.aliases):
        if name in _ADAPTERS:
            raise ValueError(f'a platform named {name!r} is registered already')
    for name in (adapter.name, *adapter.aliases):
        _ADAPTERS[name] = adapter
    return adapter


def get(name):
    """The adapter of a platform by its name or alias; KeyError for an unknown one"""
    if isinstance(name, PlatformAdapter):
        return name
    try:
        return _ADAPTERS[str(name).lower()]
    except KeyError:
        raise KeyError(f'unknown platform {name!r}; known: {", ".join(names())}') from None


def names():
    """The platforms' names (not their aliases), sorted"""
    return sorted({adapter.name for adapter in _ADAPTERS.values()})


def adapters():
    return [get(name) for name in names()]


register(LINUX)
register(WINDOWS)
register(MACOS)


def main(argv=None):
    argv = sys.argv[1:] if argv is None else argv
    usage = f'usage: platform NAME  ({", ".join(names())})'
    if argv in (['-h'], ['--help']):
        print(f'{usage}\n\nThe adapter of a platform (or an alias of one), as JSON.')
        return 0
    if len(argv) != 1 or argv[0].startswith('-'):
        print(usage, file=sys.stderr)
        return 2
    try:
        adapter = get(argv[0])
    except KeyError as error:
        print(f'platform: error: {error.args[0]}', file=sys.stderr)
        return 2
    print(json.dumps(adapter.describe(), indent=2))
    return 0


__all__ = ['PlatformAdapter', 'LINUX', 'WINDOWS', 'MACOS', 'register', 'get', 'names',
           'adapters']
