"""The remote cache's warm-up for a new Helium release, on Linux and on Windows.

Before zelium moves to a new Helium, a set of jobs compile that Helium's build in parallel, each a
share of the compiles, with the remote cache in write mode; the first zelium build on that Helium
then finds most of its compiles in the cache. Two parts:

    patches.py   zelium (and a platform's own series and files) into the new Helium's tree, file
                 by file, as much as goes in without a conflict; revertable
    targets.py   one shard's share of the compiles of the platform's release targets

    python3 ci/zelium_ci warm apply TREE --zelium DIR [--layer LABEL:PATCHES[:OVERLAY]]...
        [--state DIR] [--report FILE] [--no-build-files] [--patch PROGRAM]
    python3 ci/zelium_ci warm revert TREE STATE
    python3 ci/zelium_ci warm pick --platform P SHARD SHARDS TARGETS STATS.json
        [--graph FILE] [--source-dir DIR] [--ninja OUT_DIR] [--root TARGET]...
    python3 ci/zelium_ci warm shard --shards N OUTPUT...

pick reads the graph from --graph or stdin, writes the shard's outputs to TARGETS (one a line) and
the stats to STATS.json; --ninja also writes OUT_DIR/zelium_warm.ninja for them. Exit status 1
when the warm-up cannot go on, 2 for a usage error.
"""

from __future__ import annotations

import argparse
import json
import sys
from pathlib import Path

from .patches import (BUILD_FILE_SUFFIXES, State, WarmError, apply, apply_series, copy_new_files,
                      read_series, revert, safe_path, sections, zelium_layers)
from .targets import MAX_SHARDS, needed, pick, read_graph, shard_of, write_ninja

__all__ = ['BUILD_FILE_SUFFIXES', 'MAX_SHARDS', 'State', 'WarmError', 'apply', 'apply_series',
           'copy_new_files', 'needed', 'pick', 'read_graph', 'read_series', 'revert', 'safe_path',
           'sections', 'shard_of', 'write_ninja', 'zelium_layers', 'main']


def _adapter(name):
    from .. import platforms  # pylint: disable=import-outside-toplevel
    try:
        return platforms.get(name)
    except KeyError as error:
        raise argparse.ArgumentTypeError(str(error)) from error


def _layer(text):
    """LABEL:PATCHES[:OVERLAY]; an empty PATCHES is none"""
    parts = text.split(':')
    # A Windows path has a drive letter: C:\x splits into two parts that belong together.
    merged = []
    for part in parts:
        if merged and len(merged[-1]) == 1 and merged[-1].isalpha() and part.startswith(('\\', '/')):
            merged[-1] += ':' + part
        else:
            merged.append(part)
    if len(merged) not in (2, 3) or not merged[0]:
        raise argparse.ArgumentTypeError(f'a layer is LABEL:PATCHES[:OVERLAY], not {text!r}')
    label, patches = merged[0], merged[1] or None
    overlay = merged[2] if len(merged) == 3 and merged[2] else None
    return label, patches and Path(patches), overlay and Path(overlay)


def _parser():
    parser = argparse.ArgumentParser(prog='warm', description=__doc__.split('\n\n', 1)[0])
    commands = parser.add_subparsers(dest='command', required=True)
    p = commands.add_parser('apply', help='zelium into a newer Helium, file by file')
    p.add_argument('tree')
    p.add_argument('--zelium', required=True, help='a checkout of zelium')
    p.add_argument('--layer', type=_layer, action='append', default=[],
                   help="another series after zelium's: LABEL:PATCHES[:OVERLAY]")
    p.add_argument('--state', help='keep Helium\'s copies here, for revert')
    p.add_argument('--report', help='write the JSON report here')
    p.add_argument('--no-build-files', action='store_true')
    p.add_argument('--patch', help='GNU patch (default: patch on PATH)')
    p = commands.add_parser('revert', help='put the tree back as Helium has it')
    p.add_argument('tree')
    p.add_argument('state')
    p = commands.add_parser('pick', help="one shard's share of the compiles")
    p.add_argument('--platform', type=_adapter, required=True)
    p.add_argument('shard', type=int)
    p.add_argument('shards', type=int)
    p.add_argument('targets')
    p.add_argument('stats')
    p.add_argument('--graph', help='siso query graph output (default: stdin)')
    p.add_argument('--root', action='append', default=[],
                   help="a target to warm instead of the platform's release targets")
    p.add_argument('--source-dir', help="count the shards' bytes of source, relative to this")
    p.add_argument('--ninja', metavar='OUT_DIR', help='also write OUT_DIR/zelium_warm.ninja')
    p = commands.add_parser('shard', help='the shard of each output path')
    p.add_argument('--shards', type=int, required=True)
    p.add_argument('outputs', nargs='+')
    return parser


def main(argv=None):
    args = _parser().parse_args(argv)
    try:
        if args.command == 'apply':
            apply(args.tree, zelium_layers(args.zelium, args.layer), state_dir=args.state,
                  report_path=args.report, no_build_files=args.no_build_files,
                  patch_bin=args.patch)
        elif args.command == 'revert':
            revert(args.tree, args.state)
            print('zelium taken out of the tree again')
        elif args.command == 'pick':
            if args.graph:
                with open(args.graph, encoding='utf-8') as graph:
                    mine, stats = pick(graph, args.shard, args.shards, args.platform,
                                       roots=args.root, source_dir=args.source_dir)
            else:
                mine, stats = pick(sys.stdin, args.shard, args.shards, args.platform,
                                   roots=args.root, source_dir=args.source_dir)
            Path(args.targets).write_text(''.join(f'{target}\n' for target in mine),
                                          encoding='utf-8')
            Path(args.stats).write_text(json.dumps(stats, sort_keys=True) + '\n',
                                        encoding='utf-8')
            if args.ninja:
                write_ninja(args.ninja, mine)
            roots = args.root or args.platform.roots
            print(f'{stats["compiles"]} compiles in the {stats["steps"]} steps of '
                  f'{" and ".join(roots)}; shard {args.shard} of {args.shards} takes {len(mine)}')
            print('compiles per shard: ' + ' '.join(str(c) for c in stats['shard_compiles']))
        else:
            if not 1 <= args.shards <= MAX_SHARDS:
                print(f'warm: error: --shards is 1 to {MAX_SHARDS}', file=sys.stderr)
                return 2
            for output in args.outputs:
                print(f'{shard_of(output, args.shards)} {output}')
    except (WarmError, FileNotFoundError, ValueError, KeyError) as error:
        print(f'warm: error: {error}', file=sys.stderr)
        return 1
    return 0
