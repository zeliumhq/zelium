"""The linker's ThinLTO cache from one build to the next, on Linux, Windows and macOS.

lld keeps the native object it generated for each ThinLTO module in out/Default/thinlto-cache, as
llvmcache-<KEY>. A link whose modules mostly did not change reads most of them from there instead
of generating them again. This moves the entries a build used between builds as one archive: the
job that finishes a build packs it, a job that runs no build code attests and publishes it to
<slot>.thinlto, and the next build verifies it before it unpacks it. Every read under the build
tree treats it as data the build wrote (files.py); archives are checked member by member and
unpacked into a fresh directory with O_EXCL and O_NOFOLLOW (archive.py).

    salt OUT_DIR                     the digest of the tree's link configuration (salt.py)
    mark OUT_DIR                     before a job builds: sets the entries' times back
    note OUT_DIR                     after a job that did not finish: records what it used
    pack OUT_DIR ARCHIVE SLOT        after the job that finished: archives what the build used
    check ARCHIVE SLOT               checks an archive's format and slot, and that it is whole:
                                     zstd's checksums, tar's end, nothing after it (the
                                     publishing job, before it attests the archive)
    verify ARCHIVE SLOT              gh attestation verify of a fetched archive, with the slot's
                                     epoch, --min-epoch, --revoked-digest and --revoked-file
                                     (attest.Policy)
    reset-marker --out PATH --slot SLOT
                                     writes the slot's reset marker (archive.reset_marker), for
                                     the publishing job to attest before `cache reset-file`
                                     pushes the same bytes: outputs path and sha256
    restore ARCHIVE SLOT OUT_DIR     unpacks a verified archive whose salt is the tree's
    aside OUT_DIR CHECK_DIR          sets the cache and the linked binaries aside (check.py);
                                     --from-release-file adds what a release list ships,
                                     --require-all fails for any binary the tree lacks
    targets CHECK_DIR                the binaries set aside, which the link without cache builds,
                                     one a line
    put-back CHECK_DIR OUT_DIR       puts them back after a link that did not finish
    verdict CHECK_DIR OUT_DIR        identical, differ or incomplete
    plan                             whether this build checks the cache (policy.py)
    stage-plan                       whether the finishing job compares and packages itself
                                     (--compare-only: compares, and leaves packaging to the
                                     package job)
    publish-action                   reset, publish or none, for the publishing job
    gate                             whether a release may ship this link (ok=true|false;
                                     fails a release that may not)

Each takes --platform (linux, windows or macos) where the format matters: zelium-thinlto-1 on
Linux, zelium-thinlto-win-1 on Windows, whose salts are those the platforms always computed, and
zelium-thinlto-mac-1 on macOS. targets, put-back and verdict take it too, and need it on macOS,
whose binaries are paths under obj/ with spaces in their names (check.py); there aside's output
binaries holds them one a line, not separated by spaces. Results go to the step outputs (and
stdout) as name=value; an error is a warning titled "ThinLTO cache" and exit status 1, except
for gate, which fails the step with an error.
"""

from __future__ import annotations

import argparse
import os
import sys
from pathlib import Path

from .. import attest, gha, retry, slots
from . import archive, cache, check, policy, salt
from .archive import RESET_MARKER
from .cache import BASE_FILE, CACHE_DIR, STATE_FILE
from .files import Refused

__all__ = ['archive', 'cache', 'check', 'policy', 'salt', 'Refused', 'RESET_MARKER',
           'BASE_FILE', 'CACHE_DIR', 'STATE_FILE', 'format_of', 'verify', 'before_build',
           'main']

TITLE = 'ThinLTO cache'


def _adapter(name):
    from .. import platforms  # pylint: disable=import-outside-toplevel
    try:
        return platforms.get(name)
    except KeyError as error:
        raise argparse.ArgumentTypeError(str(error)) from error


def format_of(platform):
    """The archive format of a platform (an adapter or its name)"""
    adapter = _adapter(platform)
    if not adapter.thinlto_format:
        raise Refused(f'{adapter.name} has no ThinLTO cache format')
    return adapter.thinlto_format


def output(**values):
    """name=value on stdout, and as step outputs"""
    for name, value in values.items():
        print(f'{name}={value}')
        gha.set_output(name, value)


def _epoch(text):
    value = str(text).strip()
    if not value:
        return None
    if not value.isdigit():
        raise argparse.ArgumentTypeError(f'an epoch is a number from 0, not {text!r}')
    return int(value)


def _revoked(args):
    try:
        return attest.revoked(args.revoked_digest, args.revoked_file,
                              optional=args.revoked_file_optional)
    except ValueError as error:
        raise Refused(f'the revoked digests cannot be read: {error}') from error


def verify(path, platform, slot, *, min_epoch=None, revoked_digests=(), **kwargs):
    """gh attestation verify of a ThinLTO archive fetched from slot: an attest.Result

    The signer is the platform's build workflow on main, on a GitHub-hosted runner; the epoch is
    the slot's (slots.py), which min_epoch must not be above; revoked_digests turns archives down
    that an attestation still vouches for.
    """
    adapter = _adapter(platform)
    epoch = slots.parse(slot).epoch
    policy_ = adapter.attest_policy(min_epoch=min_epoch,
                                    revoked_digests=frozenset(revoked_digests))
    return attest.verify(path, policy_, epoch=epoch, **kwargs)


def before_build(out_dir, platform, environ=None):
    """Before a job builds: restore once per build, mark in every job of a publishing build

    ZELIUM_THINLTO_SLOT names the slot (nothing happens without it). The first job (no
    zelium-thinlto-base yet) restores ZELIUM_THINLTO_ARCHIVE when it is there, still of the
    SHA-256 that was verified (ZELIUM_THINLTO_SHA256), and removes it; else the build links cold.
    ZELIUM_THINLTO_MARK=true marks the entries. Never fails the build: without the cache, the link
    generates every module itself.
    """
    environ = os.environ if environ is None else environ
    slot = environ.get('ZELIUM_THINLTO_SLOT', '')
    if not slot:
        return None
    out_dir = Path(out_dir)
    status = None
    try:
        slots.validate(slot)
        fmt = format_of(platform)
        path = environ.get('ZELIUM_THINLTO_ARCHIVE', '')
        if not os.path.lexists(out_dir / BASE_FILE):
            if path and os.path.isfile(path):
                try:
                    expected = environ.get('ZELIUM_THINLTO_SHA256', '').lower() or None
                    status = cache.restore(path, slot, out_dir, fmt, expected,
                                           environ=environ)['status']
                finally:
                    os.remove(path)
            else:
                cache.write_base(out_dir, 'cold')
                status = 'cold'
                print('No ThinLTO cache to restore: the build links without one')
        if environ.get('ZELIUM_THINLTO_MARK') == 'true':
            mode, count = cache.mark(out_dir)
            print(f'{count} ThinLTO cache entries marked ({mode})')
    except (OSError, Refused, slots.SlotError) as error:
        gha.warning(str(error), title=TITLE)
    sys.stdout.flush()
    return status


# --- The command line. ---

def _bool(text):
    value = str(text).strip().lower()
    if value in ('true', '1', 'yes'):
        return True
    if value in ('false', '0', 'no', ''):
        return False
    raise argparse.ArgumentTypeError(f'expected true or false, not {text!r}')


def _slot(text):
    try:
        return slots.validate(text)
    except slots.SlotError as error:
        raise argparse.ArgumentTypeError(str(error)) from error


def _parser():
    parser = argparse.ArgumentParser(prog='thinlto', description=__doc__.split('\n\n', 1)[0])
    commands = parser.add_subparsers(dest='command', required=True)

    def command(name, help_, *, platform=False):
        p = commands.add_parser(name, help=help_)
        if platform:
            p.add_argument('--platform', type=_adapter, required=platform != 'optional',
                           help=None if platform is True else
                           'the platform that set them aside: macos for paths under obj/')
        return p

    p = command('salt', 'the digest of the link configuration', platform=True)
    p.add_argument('out_dir')
    p.add_argument('--helium-key', help='default: HELIUM_KEY')
    p = command('mark', 'before a job builds: set the entries\' times back')
    p.add_argument('out_dir')
    p = command('note', 'after a job that did not finish: record what it used')
    p.add_argument('out_dir')
    p = command('pack', 'archive the entries the build used', platform=True)
    p.add_argument('out_dir')
    p.add_argument('archive')
    p.add_argument('slot', type=_slot)
    p.add_argument('--helium-key')
    p = command('check', "check an archive's format and slot", platform=True)
    p.add_argument('archive')
    p.add_argument('slot', type=_slot)
    for name in ('verify', 'restore'):
        p = command(name, 'verify a fetched archive\'s attestation' if name == 'verify'
                    else 'unpack an archive whose salt is the tree\'s', platform=True)
        p.add_argument('archive')
        p.add_argument('slot', type=_slot)
        if name == 'restore':
            p.add_argument('out_dir')
            p.add_argument('--expected-sha256', help='the digest the archive was verified as')
            p.add_argument('--verify', action='store_true',
                           help='verify its attestation first; unless verified, link cold')
            p.add_argument('--helium-key')
        p.add_argument('--min-epoch', type=_epoch, help='empty or 0: none')
        p.add_argument('--revoked-digest', action='append', default=[])
        p.add_argument('--revoked-file', action='append', default=[])
        p.add_argument('--revoked-file-optional', action='store_true')
        p.add_argument('--attempts', type=int, default=attest.BACKOFF.attempts)
        p.add_argument('--gh', default='gh')
    p = command('aside', 'set the cache and the linked binaries aside', platform=True)
    p.add_argument('out_dir')
    p.add_argument('check_dir')
    p.add_argument('--binary', action='append', default=[],
                   help='compare only this binary (repeatable); default: all the platform links')
    p.add_argument('--from-release-file', action='append', default=[],
                   help="also every .exe and .dll this chrome.release or FILES.cfg ships")
    p.add_argument('--release-arch', help="FILES.cfg's architecture (32bit, 64bit, arm64)")
    p.add_argument('--require-all', action='store_true',
                   help='fail when the tree lacks any of the binaries, instead of skipping it')
    p = command('reset-marker', "write a slot's reset marker, to attest")
    p.add_argument('--out', required=True)
    p.add_argument('--slot', type=_slot, required=True)
    p = command('targets', 'the binaries set aside, one a line', platform='optional')
    p.add_argument('check_dir')
    p = command('put-back', 'put the cache and binaries back', platform='optional')
    p.add_argument('check_dir')
    p.add_argument('out_dir')
    p = command('verdict', 'compare the links with and without the cache', platform='optional')
    p.add_argument('check_dir')
    p.add_argument('out_dir')
    p = command('plan', 'whether this build checks the ThinLTO cache')
    p.add_argument('--mode', default='auto', help='auto, always or never (or true, false)')
    p.add_argument('--release', type=_bool, default=False)
    p.add_argument('--base', help="the link's base; anything but an archive's digest: no check")
    p.add_argument('--schedule', action='store_true', help='plan before the base is known')
    p.add_argument('--eligible', type=_bool, default=True)
    p.add_argument('--why-not', default='', help='the reason when not eligible')
    p.add_argument('--legacy-job', help='also count the conclusions of jobs named ...this')
    p.add_argument('--repo', default=os.environ.get('GITHUB_REPOSITORY'))
    p.add_argument('--run-id', default=os.environ.get('GITHUB_RUN_ID'))
    p.add_argument('--gh', default='gh')
    p = command('stage-plan', 'whether the finishing job compares and packages itself')
    p.add_argument('--finished', type=_bool, required=True)
    p.add_argument('--restored', type=_bool, required=True)
    p.add_argument('--check', type=_bool, required=True)
    p.add_argument('--mark', type=_bool, default=True)
    p.add_argument('--package-allowed', type=_bool, default=True)
    p.add_argument('--elapsed', type=int, required=True, help='seconds since the job started')
    p.add_argument('--job-minutes', type=int, required=True)
    p.add_argument('--compare-only', action='store_true',
                   help='compare here when there is time; never package here')
    p.add_argument('--check-reserve-minutes', type=int,
                   help=f'the time a comparison needs (default {policy.CHECK_RESERVE // 60})')
    p = command('publish-action', 'reset, publish or none')
    p.add_argument('--verdict', default='')
    p.add_argument('--archive-sha256', default='')
    p.add_argument('--base', default='')
    p.add_argument('--checked', type=_bool, default=False)
    p = command('gate', 'whether a release may ship this link')
    p.add_argument('--release', type=_bool, required=True)
    p.add_argument('--base', default='')
    p.add_argument('--verdict', default='')
    p.add_argument('--allow-earlier-checks', action='store_true',
                   help='let a release ship a restored cache this run did not check')
    return parser


def _summary(text):
    print(text)
    gha.summary(text)


def _run(args):  # pylint: disable=too-many-branches,too-many-return-statements
    if args.command == 'salt':
        print(salt.salt(args.out_dir, format_of(args.platform), args.helium_key))
    elif args.command == 'mark':
        mode, count = cache.mark(args.out_dir)
        print(f'{count} ThinLTO cache entries marked ({mode})')
        output(mode=mode, entries=count)
    elif args.command == 'note':
        state, entries, used = cache.note(args.out_dir)
        print(f'{len(entries)} entries in the ThinLTO cache; this job read or wrote {len(used)}, '
              f'the build so far {len(state["used"])}')
        output(used=len(state['used']))
    elif args.command == 'pack':
        output(**cache.pack(args.out_dir, args.archive, args.slot, format_of(args.platform),
                            args.helium_key))
    elif args.command == 'check':
        meta = archive.read(args.archive, format_of(args.platform), args.slot)
        print(f'{args.archive}: {meta["entries"]} entries, {meta["bytes"]} bytes, '
              f'slot {args.slot}')
        output(entries=meta['entries'], bytes=meta['bytes'])
    elif args.command == 'verify':
        result = verify(args.archive, args.platform, args.slot, min_epoch=args.min_epoch,
                        revoked_digests=_revoked(args), gh=(args.gh,),
                        backoff=retry.Backoff(attempts=args.attempts, delay=attest.BACKOFF.delay))
        print(f'{args.archive}: {result.verdict} ({result.reason})', file=sys.stderr)
        output(verdict=result.verdict.value)
        return result.verdict.exit_code
    elif args.command == 'restore':
        expected = args.expected_sha256
        if args.verify:
            result = verify(args.archive, args.platform, args.slot, min_epoch=args.min_epoch,
                            revoked_digests=_revoked(args), gh=(args.gh,),
                            backoff=retry.Backoff(attempts=args.attempts,
                                                  delay=attest.BACKOFF.delay))
            if not result:
                cache.write_base(args.out_dir, 'cold')
                gha.warning(f'not restored: the archive is {result.verdict} ({result.reason}); '
                            'the build links without a cache', title=TITLE)
                output(status=f'{result.verdict}', restored=0)
                return 0
            expected = expected or attest.file_digest(args.archive)
        done = cache.restore(args.archive, args.slot, args.out_dir, format_of(args.platform),
                             expected, args.helium_key)
        output(status=done['status'], restored=done['restored'])
    elif args.command == 'aside':
        binaries = list(args.binary or check.default_binaries(args.platform))
        for path in args.from_release_file:
            binaries += check.release_binaries(path, args.release_arch)
        binaries = list(dict.fromkeys(binaries))
        present = check.aside(args.out_dir, args.check_dir, binaries,
                              check.ADVISORY.get(args.platform.name, ()),
                              require_all=args.require_all,
                              alternatives=check.ALTERNATIVES.get(args.platform.name, ()),
                              nested_names=check.nested(args.platform))
        # Names with spaces (macOS) one a line, so that no reader splits one.
        output(binaries=('\n' if check.nested(args.platform) else ' ').join(present))
    elif args.command == 'reset-marker':
        data = archive.reset_marker(args.slot)
        directory = os.path.dirname(os.path.abspath(args.out))
        os.makedirs(directory, exist_ok=True)
        with open(args.out, 'wb') as file:
            file.write(data)
        print(f'{args.out}: the reset marker of {args.slot}')
        output(path=args.out, sha256=attest.file_digest(args.out))
    elif args.command == 'targets':
        print('\n'.join(check.read_aside(args.check_dir,
                                         nested_names=check.nested(args.platform))[0]))
    elif args.command == 'put-back':
        check.put_back(args.check_dir, args.out_dir, nested_names=check.nested(args.platform))
    elif args.command == 'verdict':
        found = check.verdict(args.check_dir, args.out_dir,
                              nested_names=check.nested(args.platform))
        output(result=found['result'], binary=found['binary'], identical=found['identical'],
               differ=found['differ'], missing=found['missing'],
               **{'advisory-differ': found['advisory-differ']})
    elif args.command == 'plan':
        decision = policy.plan(args.mode, repo=args.repo, run_id=args.run_id,
                               release=args.release,
                               base=None if args.schedule else (args.base or ''),
                               eligible=args.eligible, ineligible_reason=args.why_not,
                               legacy_job=args.legacy_job, gh=(args.gh,))
        output(check=str(decision.value).lower())
        _summary(f'ThinLTO cache check: **{str(decision.value).lower()}** ({decision.reason})')
    elif args.command == 'stage-plan':
        reserve = {} if args.check_reserve_minutes is None else {
            'check_reserve': args.check_reserve_minutes * 60}
        found = policy.stage_plan(finished=args.finished, restored=args.restored,
                                  check=args.check, mark=args.mark,
                                  package_allowed=args.package_allowed,
                                  elapsed_seconds=args.elapsed,
                                  job_seconds=args.job_minutes * 60,
                                  compare_only=args.compare_only, **reserve)
        print(found.reason)
        output(**{'check-required': str(found.check_required).lower(),
                  'check-here': str(found.check_here).lower(),
                  'package-here': str(found.package_here).lower()})
    elif args.command == 'publish-action':
        try:
            action, reason = policy.publish_action(args.verdict, args.archive_sha256, args.base,
                                                   args.checked)
        except ValueError as error:
            gha.error(str(error), title=TITLE)
            return 1
        output(action=action)
        _summary(f'ThinLTO cache of this build: **{action}** ({reason})')
    elif args.command == 'gate':
        # ok judges the link as a release's: what a job that attests packages requires. Only a
        # release fails on it.
        decision = policy.gate(release=True, base=args.base, verdict=args.verdict,
                               require_same_run_check=not args.allow_earlier_checks)
        output(ok=str(decision.value).lower())
        if not decision and args.release:
            gha.error(decision.reason, title=TITLE)
            return 1
        print(f'ThinLTO gate: {decision.reason}')
    return 0


def main(argv=None):
    args = _parser().parse_args(argv)
    try:
        return _run(args)
    except (Refused, OSError, slots.SlotError) as error:
        gha.warning(str(error), title=TITLE)
        return 1
