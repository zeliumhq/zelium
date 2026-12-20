"""gh attestation verify, with one of three verdicts for the file it checks.

    verified    GitHub has an attestation of the file's digest that passes every check: signed
                by the expected workflow on the expected ref, on a GitHub-hosted runner, and,
                when asked, in the expected workflow run and not revoked
    rejected    GitHub was asked and the file is not that: no attestation of its digest at all,
                or none that holds up. No retry changes this.
    unchecked   nobody could tell: GitHub or Sigstore did not answer (an outage, a rate limit, no
                network, no gh), after every attempt

Only `verified` may let a file in. A cache that finds its stored file `rejected` may replace it, so
that it heals; an `unchecked` one may be good, and stays.

The signer is checked with --cert-identity, which compares the certificate's workflow, file and
ref exactly, or with --signer-workflow, a pattern. With a run (run_invocation_uri), only an
attestation made in that workflow run counts, so that a job takes a file from the run it belongs
to and from no other run of the same workflow. revoked_digests and min_epoch (with the file's
epoch) turn files down that an attestation still vouches for. A file without an epoch counts as
epoch 0, so that min_epoch 0 turns nothing down.

A revocation file (--revoked-file, read_revoked()) lists revoked digests, one SHA-256 in hex per
line; '#' starts a comment and blank lines are skipped. Any other line fails the whole file, and
so the check: a typo must not quietly let a revoked file back in. A missing file is an error too,
unless the caller says it is optional (--revoked-file-optional).

    python3 ci/zelium_ci attest verify FILE --repo OWNER/REPO
        (--workflow FILE.yml | --cert-identity URI | --signer-workflow PATTERN)
        [--source-ref REF | --any-source-ref] [--allow-self-hosted-runners]
        [--run-id ID [--run-attempt N] | --run-invocation-uri URI]
        [--epoch N --min-epoch N] [--revoked-digest SHA256]...
        [--revoked-file PATH]... [--revoked-file-optional] [--output NAME]
        [--attempts N] [--delay S] [--timeout S] [--gh PROGRAM]

prints the verdict on its last line, writes it to the step output NAME, and exits 0 (verified),
1 (rejected) or 2 (unchecked); 3 when it is called wrong, the file is not there, or a revocation
file is missing or malformed.
"""

from __future__ import annotations

import argparse
import dataclasses
import enum
import hashlib
import json
import os
import re
import subprocess
import sys
import time
from typing import Callable, Sequence

from . import gha
from .retry import Backoff

GITHUB = 'https://github.com'
MAIN = 'refs/heads/main'

# What gh prints when it asked and the answer is no, which no retry changes: GitHub has no
# attestation of the digest (HTTP 404, or none of the predicate type), the signature or the
# signer's identity fails Sigstore's check ("verifying with issuer", "sigstore verification
# failed"), or a certificate's extension fails the policy ("policy verification failed",
# "expected SourceRepositoryRef to be ..., got ..." for --source-ref and the runner's
# environment). Anything else (a 5xx, a rate limit, a timeout, no network) leaves it unknown.
REJECTION = re.compile(
    r'HTTP 404|no attestations found|verifying with issuer|verification failed'
    r'|expected [A-Za-z]+ to be ', re.IGNORECASE)

# The longest gh may take for one attempt.
TIMEOUT = 300
# Windows' attempts and waits (5, 10, 20 s); a Linux job asked twice, 30 s apart.
BACKOFF = Backoff(attempts=4, delay=5)


class Verdict(str, enum.Enum):
    VERIFIED = 'verified'
    REJECTED = 'rejected'
    UNCHECKED = 'unchecked'

    def __str__(self):
        return self.value

    @property
    def exit_code(self):
        return {Verdict.VERIFIED: 0, Verdict.REJECTED: 1, Verdict.UNCHECKED: 2}[self]


# A check of gh's verified results: the reason to reject the file, or None.
Check = Callable[[list], 'str | None']


@dataclasses.dataclass(frozen=True)
class Policy:
    """What an attestation must say for the file to be verified

    Exactly one of cert_identity and signer_workflow. source_ref None accepts any ref; the
    default is main. run_invocation_uri: see run_invocation_uri(). min_epoch: see verify().
    """

    repo: str
    cert_identity: str | None = None
    signer_workflow: str | None = None
    source_ref: str | None = MAIN
    source_digest: str | None = None
    deny_self_hosted_runners: bool = True
    predicate_type: str | None = None
    run_invocation_uri: str | None = None
    min_epoch: int | None = None
    revoked_digests: frozenset = frozenset()
    checks: tuple = ()

    def __post_init__(self):
        if not re.fullmatch(r'[A-Za-z0-9_.-]+/[A-Za-z0-9_.-]+', self.repo or ''):
            raise ValueError(f'repo must be OWNER/REPO, not {self.repo!r}')
        if bool(self.cert_identity) == bool(self.signer_workflow):
            raise ValueError('give exactly one of cert_identity and signer_workflow')
        if self.min_epoch is not None and (not isinstance(self.min_epoch, int)
                                           or self.min_epoch < 0):
            raise ValueError(f'min_epoch must be a number from 0, not {self.min_epoch!r}')
        revoked = frozenset(digest.lower() for digest in self.revoked_digests)
        if any(not re.fullmatch(r'[0-9a-f]{64}', digest) for digest in revoked):
            raise ValueError('revoked digests are SHA-256 digests in hex')
        object.__setattr__(self, 'revoked_digests', revoked)
        object.__setattr__(self, 'checks', tuple(self.checks))


@dataclasses.dataclass
class Result:
    verdict: Verdict
    reason: str
    attempts: int = 0
    output: str = ''
    results: list = dataclasses.field(default_factory=list)

    def __bool__(self):
        return self.verdict is Verdict.VERIFIED


def workflow_identity(repo, workflow, ref=MAIN, server=GITHUB):
    """The certificate identity of a workflow's runs on ref, for --cert-identity"""
    if '/' in workflow:
        raise ValueError(f'a workflow file name, not a path: {workflow!r}')
    return f'{server}/{repo}/.github/workflows/{workflow}@{ref}'


def run_invocation_uri(repo, run_id, attempt=None, server=GITHUB):
    """The runInvocationURI of a workflow run, or of one attempt of it"""
    uri = f'{server}/{repo}/actions/runs/{int(run_id)}'
    return uri if attempt is None else f'{uri}/attempts/{int(attempt)}'


def run_matches(actual, expected):
    """Whether a certificate's runInvocationURI is of the expected run (or run attempt)"""
    if not actual or not expected:
        return False
    actual, expected = actual.rstrip('/'), expected.rstrip('/')
    if '/attempts/' in expected:
        return actual == expected
    return actual == expected or actual.startswith(expected + '/attempts/')


def certificates(results):
    """The certificate summaries of gh's --format json results"""
    found = []
    for result in results if isinstance(results, list) else []:
        try:
            certificate = result['verificationResult']['signature']['certificate']
        except (KeyError, TypeError):
            continue
        if isinstance(certificate, dict):
            found.append(certificate)
    return found


def classify(returncode, output):
    """The verdict of one gh run by its exit status and output, before the policy's own checks"""
    if returncode == 0:
        return Verdict.VERIFIED
    return Verdict.REJECTED if REJECTION.search(output or '') else Verdict.UNCHECKED


def gh_arguments(path, policy):
    """gh attestation verify's arguments for path under policy, JSON on stdout"""
    path = str(path)
    if path.startswith('-'):  # a file name, never a flag
        path = os.path.join('.', path)
    args = ['attestation', 'verify', path, '--repo', policy.repo]
    if policy.cert_identity:
        args += ['--cert-identity', policy.cert_identity]
    else:
        args += ['--signer-workflow', policy.signer_workflow]
    if policy.source_ref:
        args += ['--source-ref', policy.source_ref]
    if policy.source_digest:
        args += ['--source-digest', policy.source_digest]
    if policy.predicate_type:
        args += ['--predicate-type', policy.predicate_type]
    if policy.deny_self_hosted_runners:
        args.append('--deny-self-hosted-runners')
    return args + ['--format', 'json']


def file_digest(path):
    digest = hashlib.sha256()
    with open(path, 'rb') as file:
        for chunk in iter(lambda: file.read(1 << 20), b''):
            digest.update(chunk)
    return digest.hexdigest()


SHA256_HEX = re.compile(r'[0-9a-fA-F]{64}')


def read_revoked(path, *, optional=False):
    """The SHA-256 digests (lower-case hex) a revocation file lists, as a frozenset

    One digest per line; '#' starts a comment, blank lines are skipped. A line that is anything
    else raises ValueError, naming it, and so does a file that is not there, unless optional.
    """
    try:
        with open(path, 'rb') as file:
            text = file.read().decode('utf-8')
    except FileNotFoundError:
        if optional:
            return frozenset()
        raise ValueError(f'no revocation file at {path}') from None
    except (OSError, UnicodeDecodeError) as error:
        raise ValueError(f'cannot read the revocation file {path}: {error}') from None
    digests = set()
    for number, line in enumerate(text.splitlines(), 1):
        line = line.split('#', 1)[0].strip()
        if not line:
            continue
        if not SHA256_HEX.fullmatch(line):
            raise ValueError(f'{path}:{number}: not a SHA-256 digest in hex: {line[:80]!r}')
        digests.add(line.lower())
    return frozenset(digests)


def revoked(digests=(), files=(), *, optional=False):
    """digests and those of every revocation file in files, as one frozenset (see read_revoked)"""
    found = {str(digest).lower() for digest in digests}
    for path in files:
        found |= read_revoked(path, optional=optional)
    return frozenset(found)


def _local_rejection(path, policy, epoch):
    epoch = 0 if epoch is None else epoch
    if policy.min_epoch is not None and epoch < policy.min_epoch:
        return f'epoch {epoch} is older than the oldest one accepted, {policy.min_epoch}'
    if policy.revoked_digests and file_digest(path) in policy.revoked_digests:
        return 'its SHA-256 digest is revoked'
    return None


def _policy_rejection(results, policy):
    if policy.run_invocation_uri:
        runs = [certificate.get('runInvocationURI') for certificate in certificates(results)]
        if not any(run_matches(run, policy.run_invocation_uri) for run in runs):
            return (f'no attestation from the run {policy.run_invocation_uri} '
                    f'(found: {", ".join(str(run) for run in runs) or "none"})')
    for check in policy.checks:
        reason = check(results)
        if reason:
            return reason
    return None


def verify(path, policy, *, epoch=None, gh: Sequence[str] = ('gh',), backoff=BACKOFF,
           timeout=TIMEOUT, env=None, runner=subprocess.run, sleep=time.sleep, echo=print,
           warn=gha.warning):
    """gh attestation verify of path under policy: a Result with the verdict and the reason

    epoch: the file's epoch (from its slot, see slots.py), which policy.min_epoch must not be
    above. A failure that is not a rejection is tried again, backoff.attempts times in all.
    """
    if not os.path.isfile(path):
        raise FileNotFoundError(f'no file to verify at {path}')
    rejection = _local_rejection(path, policy, epoch)
    if rejection:
        return Result(Verdict.REJECTED, rejection)
    args = gh_arguments(path, policy)
    shown = ' '.join(['gh', *args[:2], str(path).replace('\\', '/').rsplit('/', 1)[-1], *args[3:]])
    output = ''
    for attempt in range(1, backoff.attempts + 1):
        echo(shown)
        try:
            done = runner([*gh, *args], capture_output=True, text=True, timeout=timeout,
                          env=env, check=False)
            code, stdout, stderr = done.returncode, done.stdout or '', done.stderr or ''
        except subprocess.TimeoutExpired:
            code, stdout, stderr = -1, '', f'gh attestation verify took over {timeout} s'
        except OSError as error:  # no gh: asking again finds none either
            return Result(Verdict.UNCHECKED, f'gh cannot run: {error}', attempt, str(error))
        output = stderr.strip()
        if output:
            echo(output)
        verdict = classify(code, stderr + '\n' + (stdout if code else ''))
        if verdict is Verdict.VERIFIED:
            try:
                results = json.loads(stdout) if stdout.strip() else []
            except ValueError:
                results = None
            if results is None or (policy.run_invocation_uri and not results):
                # gh said yes but printed no results to check: ask again.
                output = f'gh exited 0 without JSON results: {stdout[:200]!r}'
                verdict = Verdict.UNCHECKED
            else:
                rejection = _policy_rejection(results, policy)
                if rejection:
                    return Result(Verdict.REJECTED, rejection, attempt, output, results)
                count = len(results) if isinstance(results, list) else 0
                reason = (f'{count} attestation{"" if count == 1 else "s"} verified' if count
                          else 'verified')
                return Result(Verdict.VERIFIED, reason, attempt, output, results)
        if verdict is Verdict.REJECTED:
            return Result(Verdict.REJECTED, _last_line(output), attempt, output)
        if attempt < backoff.attempts:
            wait = backoff.wait(attempt)
            warn(f'gh attestation verify failed (attempt {attempt} of {backoff.attempts}, '
                 f'exit {code}). Trying again in {wait:g} s')
            sleep(wait)
    return Result(Verdict.UNCHECKED, _last_line(output) or 'gh attestation verify failed',
                  backoff.attempts, output)


def _last_line(text):
    lines = [line.strip() for line in (text or '').splitlines() if line.strip()]
    return lines[-1] if lines else ''


USAGE_ERROR = 3


class _Parser(argparse.ArgumentParser):
    """Exits 3 on a usage error, apart from the verdicts' 0, 1 and 2"""

    def error(self, message):
        self.print_usage(sys.stderr)
        self.exit(USAGE_ERROR, f'{self.prog}: error: {message}\n')


def _parser():
    parser = _Parser(prog='attest', description=__doc__.split('\n\n', 1)[0])
    commands = parser.add_subparsers(dest='command', required=True)
    p = commands.add_parser('verify', help='verify a file and print the verdict')
    p.add_argument('file')
    p.add_argument('--repo', required=True, help='OWNER/REPO whose attestations count')
    signer = p.add_mutually_exclusive_group(required=True)
    signer.add_argument('--workflow', help='the signing workflow file of --repo, on --ref')
    signer.add_argument('--cert-identity', help="the certificate's exact identity")
    signer.add_argument('--signer-workflow', help="gh's pattern of the signing workflow")
    p.add_argument('--ref', help="the ref --workflow's runs ran on (default: --source-ref)")
    ref = p.add_mutually_exclusive_group()
    ref.add_argument('--source-ref', default=MAIN)
    ref.add_argument('--any-source-ref', action='store_true')
    p.add_argument('--source-digest')
    p.add_argument('--predicate-type')
    p.add_argument('--allow-self-hosted-runners', action='store_true')
    run = p.add_mutually_exclusive_group()
    run.add_argument('--run-id', type=int, help='only an attestation made in this run of --repo')
    run.add_argument('--run-invocation-uri')
    p.add_argument('--run-attempt', type=int, help='with --run-id: only this attempt of it')
    p.add_argument('--epoch', type=int, help="the file's epoch")
    p.add_argument('--min-epoch', type=int, help='reject files of an older epoch')
    p.add_argument('--revoked-digest', action='append', default=[],
                   help='reject a file with this SHA-256 (repeatable)')
    p.add_argument('--revoked-file', action='append', default=[],
                   help='reject a file whose SHA-256 this file lists (repeatable)')
    p.add_argument('--revoked-file-optional', action='store_true',
                   help='a --revoked-file that is not there lists nothing')
    p.add_argument('--output', help='the step output to write the verdict to')
    p.add_argument('--attempts', type=int, default=BACKOFF.attempts)
    p.add_argument('--delay', type=float, default=BACKOFF.delay)
    p.add_argument('--timeout', type=float, default=TIMEOUT)
    p.add_argument('--gh', default='gh', help='the gh program')
    return parser


def main(argv=None, *, runner=subprocess.run, sleep=time.sleep):
    parser = _parser()
    args = parser.parse_args(argv)
    source_ref = None if args.any_source_ref else args.source_ref
    cert_identity = args.cert_identity
    if args.workflow:
        ref = args.ref or source_ref
        if not ref:
            parser.error('--workflow with --any-source-ref needs --ref')
        cert_identity = workflow_identity(args.repo, args.workflow, ref)
    elif args.ref:
        parser.error('--ref goes with --workflow')
    run_uri = args.run_invocation_uri
    if args.run_id is not None:
        run_uri = run_invocation_uri(args.repo, args.run_id, args.run_attempt)
    elif args.run_attempt is not None:
        parser.error('--run-attempt goes with --run-id')
    try:
        revoked_digests = revoked(args.revoked_digest, args.revoked_file,
                                  optional=args.revoked_file_optional)
        policy = Policy(args.repo, cert_identity=cert_identity,
                        signer_workflow=args.signer_workflow, source_ref=source_ref,
                        source_digest=args.source_digest,
                        deny_self_hosted_runners=not args.allow_self_hosted_runners,
                        predicate_type=args.predicate_type, run_invocation_uri=run_uri,
                        min_epoch=args.min_epoch, revoked_digests=revoked_digests)
        backoff = Backoff(attempts=args.attempts, delay=args.delay)
    except ValueError as error:
        parser.error(str(error))
    try:
        result = verify(args.file, policy, epoch=args.epoch, gh=(args.gh,), backoff=backoff,
                        timeout=args.timeout, runner=runner, sleep=sleep)
    except FileNotFoundError as error:
        print(f'attest: error: {error}', file=sys.stderr)
        return USAGE_ERROR
    print(f'{args.file}: {result.verdict} ({result.reason})' if result.reason
          else f'{args.file}: {result.verdict}', file=sys.stderr)
    print(result.verdict.value, flush=True)
    if args.output:
        gha.set_output(args.output, result.verdict.value)
    return result.verdict.exit_code
