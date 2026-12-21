"""The names of the remote cache's slots, as every platform builds and checks them.

A slot holds one manifest of action results (or, SLOT.thinlto, one ThinLTO cache archive).
reapi-trust-proxy accepts 1 to 64 of [A-Za-z0-9_.-] (manifest.go), and a slot's family is the
slot and every slot under it: SLOT.<anything>. The names:

    <prefix>-<arch>-<profile>[-nopgo][-repro][_e<N>]     a build's slot, e.g. linux-x64-official,
                                                         win-arm64-official, mac-arm64-official
    <prefix>-<arch>-repro-<run id in hex>                a repro build's own slot (one run's)
    SLOT.helium-<warm key>.shard-<n>                     a cache warm-up shard's, under SLOT
    SLOT.thinlto                                         the ThinLTO cache of SLOT
    <warm key> = <Helium version>-<helium-chromium commit, first 12>

_e<N> is the slot's epoch: raising it starts a new family that no manifest of an older epoch is a
member of, and the policy of attest.py (min_epoch) can then turn the older ones down. A build
without an epoch has the name it always had.

    python3 ci/zelium_ci slot build --platform linux --arch x64 [--no-pgo] [--repro] [--epoch N]
    python3 ci/zelium_ci slot repro --platform windows --arch x64 --run-id ID
    python3 ci/zelium_ci slot warm SLOT --warm-key KEY --shard N
    python3 ci/zelium_ci slot thinlto SLOT
    python3 ci/zelium_ci slot warm-key --helium-version V --helium-commit SHA
    python3 ci/zelium_ci slot check NAME... [--warm-key KEY --shards N]
"""

from __future__ import annotations

import argparse
import dataclasses
import re
import sys

MAX_LENGTH = 64
PATTERN = re.compile(r'[A-Za-z0-9_.-]{1,64}')
MAX_SHARDS = 16
THINLTO = '.thinlto'
EPOCH = '_e'


class SlotError(ValueError):
    """A slot name that reapi-trust-proxy would refuse, or one that does not fit"""


@dataclasses.dataclass(frozen=True)
class Slot:
    """A slot name, taken apart"""

    base: str
    epoch: int | None = None
    warm_key: str | None = None
    shard: int | None = None
    thinlto: bool = False

    @property
    def name(self):
        name = self.base + (f'{EPOCH}{self.epoch}' if self.epoch is not None else '')
        if self.warm_key is not None:
            name = f'{name}.helium-{self.warm_key}.shard-{self.shard}'
        return name + (THINLTO if self.thinlto else '')

    @property
    def family(self):
        """The build's slot this one belongs to: without warm-up shard and ThinLTO suffix"""
        return dataclasses.replace(self, warm_key=None, shard=None, thinlto=False).name

    def __str__(self):
        return self.name


def is_valid(name):
    return isinstance(name, str) and PATTERN.fullmatch(name) is not None


def validate(name):
    """Returns name if reapi-trust-proxy accepts it as a slot, else raises SlotError"""
    if not is_valid(name):
        raise SlotError(f'invalid slot {name!r} (want 1-{MAX_LENGTH} of [A-Za-z0-9_.-])')
    return name


def in_family(slot, family):
    """Whether slot is family or a slot under it, as reapi-trust-proxy's inSlotFamily"""
    return (is_valid(slot) and is_valid(family)
            and (slot == family or slot.startswith(family + '.')))


def _part(value, what):
    value = str(value)
    if not re.fullmatch(r'[A-Za-z0-9]+(?:[_-][A-Za-z0-9]+)*', value):
        raise SlotError(f'invalid {what} {value!r} for a slot name')
    if re.search(r'_e[0-9]+$', value):
        raise SlotError(f'the {what} {value!r} would read as an epoch')
    return value


def build_slot(prefix, arch, profile='official', *, pgo=True, repro=False, epoch=None):
    """A build's slot: <prefix>-<arch>-<profile>[-nopgo][-repro][_e<epoch>]

    zelium-linux names its slots linux-<arch>-official[-nopgo][-repro], zelium-windows its
    win-<arch>-<profile>, zelium-macos its mac-<arch>-official[-nopgo][-repro].
    """
    name = f'{_part(prefix, "platform prefix")}-{_part(arch, "arch")}-{_part(profile, "profile")}'
    name += ('' if pgo else '-nopgo') + ('-repro' if repro else '')
    if epoch is not None:
        if not isinstance(epoch, int) or epoch < 0:
            raise SlotError(f'an epoch is a number from 0, not {epoch!r}')
        name += f'{EPOCH}{epoch}'
    return validate(name)


def repro_slot(prefix, arch, run_id):
    """A repro build's own slot, by its workflow run: <prefix>-<arch>-repro-<run id in hex>"""
    return validate(f'{_part(prefix, "platform prefix")}-{_part(arch, "arch")}-repro-'
                    f'{int(run_id):x}')


def warm_key(helium_version, helium_chromium_commit):
    """The key of a Helium's cache warm-up: its version and its helium-chromium commit"""
    commit = str(helium_chromium_commit).lower()
    if not re.fullmatch(r'[0-9a-f]{12,40}', commit):
        raise SlotError(f'expected a commit hash, not {helium_chromium_commit!r}')
    if not re.fullmatch(r'[0-9A-Za-z][0-9A-Za-z.]*', str(helium_version)):
        raise SlotError(f'unexpected Helium version {helium_version!r}')
    return f'{helium_version}-{commit[:12]}'


def warm_slot(slot, key, shard):
    """The slot of warm-up shard number shard of key, under slot"""
    if not isinstance(shard, int) or not 1 <= shard <= MAX_SHARDS:
        raise SlotError(f'a shard is a number from 1 to {MAX_SHARDS}, not {shard!r}')
    if slot.endswith(THINLTO):
        raise SlotError(f'{slot} is a ThinLTO cache, not a build slot')
    return validate(f'{validate(slot)}.helium-{key}.shard-{shard}')


def warm_slots_fit(slot, key, shards=MAX_SHARDS):
    """Whether the longest warm-up slot of slot fits; the slot names that do not, if any"""
    longest = f'{slot}.helium-{key}.shard-{shards}'
    return [] if is_valid(longest) else [longest]


def thinlto_slot(slot):
    """The slot of slot's ThinLTO cache"""
    if slot.endswith(THINLTO):
        raise SlotError(f'{slot} is a ThinLTO cache already')
    return validate(validate(slot) + THINLTO)


def parse(name):
    """Takes a slot name apart into a Slot; raises SlotError for one that is not valid

    The name is read from its end: .thinlto, then .helium-<key>.shard-<n>, then _e<epoch>; what
    is left is the base, words joined by hyphens (or underscores, as in x86_64).
    """
    rest = validate(name)
    thinlto = rest.endswith(THINLTO)
    if thinlto:
        rest = rest[:-len(THINLTO)]
    key = shard = epoch = None
    match = re.fullmatch(r'(.+)\.helium-([A-Za-z0-9_.-]+)\.shard-([0-9]+)', rest)
    if match:
        rest, key, shard = match[1], match[2], int(match[3])
    match = re.fullmatch(r'(.+)_e([0-9]+)', rest)
    if match:
        rest, epoch = match[1], int(match[2])
    if not re.fullmatch(r'[A-Za-z0-9]+(?:[-_][A-Za-z0-9]+)*', rest):
        raise SlotError(f'{name!r} is not a slot name of zelium\'s builds')
    return Slot(rest, epoch, key, shard, thinlto)


def _platform(name):
    from . import platforms  # pylint: disable=import-outside-toplevel
    try:
        return platforms.get(name)
    except KeyError as error:
        raise argparse.ArgumentTypeError(str(error)) from error


def main(argv=None):
    parser = argparse.ArgumentParser(prog='slot', description=__doc__.split('\n\n', 1)[0])
    commands = parser.add_subparsers(dest='command', required=True)
    p = commands.add_parser('build', help="a build's slot")
    p.add_argument('--platform', type=_platform, required=True)
    p.add_argument('--arch', required=True)
    p.add_argument('--profile', default='official')
    p.add_argument('--no-pgo', action='store_true')
    p.add_argument('--repro', action='store_true')
    p.add_argument('--epoch', type=int)
    p = commands.add_parser('repro', help="a repro build's own slot")
    p.add_argument('--platform', type=_platform, required=True)
    p.add_argument('--arch', required=True)
    p.add_argument('--run-id', type=int, required=True)
    p = commands.add_parser('warm', help="a warm-up shard's slot")
    p.add_argument('slot')
    p.add_argument('--warm-key', required=True)
    p.add_argument('--shard', type=int, required=True)
    p = commands.add_parser('thinlto', help="a slot's ThinLTO cache slot")
    p.add_argument('slot')
    p = commands.add_parser('warm-key', help="a Helium's warm-up key")
    p.add_argument('--helium-version', required=True)
    p.add_argument('--helium-commit', required=True)
    p = commands.add_parser('check', help='check slot names; with --warm-key, their shards too')
    p.add_argument('names', nargs='+')
    p.add_argument('--warm-key')
    p.add_argument('--shards', type=int, default=MAX_SHARDS)
    args = parser.parse_args(argv)
    try:
        if args.command == 'build':
            print(build_slot(args.platform.slot_prefix, args.arch, args.profile,
                             pgo=not args.no_pgo, repro=args.repro, epoch=args.epoch))
        elif args.command == 'repro':
            print(repro_slot(args.platform.slot_prefix, args.arch, args.run_id))
        elif args.command == 'warm':
            print(warm_slot(args.slot, args.warm_key, args.shard))
        elif args.command == 'thinlto':
            print(thinlto_slot(args.slot))
        elif args.command == 'warm-key':
            print(warm_key(args.helium_version, args.helium_commit))
        else:
            bad = [name for name in args.names if not is_valid(name)]
            if args.warm_key:
                for name in args.names:
                    bad += warm_slots_fit(name, args.warm_key, args.shards)
            for name in bad:
                print(f'invalid slot {name!r} (want 1-{MAX_LENGTH} of [A-Za-z0-9_.-])',
                      file=sys.stderr)
            return 1 if bad else 0
    except SlotError as error:
        print(f'slot: error: {error}', file=sys.stderr)
        return 1
    return 0
