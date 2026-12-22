"""zelium's remote compile cache in a CI job, from the slot's manifest to the one a publish job
signs, in one supervised step.

The cache server is untrusted storage. reapi-trust-proxy (tools/reapi-trust-proxy, see proxy.py)
sits between siso and the server: it checks the SHA-256 of every blob it hands siso, and takes
action results only from this build and from manifests that gh attestation verify shows the
platform's own workflows on main signed (attest.py, with an exact --cert-identity, on a
GitHub-hosted runner, with min_epoch and revoked digests when given). A build step runs

    python3 ci/zelium_ci cache run --platform linux|windows|macos --mode off|read|write
        --slot SLOT [--signer-workflow FILE] [--warm-key KEY] [--thinlto-out PATH]
        [--thinlto-archive PATH] [--thinlto-base-in cold|SHA256] [--repo OWNER/REPO] [--min-epoch N]
        [--revoked-digest SHA256]... [--revoked-file PATH]... [--revoked-file-optional]
        [--proxy PATH --proxy-sha256 HEX | --zelium-root DIR] [--go PROGRAM] [--go-cache DIR]
        [--listen-host IP] [--mem-budget-mib N] [--state-dir DIR] [--manifest-out PATH]
        [--stats-out PATH] [--ok-status CODES] [--address-env NAME]... [--mode-env NAME]...
        [--forward-output NAME]... [--allow-workflow-commands] [--cwd DIR]
        -- BUILD COMMAND...

which, in order:
  1. checks the settings: without the cache's secrets (ZELIUM_CACHE_ENDPOINT, _CA_CERT,
     _CLIENT_CERT, _CLIENT_KEY) or with an endpoint that is not grpcs://HOST:PORT the build runs
     without the cache (off); only main's own builds on GitHub-hosted runners write
  2. builds reapi-trust-proxy from this checkout (or takes --proxy, checked against
     --proxy-sha256), and writes the client key, readable by this user alone
  3. pulls the slot's manifest, and loads it only when gh attestation verify and the proxy's
     inspect accept it; with --warm-key, each warm-up shard's manifest of that Helium likewise
     (signed by the warm-up's workflow); with --thinlto-out, the slot's ThinLTO cache archive, or
     the reset marker a check left there (signed too, and bound to the slot). All
     the pulls' output goes to pull.log, and a SECURITY: line there (a blob that did not match its
     digest) fails the job at once, before it builds anything. A server that cannot be reached
     makes the build read-only, so that siso does not wait on uploads to it
  4. starts the proxy, without the warm-up's manifests and then without the slot's own when it
     refuses them, and deletes the client key once it serves
  5. runs the build command as untrusted code (proxy.run_untrusted), with the proxy's address in
     ZELIUM_REAPI_ADDRESS and the mode in ZELIUM_REAPI_MODE (and the --address-env and --mode-env
     names), and with --forward-output names it may report in the file ZELIUM_CHILD_OUTPUT names
  6. stops the proxy, and decides (decide_publish) whether the manifest it saved may be handed to
     a publish job: the job fails for a SECURITY: line in any log or a CAS mismatch count that is
     missing, not an integer from 0, or not 0
  7. writes the step outputs, and only then: cache-mode, base, warm-manifests, thinlto,
     thinlto-sha256, build-status, build-ok, cas-mismatches, ac-writes, should-publish,
     publish-reason, manifest, manifest-sha256 and security; with --thinlto-out,
     --thinlto-base-in or --thinlto-archive also thinlto-base; with --thinlto-archive also
     thinlto-check, thinlto-publish, thinlto-reset, thinlto-reason and thinlto-archive-sha256

and exits with the build's status (0 for the --ok-status ones), or 1 when the cache failed the job.

thinlto-base, what the link started from, is this process's own finding, never the build's word
(trusted_thinlto_base): the SHA-256 of the verified archive it put at --thinlto-out for the build,
or the one --thinlto-base-in names (an earlier job's thinlto-base, handed on through job outputs);
'cold' when neither job handed the build an archive; '' when nothing is known. A build that
restored no archive it was given still counts as restored, so a link that may have used it is
published only after a check.

--min-epoch N (an empty value or 0: none) turns down every file of an epoch below N (attest.py,
with the epoch of the slot it came from), and a slot whose own epoch is below N fails the job:
its manifests would all be turned down. --revoked-file reads the digests of attest.read_revoked;
a malformed file fails the job.

The other subcommands:

    cache check --mode M --slot SLOT          whether the cache can run: outputs enabled, mode
    cache pull-manifests --platform P --mode M --slot SLOT [...] --state-dir DIR
                                              step 3 alone: the verified files stay in DIR, and
                                              their paths are printed as JSON
    cache decide [--mode M --base B --build-ok ...] [--thinlto-base B --thinlto-check C ...]
                                              decide_publish on the given state: should-publish,
                                              thinlto-publish, thinlto-reset
    cache cleanup [--state-dir DIR]           deletes the state directory and the client key

and those of the jobs that publish, which run no build code. Each needs --mode write, takes the
proxy as `run` does (--proxy PATH --proxy-sha256 HEX, which `proxy build` reports, or built from
--zelium-root) and the cache's secrets to push:

    cache inspect-manifest --manifest PATH --expected-sha256 HEX --slot SLOT --mode write
        [--output NAME]                       checks the manifest a build job saved against the
                                              digest it reported and with the proxy's inspect,
                                              and copies it where the attestation step signs it:
                                              the copy's path, as the step output NAME (manifest)
    cache publish-manifest --manifest PATH --expected-sha256 HEX --slot SLOT --mode write
                                              checks it the same way, then pushes it
    cache publish-file --file PATH --expected-sha256 HEX --slot SLOT --base cold|SHA256
        --mode write [--revoked-digest SHA256]... [--revoked-file PATH]...
                                              pushes a file (a ThinLTO cache archive, which
                                              `thinlto check` checked) if the slot still holds
                                              what the build started from, by stat-file, for
                                              every base: SHA256, the archive it restored; cold,
                                              nothing usable (no file, a reset marker or a
                                              revoked digest). A slot that cannot be read, or
                                              that got something else since, is left alone
    cache reset-file --slot SLOT --mode write [--expected-sha256 HEX]
                                              replaces a slot's file with its reset marker
                                              (thinlto.archive.reset_marker, the same bytes
                                              `thinlto reset-marker` writes for the attestation
                                              step; --expected-sha256 checks they are), which
                                              builds take for none: they link cold
"""

from __future__ import annotations

import argparse
import contextlib
import dataclasses
import hashlib
import json
import os
import re
import shutil
import subprocess
import sys
import tempfile
import time

from . import artifact, attest, gha, platforms, proxy, siso, slots
from .retry import Backoff
# What a ThinLTO cache check that found differences puts in the slot, which no one signs: builds
# then link cold. And the biggest archive a build fetches, the biggest that `thinlto pack` writes:
# the server must not fill the runner's disk.
from .thinlto.archive import MAX_ARCHIVE as THINLTO_MAX_SIZE
from .thinlto.archive import RESET_MARKER as THINLTO_RESET_MARKER
from .thinlto.archive import reset_marker as thinlto_reset_marker
from .thinlto.archive import reset_marker_slot as thinlto_reset_marker_slot
from .thinlto.files import Refused as ThinltoRefused

MODES = siso.MODES
SECRETS = ('ZELIUM_CACHE_ENDPOINT', 'ZELIUM_CACHE_CA_CERT', 'ZELIUM_CACHE_CLIENT_CERT',
           'ZELIUM_CACHE_CLIENT_KEY')
PKI_FILES = (('ca.crt', 'ZELIUM_CACHE_CA_CERT'), ('client.crt', 'ZELIUM_CACHE_CLIENT_CERT'),
             ('client.key', 'ZELIUM_CACHE_CLIENT_KEY'))
ENDPOINT = re.compile(r'grpcs://(\[[0-9A-Fa-f:.]+\]|[A-Za-z0-9._-]+):[0-9]{1,5}')
# <Helium version>-<first 12 hex digits of its commit> (slots.warm_key).
WARM_KEY = re.compile(r'[0-9]{1,4}(\.[0-9]{1,4}){3}-[0-9a-f]{12}')
# The proxy's memory for blobs in flight, where a platform needs less than its default: the Linux
# build's container wants the runner's memory, and so does the macOS build on the 14 GiB of
# macos-26-intel, whose ThinLTO link of the framework takes most of it.
MEM_BUDGET_MIB = {'linux': 512, 'macos': 512}
MAIN = attest.MAIN
CHILD_OUTPUT_ENV = 'ZELIUM_CHILD_OUTPUT'
_CHILD_VALUE = re.compile(r'[\w .,:;/\\@+=~-]{0,512}')

# What the slot's manifest was at the start, which decides whether this build's may replace it:
#   missing      the server had none: a cold start
#   loaded       verified as main's, and loaded
#   unverified   not main's (no attestation, or none that holds up): not loaded
#   unchecked    gh attestation verify could not tell: not loaded
#   unloadable   verified, but the proxy would not load it
#   unreachable  the server could not be asked
#   corrupt      the server sent bytes that do not match their digest
BASES = ('missing', 'loaded', 'unverified', 'unchecked', 'unloadable', 'unreachable', 'corrupt')
# A slot whose manifest is one of these may get this build's: it is gone, or not main's.
PUBLISHABLE_BASES = frozenset({'missing', 'loaded', 'unverified'})
# The ThinLTO cache a build linked with: none at all (''), none in the slot (cold), or the
# verified archive it was handed (restored); and what a check of a restored one found.
THINLTO_BASES = ('', 'cold', 'restored')
THINLTO_CHECKS = ('none', 'match', 'differ', 'incomplete')

PULL_BACKOFF = Backoff(attempts=2, delay=15)
PUSH_BACKOFF = Backoff(attempts=3, delay=15)
OUTPUTS = ('cache-mode', 'base', 'warm-manifests', 'thinlto', 'thinlto-sha256', 'build-status',
           'build-ok', 'cas-mismatches', 'ac-writes', 'should-publish', 'publish-reason',
           'manifest', 'manifest-sha256', 'security', 'thinlto-base', 'thinlto-check',
           'thinlto-publish', 'thinlto-reset', 'thinlto-archive-sha256', 'thinlto-reason')
# Names no build reports (--forward-output): the cache's own, and what the link started from by
# any other name, which only this process knows.
RESERVED_OUTPUTS = frozenset(OUTPUTS) | {'thinlto-link-base', 'thinlto-base-out'}


class CacheError(Exception):
    """The cache cannot run as asked"""


class TamperedError(CacheError):
    """The cache server sent bytes that do not match their digest"""


# --- Settings. ---

def endpoint_masks(endpoint):
    """What of the endpoint a log could name: HOST:PORT and HOST (GitHub masks the secret's whole
    value only)"""
    hostport = re.sub(r'^[A-Za-z][A-Za-z0-9+.-]*://', '', (endpoint or '').strip())
    hostport = hostport.split('/', 1)[0].rsplit('@', 1)[-1]
    match = re.match(r'\[([^\]]*)\]', hostport)
    host = match[1] if match else re.sub(r':[^:]*$', '', hostport)
    return [value for value in dict.fromkeys((hostport, host)) if value]


def mask_endpoint(environ=None, out=None):
    environ = os.environ if environ is None else environ
    for value in endpoint_masks(environ.get('ZELIUM_CACHE_ENDPOINT', '')):
        gha.mask(value, out=out)


def check_settings(mode, slot, environ=None):
    """(the mode the cache can run in, why not the one asked); CacheError for an invalid slot"""
    environ = os.environ if environ is None else environ
    if mode not in ('read', 'write'):
        return 'off', ''
    missing = [name for name in SECRETS if not environ.get(name)]
    if missing:
        return 'off', f'{", ".join(missing)} not set'
    if not ENDPOINT.fullmatch(environ['ZELIUM_CACHE_ENDPOINT'].strip()):
        return 'off', 'ZELIUM_CACHE_ENDPOINT is not grpcs://HOST:PORT'
    if not slots.is_valid(slot):
        raise CacheError(f'invalid remote cache slot {slot!r}')
    return mode, ''


def write_allowed(environ=None):
    """Only main's own builds on GitHub-hosted runners write (anywhere outside GitHub Actions, the
    caller decides)"""
    environ = os.environ if environ is None else environ
    if not gha.in_actions(environ):
        return True
    return (environ.get('GITHUB_REF') == MAIN
            and environ.get('RUNNER_ENVIRONMENT') == 'github-hosted')


def write_pki(directory, environ=None):
    """Writes the mTLS files from the cache's secrets into directory (only this user can read
    them) and returns reapi-trust-proxy's -upstream flags"""
    environ = os.environ if environ is None else environ
    os.makedirs(directory, exist_ok=True)
    os.chmod(directory, 0o700)
    for name, variable in PKI_FILES:
        descriptor = os.open(os.path.join(directory, name), os.O_WRONLY | os.O_CREAT | os.O_TRUNC,
                             0o600)
        with os.fdopen(descriptor, 'w', encoding='utf-8', newline='\n') as file:
            file.write(environ[variable].strip() + '\n')
    return upstream_args(directory, environ)


def upstream_args(directory, environ=None):
    environ = os.environ if environ is None else environ
    return ['-upstream', environ['ZELIUM_CACHE_ENDPOINT'].strip(),
            '-upstream-ca', os.path.join(directory, 'ca.crt'),
            '-upstream-cert', os.path.join(directory, 'client.crt'),
            '-upstream-key', os.path.join(directory, 'client.key')]


def delete_pki(directory):
    shutil.rmtree(directory, ignore_errors=True)
    if os.path.exists(directory):
        raise CacheError('could not delete the client key')


def default_dir(name, environ=None):
    environ = os.environ if environ is None else environ
    return os.path.join(environ.get('RUNNER_TEMP') or tempfile.gettempdir(), name)


def fresh_dir(path):
    """An empty directory at path that only this user can read"""
    if os.path.lexists(path):
        if os.path.isdir(path) and not os.path.islink(path):
            proxy.remove_tree(path)
        else:
            os.remove(path)
    os.makedirs(path)
    os.chmod(path, 0o700)
    return path


# --- The decision. ---

@dataclasses.dataclass(frozen=True)
class CacheState:
    """What a build with the cache ended with: everything decide_publish looks at"""

    # The mode the proxy served in ('off': it did not run).
    mode: str = 'off'
    base: str = 'missing'
    # SECURITY: lines in the pulls' log and in the proxy's logs, of every attempt.
    pull_security: int = 0
    serve_security: int = 0
    # cas_mismatch_count as the proxy reported it: anything, checked here.
    cas_mismatch: object = None
    # The proxy's stop answered that it saved its manifest, and that manifest is there.
    stopped: bool = False
    manifest_saved: bool = False
    # ac_writes as the proxy reported it.
    ac_writes: object = None
    build_ok: bool = False
    # The ThinLTO cache the build linked with, what a check of it found, and whether the build
    # packed one to publish.
    thinlto_base: str = ''
    thinlto_check: str = 'none'
    thinlto_archive: bool = False


@dataclasses.dataclass(frozen=True)
class PublishDecision:
    manifest: bool
    reason: str
    thinlto: bool
    thinlto_reason: str
    thinlto_reset: bool
    security: bool
    # Why the cache fails the job, or None.
    failure: str | None

    @property
    def ok(self):
        return self.failure is None


SECURITY_FAILURE = ('SECURITY: CAS SHA-256 mismatch detected: the cache server sent blobs that '
                    'did not match their digests ({}). They were rejected and built locally, but '
                    'the cache server is corrupt or tampered with. Nothing is attested or '
                    'published; this job fails so that someone looks at the server.')


def _count(value):
    return proxy.counter({'value': value}, 'value')


def decide_publish(state):
    """Whether the manifest and the ThinLTO cache of a build may be published, and whether the
    cache fails the job. Every condition fails closed: a value that is not what it must be is a
    no."""
    mismatches = _count(state.cas_mismatch)
    pull_security, serve_security = _count(state.pull_security), _count(state.serve_security)
    failure, security = None, False
    if pull_security is None or serve_security is None:
        failure = 'the SECURITY: lines of the logs could not be counted'
        security = True
    elif pull_security or serve_security or mismatches:
        security = True
        failure = SECURITY_FAILURE.format(
            f'{mismatches if mismatches is not None else "no count"} counted, '
            f'{pull_security + serve_security} logged')
    elif state.mode not in MODES:
        failure = f'unknown cache mode {state.mode!r}'
    elif state.mode != 'off' and mismatches is None:
        failure = 'The cache proxy did not report a valid CAS mismatch count'

    writes = _count(state.ac_writes)
    if failure:
        manifest, reason = False, 'the cache failed the job'
    elif state.mode != 'write':
        manifest, reason = False, ('the build ran without the cache' if state.mode == 'off'
                                   else 'read-only build')
    elif state.base not in PUBLISHABLE_BASES:
        manifest, reason = False, (f"the slot's manifest ({state.base}) could not be fetched, "
                                   "checked or loaded at the start, so it isn't replaced")
    elif state.build_ok is not True:
        manifest, reason = False, 'the build failed'
    elif state.stopped is not True or state.manifest_saved is not True:
        manifest, reason = False, 'reapi-trust-proxy did not save its manifest'
    elif not writes:
        manifest, reason = False, 'this build added no action results'
    else:
        manifest, reason = True, f'{writes} new action result{"" if writes == 1 else "s"}'

    check = state.thinlto_check
    reset = (state.mode == 'write' and state.thinlto_base == 'restored' and check == 'differ'
             and not security)
    if failure:
        thinlto, thinlto_reason = False, 'the cache failed the job'
    elif state.thinlto_archive is not True:
        thinlto, thinlto_reason = False, 'no ThinLTO cache archive was packed'
    elif state.mode != 'write':
        thinlto, thinlto_reason = False, 'read-only build'
    elif state.build_ok is not True:
        thinlto, thinlto_reason = False, 'the build failed'
    elif state.thinlto_base == 'cold':
        thinlto, thinlto_reason = True, 'a cold link: no ThinLTO cache was restored'
    elif state.thinlto_base != 'restored':
        thinlto, thinlto_reason = False, 'what the link started from is not known'
    elif check == 'match':
        thinlto, thinlto_reason = True, ('the link with the restored cache gave the same bytes '
                                         'as one without it')
    elif check == 'differ':
        thinlto, thinlto_reason = False, ('the link with the restored cache gave other bytes '
                                          'than one without it: the slot is reset')
    elif check == 'incomplete':
        thinlto, thinlto_reason = False, 'the check of the restored cache did not finish'
    else:
        thinlto, thinlto_reason = False, 'the restored cache was not checked'
    return PublishDecision(manifest, reason, thinlto, thinlto_reason, reset, security, failure)


# --- Loading what the build starts from. ---

@dataclasses.dataclass
class Loads:
    """What the proxy starts with, and what the summary says of it"""

    mode: str
    base: str = 'missing'
    base_note: str = ''
    load_args: list = dataclasses.field(default_factory=list)
    warm_args: list = dataclasses.field(default_factory=list)
    warm_count: int = 0
    warm_note: str = ''
    thinlto: str = ''
    thinlto_note: str = ''
    thinlto_sha256: str = ''

    def files(self):
        """The verified files: the slot's manifest, the warm-up's, the ThinLTO cache"""
        result = {'base': self.load_args[1] if self.load_args else None,
                  'warm': {arg.split('=', 1)[0]: arg.split('=', 1)[1]
                           for arg in self.warm_args[1::2]}}
        return result


class CacheJob:
    """The pulls and checks of one slot, for one proxy binary (see the module's documentation)"""

    def __init__(self, platform, slot, proxy_command, state_dir, *, mode='read', signer=None,
                 repo=None, warm_key='', thinlto_out='', min_epoch=None, revoked=(), gh='gh',
                 environ=None, runner=subprocess.run, verifier=None, sleep=time.sleep,
                 echo=print, warn=None, pull_backoff=PULL_BACKOFF):
        self.platform = platforms.get(platform)
        try:
            self.slot = slots.validate(slot)
        except slots.SlotError as error:
            raise CacheError(str(error)) from error
        self.proxy = [os.fspath(part) for part in proxy_command]
        self.state_dir = os.path.abspath(state_dir)
        self.mode = mode
        self.signer = signer or self.platform.build_signer
        if self.signer not in (self.platform.build_signer, self.platform.warm_signer):
            raise CacheError(f'the signer workflow must be {self.platform.build_signer} or '
                             f'{self.platform.warm_signer}, not {self.signer!r}')
        self.repo = repo or self.platform.ci_repository
        self.warm_key, self.thinlto_out = warm_key or '', thinlto_out or ''
        self.min_epoch, self.revoked = min_epoch, frozenset(revoked or ())
        check_epoch(self.slot, min_epoch)
        try:
            self.policy(self.signer)
        except ValueError as error:
            raise CacheError(f'cannot verify manifests: {error}') from error
        self.gh = gh
        self.environ = os.environ if environ is None else environ
        self._runner, self._sleep, self._echo = runner, sleep, echo
        self._warn = warn or (lambda message: gha.warning(message, title='Remote cache'))
        self._verifier = verifier
        self.pull_backoff = pull_backoff
        self.pki = os.path.join(self.state_dir, 'pki')
        self.pull_log = os.path.join(self.state_dir, proxy.PULL_LOG)

    # The client's credentials.

    def write_pki(self):
        return write_pki(self.pki, self.environ)

    def upstream_args(self):
        return upstream_args(self.pki, self.environ)

    def delete_pki(self):
        delete_pki(self.pki)

    # The server's files.

    def _security_count(self):
        return len(proxy.security_lines(self.state_dir, serve=False))

    def pull(self, kind, slot, out, *, timeout='2m', max_size=None, backoff=None):
        """pull-manifest or pull-file of slot to out: 'pulled', 'missing' or 'failed'

        Every line goes to pull.log as well. TamperedError as soon as a SECURITY: line appears
        there: the server is corrupt or tampered with, and nothing is to be built.
        """
        backoff = backoff or self.pull_backoff
        before = self._security_count()
        command = [*self.proxy, f'pull-{kind}', '-slot', slot, '-out', out, '-allow-missing',
                   '-timeout', timeout]
        if max_size is not None:
            command += ['-max-size', str(max_size)]
        command += self.upstream_args()
        for attempt in range(1, backoff.attempts + 1):
            with contextlib.suppress(FileNotFoundError):
                os.remove(out)
            try:
                done = self._runner(command, stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                                    text=True, errors='replace', check=False,
                                    env=gha.untrusted_env(self.environ))
                code, text = done.returncode, done.stdout or ''
            except OSError as error:
                code, text = 127, f'{proxy.NAME} cannot run: {error}\n'
            with open(self.pull_log, 'a', encoding='utf-8', newline='\n') as log:
                log.write(text if text.endswith('\n') or not text else text + '\n')
            for line in text.splitlines():
                self._echo(line)
            if self._security_count() > before:
                with contextlib.suppress(FileNotFoundError):
                    os.remove(out)
                raise TamperedError(f'the cache server sent {slot} with bytes that do not match '
                                    'its digest')
            if code == 0:
                return 'pulled' if os.path.isfile(out) else 'missing'
            if attempt < backoff.attempts:
                wait = backoff.wait(attempt)
                self._warn(f'pull-{kind} of {slot} failed (attempt {attempt} of '
                           f'{backoff.attempts}, exit {code}). Trying again in {wait:g} s')
                self._sleep(wait)
        with contextlib.suppress(FileNotFoundError):
            os.remove(out)
        return 'failed'

    def policy(self, workflow):
        return attest.Policy(self.repo,
                             cert_identity=attest.workflow_identity(self.repo, workflow, MAIN),
                             source_ref=MAIN, min_epoch=self.min_epoch,
                             revoked_digests=self.revoked)

    def verify(self, path, workflow, slot):
        """gh attestation verify of path as signed by workflow on main: an attest.Verdict"""
        try:
            epoch = slots.parse(slot).epoch
        except slots.SlotError:
            epoch = None
        policy = self.policy(workflow)
        try:
            if self._verifier is not None:
                result = self._verifier(path, policy, epoch)
            else:
                result = attest.verify(path, policy, epoch=epoch, gh=(self.gh,),
                                       env=dict(self.environ), echo=self._echo)
        except FileNotFoundError:
            return attest.Verdict.REJECTED
        self._echo(f'{os.path.basename(path)}: {result.verdict} ({result.reason})')
        return result.verdict

    def inspect(self, path, slot):
        """Whether reapi-trust-proxy inspect accepts path as a manifest of slot"""
        try:
            done = self._runner([*self.proxy, 'inspect', '-in', path, '-expected-slot', slot],
                                stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True,
                                errors='replace', check=False, env=gha.untrusted_env(self.environ))
        except OSError as error:
            self._echo(f'{proxy.NAME} inspect cannot run: {error}')
            return False
        for line in (done.stdout or '').splitlines():
            self._echo(line)
        return done.returncode == 0

    def _file(self, name):
        return os.path.join(self.state_dir, name)

    def pull_base(self, loads):
        """The slot's own manifest: loads.base and loads.load_args"""
        path = self._file('ac.zst')
        result = self.pull('manifest', self.slot, path)
        if result == 'failed':
            # Unreachable, or refusing us: read-only, so that nothing waits on uploads, and the
            # slot's manifest, unseen, is not replaced.
            loads.base, loads.mode = 'unreachable', 'read'
            loads.base_note = ("not fetched: the cache server can't be reached (read-only from "
                               'here on)')
            self._warn("the cache server can't be reached; building without its cache")
            return
        if result == 'missing':
            loads.base, loads.base_note = 'missing', 'none in the slot yet: a cold start'
            return
        verdict = self.verify(path, self.signer, self.slot)
        if verdict is attest.Verdict.VERIFIED:
            if self.inspect(path, self.slot):
                loads.base, loads.load_args = 'loaded', ['-load-ac', path]
                loads.base_note = (f'verified: signed by `{self.signer}` on `{MAIN}`, '
                                   'GitHub-hosted')
                return
            loads.base = 'unloadable'
            loads.base_note = ("**not loaded**: verified, but reapi-trust-proxy inspect refused "
                               "it; not replaced")
            self._warn(f"the manifest of {self.slot} is main's, but reapi-trust-proxy cannot "
                       'load it; building without its results, and without replacing it')
        elif verdict is attest.Verdict.REJECTED:
            # Fail closed: build without it. A write build that stores results replaces it.
            loads.base = 'unverified'
            loads.base_note = (f'**unverified**: not signed by `{self.signer}` of `{self.repo}` '
                               f'on `{MAIN}`; not loaded')
            self._warn(f'the manifest of {self.slot} failed gh attestation verify; it is not '
                       'loaded, and the build runs without its cache hits')
        else:
            # GitHub's API or Sigstore could not be asked: main's manifest may be there.
            loads.base = 'unchecked'
            loads.base_note = ('**unchecked**: gh attestation verify could not reach GitHub or '
                               'Sigstore; not loaded, not replaced')
            self._warn(f'the manifest of {self.slot} could not be checked; it is not loaded, '
                       'and not replaced')
        with contextlib.suppress(FileNotFoundError):
            os.remove(path)

    def pull_warm(self, loads):
        """With a warm-up key, the manifests a warm-up of that Helium left in the slots under this
        one, each signed by the warm-up's workflow: -load-ac-slot arguments. A missing or
        unverified one means fewer hits. Give an isolated transfer failure another chance
        after checking the other shards, but stop on a sustained outage."""
        if not self.warm_key:
            return
        if not WARM_KEY.fullmatch(self.warm_key):
            self._warn(f'the warm-up key {self.warm_key!r} is not <Helium version>-<12 hex '
                       'digits>; no warm-up manifests')
            return
        workflow = self.platform.warm_signer
        pending = list(range(1, slots.MAX_SHARDS + 1))
        consecutive_failures = 0
        # A second pass only for transfers that exhausted their normal retries.
        for index, shard in enumerate(pending):
            try:
                slot = slots.warm_slot(self.slot, self.warm_key, shard)
            except slots.SlotError as error:
                self._warn(f'{error}; not looking for more warm-up manifests')
                break
            path = self._file(f'warm-{shard}.zst')
            result = self.pull('manifest', slot, path)
            if result == 'failed':
                consecutive_failures += 1
                if consecutive_failures >= 2:
                    self._warn('two consecutive warm-up transfers failed; stopping the scan')
                    break
                if index < slots.MAX_SHARDS:
                    self._warn(f'could not fetch {slot}; retrying after the other shards')
                    pending.append(shard)
                else:
                    self._warn(f'could not fetch {slot} on retry; skipping it')
                continue
            consecutive_failures = 0
            if result == 'missing':
                continue
            verdict = self.verify(path, workflow, slot)
            if verdict is attest.Verdict.VERIFIED and self.inspect(path, slot):
                loads.warm_args += ['-load-ac-slot', f'{slot}={path}']
                loads.warm_count += 1
                continue
            os.remove(path)
            if verdict is attest.Verdict.VERIFIED:
                self._warn(f"the warm-up manifest of {slot} is main's, but reapi-trust-proxy "
                           'cannot load it')
            elif verdict is attest.Verdict.REJECTED:
                self._warn(f'the warm-up manifest of {slot} is not signed by {workflow} on main; '
                           'not loaded')
            else:
                self._warn(f'the warm-up manifest of {slot} could not be checked; not loading '
                           'any more')
                break
        loads.warm_note = (f'{loads.warm_count} verified (`{workflow}` on `{MAIN}`) for Helium '
                           f'{self.warm_key}: `{self.slot}.helium-{self.warm_key}.shard-*`'
                           if loads.warm_count else f'none for Helium {self.warm_key}')
        # In the log too, where the Helium update's playbook looks for it.
        self._echo(f'Warm-up manifests: {loads.warm_note}')

    def pull_thinlto(self, loads):
        """With thinlto_out, the slot's ThinLTO cache archive, signed by the build's workflow on
        main, moved to thinlto_out. Whatever goes wrong, the build links without it.

        A reset marker counts only signed like an archive and bound to this slot (reset); the
        unsigned one of old, or another slot's, is unverified. Either way the build links cold.
        """
        if not self.thinlto_out:
            return
        with contextlib.suppress(FileNotFoundError):
            os.remove(self.thinlto_out)
        try:
            slot = slots.thinlto_slot(self.slot)
        except slots.SlotError as error:
            self._warn(f'{error}; linking without a ThinLTO cache')
            return

        path = self._file('thinlto.tar.zst')
        result = self.pull('file', slot, path, timeout='20m', max_size=THINLTO_MAX_SIZE)
        if result == 'failed':
            loads.thinlto = 'unreachable'
            loads.thinlto_note = 'not fetched: the server did not send it'
            self._warn(f'the ThinLTO cache of {slot} could not be fetched; linking without it')
            return
        if result == 'missing':
            loads.thinlto, loads.thinlto_note = 'missing', f'none in `{slot}` yet: a cold link'
            return
        workflow = self.platform.build_signer
        marker = thinlto_reset_marker_slot(path)
        if marker is not None:
            self.pull_reset_marker(loads, path, slot, marker, workflow)
            return
        verdict = self.verify(path, workflow, slot)
        if verdict is attest.Verdict.VERIFIED:
            size = os.path.getsize(path)
            loads.thinlto_sha256 = artifact.file_sha256(path)
            os.makedirs(os.path.dirname(os.path.abspath(self.thinlto_out)), exist_ok=True)
            shutil.move(path, self.thinlto_out)
            loads.thinlto = 'verified'
            loads.thinlto_note = (f'verified (`{workflow}` on `{MAIN}`): {size >> 20} MiB from '
                                  f'`{slot}`')
            return
        os.remove(path)
        if verdict is attest.Verdict.REJECTED:
            loads.thinlto = 'unverified'
            loads.thinlto_note = (f'**unverified**: not signed by `{workflow}` on `{MAIN}`; '
                                  'not loaded')
            self._warn(f'the ThinLTO cache of {slot} failed gh attestation verify; '
                       'linking without it')
        else:
            loads.thinlto = 'unchecked'
            loads.thinlto_note = ('**unchecked**: gh attestation verify could not reach GitHub or '
                                  'Sigstore; not loaded')
            self._warn(f'the ThinLTO cache of {slot} could not be checked; linking without it')

    def pull_reset_marker(self, loads, path, slot, marker, workflow):
        try:
            if marker != slot:
                loads.thinlto = 'unverified'
                what = (f"a reset marker of another slot (`{marker}`)" if marker
                        else 'an unsigned reset marker')
                loads.thinlto_note = f'**unverified**: {what}; a cold link'
                self._warn(f'{slot} holds {what.replace("`", "")}, which no check of this slot '
                           'signed; linking without a ThinLTO cache')
                return
            verdict = self.verify(path, workflow, slot)
        finally:
            with contextlib.suppress(FileNotFoundError):
                os.remove(path)
        if verdict is attest.Verdict.VERIFIED:
            loads.thinlto = 'reset'
            loads.thinlto_note = (f'reset by a ThinLTO cache check that found differences '
                                  f'(verified: `{workflow}` on `{MAIN}`): a cold link')
        elif verdict is attest.Verdict.REJECTED:
            loads.thinlto = 'unverified'
            loads.thinlto_note = (f'**unverified**: a reset marker not signed by `{workflow}` on '
                                  f'`{MAIN}`; a cold link')
            self._warn(f'the reset marker of {slot} failed gh attestation verify; linking '
                       'without a ThinLTO cache')
        else:
            loads.thinlto = 'unchecked'
            loads.thinlto_note = ('**unchecked**: a reset marker gh attestation verify could not '
                                  'check; a cold link')
            self._warn(f'the reset marker of {slot} could not be checked; linking without a '
                       'ThinLTO cache')

    def prepare(self):
        """Pulls and checks everything the build starts from: a Loads. Writes the client key
        first; the caller deletes it. TamperedError for a SECURITY: line in any pull."""
        loads = Loads(self.mode)
        self.write_pki()
        self.pull_base(loads)
        if loads.base != 'unreachable':
            self.pull_warm(loads)
            self.pull_thinlto(loads)
        return loads

    def attempts(self, loads, mem_budget_mib=None):
        """The proxy's starts to try in turn, as (kind, serve args): with every manifest, with the
        slot's own alone, with none"""
        common = ['-expected-slot', self.slot, *self.upstream_args()]
        if mem_budget_mib:
            common += ['-mem-budget-mib', str(int(mem_budget_mib))]
        if loads.mode == 'write':
            common.append('-allow-write')
        attempts = []
        if loads.warm_args:
            attempts.append(('warm', common + loads.load_args + loads.warm_args))
        if loads.load_args:
            attempts.append(('base', common + loads.load_args))
        attempts.append(('bare', common))
        return attempts


def bridge_gateway(runner=subprocess.run):
    """The private IPv4 gateway of Docker's default bridge (the first address of 172.17/16 as a
    rule), or None"""
    def output(command):
        try:
            done = runner(command, capture_output=True, text=True, timeout=60, check=False)
        except (OSError, subprocess.SubprocessError):
            return ''
        return done.stdout if done.returncode == 0 else ''

    candidates = output(['docker', 'network', 'inspect', 'bridge', '--format',
                         '{{range .IPAM.Config}}{{.Gateway}} {{end}}']).split()
    if not candidates:
        device = output(['docker', 'network', 'inspect', 'bridge', '--format',
                         '{{index .Options "com.docker.network.bridge.name"}}']).strip()
        text = output(['ip', '-4', '-o', 'addr', 'show', 'dev', device or 'docker0'])
        candidates = re.findall(r'\binet ([0-9.]+)/', text)
    for candidate in candidates:
        with contextlib.suppress(siso.SisoError):
            siso.check_address(f'{candidate}:1', 'private')
            return candidate
    return None


def obtain_proxy(state_dir, *, proxy_path=None, proxy_sha256=None, zelium_root=proxy.ROOT,
                 go='go', go_cache=None, environ=None, runner=subprocess.run, echo=print):
    """(the proxy's command, its commit): --proxy copied into state_dir and checked against its
    digest, or the proxy built from zelium_root. ProxyError when neither works."""
    environ = os.environ if environ is None else environ
    target = os.path.join(state_dir, 'bin', proxy.binary_path(proxy.NAME))
    if proxy_path:
        if not proxy_sha256 and gha.in_actions(environ):
            raise proxy.ProxyError('SECURITY: a given reapi-trust-proxy needs its SHA-256 in '
                                   'GitHub Actions')
        os.makedirs(os.path.dirname(target), exist_ok=True)
        # Checked as copied: the file that runs is the file that was checked.
        shutil.copyfile(proxy_path, target)
        os.chmod(target, 0o755)
        if proxy_sha256:
            try:
                artifact.verify_file(target, proxy_sha256)
            except artifact.ArtifactError as error:
                os.remove(target)
                raise proxy.ProxyError(f'SECURITY: reapi-trust-proxy binary mismatch: {error}; '
                                       'it is not run') from error
        return [target], 'unknown'
    built = proxy.build_proxy(target, zelium_root, go=go, cache_dir=go_cache, environ=environ,
                              runner=runner, echo=echo)
    return [built.path], built.commit


# --- The build's own outputs. ---

def read_child_output(path, allowed):
    """{name: value} of the outputs the build reported in its output file, in GITHUB_OUTPUT's
    format: only the allowed names, and only single-line values of plain characters"""
    try:
        with open(path, encoding='utf-8', errors='replace') as file:
            lines = file.read().splitlines()
    except OSError:
        return {}
    values = {}
    for line in lines:
        name, sep, value = line.partition('=')
        if not sep or '<<' in name:
            continue
        name = name.strip()
        if name in allowed and _CHILD_VALUE.fullmatch(value):
            values[name] = value
    return values


def thinlto_base_value(text):
    """--thinlto-base-in: '', 'cold' or a SHA-256 in hex (lower-cased); ValueError otherwise"""
    value = (text or '').strip().lower()
    if value and value != 'cold' and not artifact.DIGEST.fullmatch(value):
        raise ValueError(f"a ThinLTO base is 'cold' or a SHA-256, not {text!r}")
    return value


def trusted_thinlto_base(base_in='', *, pulled=False, loads=None):
    """What the link starts from as this process knows it: the SHA-256 of a verified archive a
    job of this build handed it, 'cold' when none did, '' when nothing is known

    base_in: the thinlto-base an earlier job of the build found ('', cold or a SHA-256). pulled:
    this job fetched the slot's archive for the build (--thinlto-out), and loads says what came
    of it. Whatever the build reports plays no part: a build given an archive may have used it,
    so a restored base from either job wins over a cold one.
    """
    base_in = thinlto_base_value(base_in)
    if artifact.DIGEST.fullmatch(base_in):
        return base_in
    if pulled:
        restored = loads.thinlto_sha256 if loads is not None and loads.thinlto == 'verified' \
            else ''
        return restored if artifact.DIGEST.fullmatch(restored or '') else 'cold'
    return base_in


def thinlto_check_from_child(reported):
    """What the build's own comparison found (thinlto-check): none, match, differ or incomplete"""
    check = reported.get('thinlto-check', 'none').strip().lower() or 'none'
    check = {'identical': 'match'}.get(check, check)
    return check if check in THINLTO_CHECKS else 'none'


def check_epoch(slot, min_epoch):
    """CacheError when slot's epoch is below min_epoch: everything in it would be turned down"""
    if not min_epoch:
        return
    try:
        epoch = slots.parse(slot).epoch
    except slots.SlotError as error:
        raise CacheError(str(error)) from error
    if (epoch or 0) < min_epoch:
        raise CacheError(f'the slot {slot} is of epoch {epoch or 0}, below the oldest accepted, '
                         f'{min_epoch}: give the slot _e{min_epoch} (ZELIUM_CACHE_MIN_EPOCH)')


# --- cache run. ---

@dataclasses.dataclass
class RunOptions:
    platform: str
    mode: str
    slot: str = ''
    signer: str | None = None
    repo: str | None = None
    warm_key: str = ''
    thinlto_out: str = ''
    thinlto_archive: str = ''
    thinlto_base_in: str = ''
    min_epoch: int | None = None
    revoked: tuple = ()
    proxy_path: str | None = None
    proxy_sha256: str | None = None
    zelium_root: str = str(proxy.ROOT)
    go: str = 'go'
    go_cache: str | None = None
    gh: str = 'gh'
    listen_host: str | None = None
    mem_budget_mib: int | None = None
    state_dir: str | None = None
    manifest_out: str | None = None
    stats_out: str | None = None
    ok_status: frozenset = frozenset({0})
    address_env: tuple = ()
    mode_env: tuple = ()
    forward_outputs: tuple = ()
    stop_commands: bool = True
    cwd: str | None = None
    keep_state: bool = False
    ready_timeout: float = proxy.READY_TIMEOUT


class _Run:
    """One `cache run`: see run_cache()"""

    def __init__(self, options, command, *, environ, proxy_command, runner, verifier, sleep,
                 run, echo, out):
        self.o, self.command = options, list(command)
        self.environ = os.environ if environ is None else environ
        self.adapter = platforms.get(options.platform)
        self.proxy_command, self.runner, self.verifier = proxy_command, runner, verifier
        self.sleep, self.run_child, self.echo, self.out = sleep, run, echo, out
        self.state_dir = options.state_dir or default_dir('zelium-reapi', self.environ)
        self.outputs = {}
        self.summary = []
        self.commit = 'unknown'
        self.job = None
        self.session = None
        self.served_kind = None
        self.prepared = False

    def warn(self, message):
        gha.warning(message, title='Remote cache', environ=self.environ, out=self.out)

    def error(self, message, title=None):
        gha.error(message, title=title, environ=self.environ, out=self.out)

    def note(self, text=''):
        self.summary.append(text)

    def flush_summary(self):
        if self.summary:
            gha.summary('\n'.join(self.summary) + '\n', self.environ)
            self.summary = []

    def write_outputs(self):
        for name, value in self.outputs.items():
            gha.set_output(name, value, self.environ)

    # Phases.

    def settle_mode(self):
        o = self.o
        if o.mode not in MODES:
            raise CacheError(f'unknown cache mode {o.mode!r}')
        mask_endpoint(self.environ, self.out)
        mode, reason = check_settings(o.mode, o.slot, self.environ)
        if reason:
            self.warn(f'building without the remote cache: {reason}')
        if mode == 'write' and not write_allowed(self.environ):
            self.warn(f'the cache is read-only here ({self.environ.get("GITHUB_REF")}, '
                      f'{self.environ.get("RUNNER_ENVIRONMENT")} runner): only main writes, on '
                      'GitHub-hosted runners')
            mode = 'read'
        return mode

    def listen_host(self):
        kind = self.adapter.proxy_address
        host = self.o.listen_host or ('127.0.0.1' if kind == 'loopback'
                                      else bridge_gateway(self.runner))
        if not host:
            raise CacheError("no private IPv4 gateway on Docker's bridge network for the build "
                             'container to reach reapi-trust-proxy on')
        try:
            siso.check_address(proxy.join_host_port(host, 1), kind)
        except siso.SisoError as error:
            raise CacheError(f'reapi-trust-proxy cannot listen on {host}: {error}') from error
        return host

    def start_summary(self, loads, address):
        o = self.o
        self.note(f'### Remote compile cache · slot `{o.slot}`')
        self.note()
        self.note('| | |')
        self.note('|---|---|')
        if loads.mode == 'write':
            self.note("| Mode | write: verified hits; stores this build's results for a publish "
                      'job to attest and publish |')
        elif loads.mode == 'read':
            self.note('| Mode | read: verified hits only |')
        else:
            self.note('| Mode | off: reapi-trust-proxy did not start; building without the '
                      'cache |')
        where = f' on `{address}`' if address else ''
        self.note(f'| reapi-trust-proxy | `{self.commit[:12]}`{where} |')
        self.note(f'| Action-cache manifest | {loads.base_note} |')
        if loads.warm_note:
            self.note(f'| Warm-up manifests | {loads.warm_note} |')
        if loads.thinlto_note:
            self.note(f'| ThinLTO cache | {loads.thinlto_note} |')
        self.note()

    def before_run(self, loads, attempts):
        def hook(served):
            kinds = [kind for kind, _ in attempts]
            kind = kinds[served] if served is not None else None
            self.served_kind = kind
            if loads.warm_args and kind != 'warm':
                self.warn("reapi-trust-proxy did not start with the warm-up's manifests; "
                          'starting it without them')
                loads.warm_note = (f'**not loaded**: {loads.warm_count} verified, but '
                                   'reapi-trust-proxy refused them (see its log)')
                loads.warm_count = 0
            if loads.load_args and kind not in ('warm', 'base'):
                loads.base = 'unloadable'
                loads.base_note = ('**not loaded**: verified, but reapi-trust-proxy refused it '
                                   '(see its log); not replaced')
                self.warn("reapi-trust-proxy did not load the slot's verified manifest; "
                          'building without it, and without replacing it')
            if kind is None:
                self.warn('reapi-trust-proxy could not be started; building without the '
                          'remote cache')
                loads.mode = 'off'
            # The proxy holds the key in memory now: nothing of it stays on the disk for the
            # build, nor the manifests it loaded.
            self.job.delete_pki()
            for name in os.listdir(self.state_dir):
                if name == 'ac.zst' or re.fullmatch(r'warm-[0-9]+\.zst', name):
                    os.remove(os.path.join(self.state_dir, name))
            self.start_summary(loads, self.session.address if kind else '')
            self.flush_summary()
            self.echo(f'reapi-trust-proxy serves {loads.mode} on {self.session.address}; '
                      f'manifest: {loads.base}; warm-up manifests: {loads.warm_count}; client key '
                      'deleted' if kind else 'building without the remote cache')
        return hook

    def child_output_env(self):
        names = set(self.o.forward_outputs)
        if self.o.thinlto_archive:
            names.add('thinlto-check')
        if not names:
            return None, {}, names
        directory = tempfile.mkdtemp(prefix='zelium-child-output-',
                                     dir=self.environ.get('RUNNER_TEMP') or None)
        path = os.path.join(directory, 'output')
        open(path, 'w', encoding='utf-8').close()
        return directory, {CHILD_OUTPUT_ENV: path}, names

    def execute(self):
        o = self.o
        try:
            thinlto_base_value(o.thinlto_base_in)
        except ValueError as error:
            raise CacheError(str(error)) from error
        if o.thinlto_out:
            # Only an archive this run verified is ever there for the build.
            with contextlib.suppress(FileNotFoundError):
                os.remove(o.thinlto_out)
        mode = self.settle_mode()
        loads = Loads(mode)
        if mode != 'off':
            # Settings that cannot work (a signer or repository) fail the job here.
            self.job = CacheJob(self.adapter, o.slot, self.proxy_command or [], self.state_dir,
                                mode=mode, signer=o.signer, repo=o.repo, warm_key=o.warm_key,
                                thinlto_out=o.thinlto_out, min_epoch=o.min_epoch,
                                revoked=o.revoked, gh=o.gh, environ=self.environ,
                                runner=self.runner, verifier=self.verifier, sleep=self.sleep,
                                echo=self.echo, warn=self.warn)
            try:
                fresh_dir(self.state_dir)
                if self.proxy_command is None:
                    self.proxy_command, self.commit = obtain_proxy(
                        self.state_dir, proxy_path=o.proxy_path, proxy_sha256=o.proxy_sha256,
                        zelium_root=o.zelium_root, go=o.go, go_cache=o.go_cache,
                        environ=self.environ, runner=self.runner, echo=self.echo)
                    self.job.proxy = list(self.proxy_command)
                host = self.listen_host()
            except (proxy.ProxyError, CacheError, OSError) as error:
                self.warn(f'building without the remote cache: {error}')
                mode = loads.mode = 'off'
        if mode != 'off':
            self.prepared = True
            try:
                loads = self.job.prepare()
            except TamperedError as error:
                return self.tampered(error)
            except (OSError, CacheError) as error:
                self.warn(f'building without the remote cache: {error}')
                with contextlib.suppress(CacheError):
                    self.job.delete_pki()
                mode = loads.mode = 'off'
        child_dir, child_env, forwarded = self.child_output_env()
        try:
            if mode == 'off':
                env = dict(child_env)
                env.update(proxy.child_environment('', 'off', address_env=o.address_env,
                                                   mode_env=o.mode_env))
                status = self.run_child(self.command, env=env, cwd=o.cwd,
                                        stop_commands=o.stop_commands)
                served = None
            else:
                self.session = proxy.ProxySession(
                    self.proxy_command, self.state_dir, listen_host=host,
                    address_kind=self.adapter.proxy_address, environ=self.environ,
                    ready_timeout=o.ready_timeout, echo=self.echo,
                    warn=self.warn)
                attempts = self.job.attempts(
                    loads, o.mem_budget_mib or MEM_BUDGET_MIB.get(self.adapter.name))
                served = proxy.serve_and_run(
                    self.session, [args for _, args in attempts], self.command, mode=loads.mode,
                    save_ac=loads.mode == 'write', address_env=o.address_env,
                    mode_env=o.mode_env, env=child_env, cwd=o.cwd,
                    before_run=self.before_run(loads, attempts),
                    run=lambda command, env, cwd: self.run_child(
                        command, env=env, cwd=cwd, stop_commands=o.stop_commands))
                status = served.status
            reported = read_child_output(child_env[CHILD_OUTPUT_ENV], forwarded) \
                if child_env else {}
        finally:
            if child_dir:
                shutil.rmtree(child_dir, ignore_errors=True)
            if self.job is not None:
                with contextlib.suppress(CacheError):
                    self.job.delete_pki()
        return self.finish(loads, served, status, reported)

    def tampered(self, error):
        self.error(f'SECURITY: CAS SHA-256 mismatch detected: {error}. Nothing of this job is '
                   'built, signed or published. Check the cache server.',
                   title='SECURITY: CAS SHA-256 mismatch detected')
        for line in proxy.security_lines(self.state_dir):
            self.error(line)
        with contextlib.suppress(CacheError):
            self.job.delete_pki()
        if self.o.thinlto_out:
            with contextlib.suppress(FileNotFoundError):
                os.remove(self.o.thinlto_out)
        self.note('> [!CAUTION]')
        self.note('> **SECURITY: CAS SHA-256 mismatch detected.** The cache server sent bytes '
                  'that do not match their digests. The job stopped before it built anything; '
                  'nothing was attested or published.')
        self.note()
        self.flush_summary()
        self.outputs.update({'cache-mode': 'off', 'base': 'corrupt', 'should-publish': 'false',
                             'security': 'true', 'manifest': '', 'manifest-sha256': '',
                             'publish-reason': 'the cache failed the job'})
        self.write_outputs()
        self.cleanup()
        return 1

    def finish(self, loads, served, status, reported):
        o = self.o
        stop = served.stop if served is not None else None
        mode = loads.mode if stop is not None else 'off'
        build_ok = status in o.ok_status
        if stop is not None:
            proxy.show_log(stop.log, 300, echo=self.echo)
            with contextlib.suppress(OSError):
                with open(stop.summary, encoding='utf-8', errors='replace') as file:
                    self.note(file.read().rstrip('\n'))
                    self.note()
        if o.stats_out:
            stats = stop.stats if stop is not None and stop.stats else {}
            with open(o.stats_out, 'w', encoding='utf-8', newline='\n') as file:
                json.dump({key: value for key, value in stats.items()
                           if isinstance(value, int) and not isinstance(value, bool)}, file)
                file.write('\n')
        pull_lines = proxy.security_lines(self.state_dir, serve=False) if self.job else []
        serve_lines = proxy.security_lines(self.state_dir, pull=False) if self.job else []
        manifest_path = stop.manifest if stop is not None else ''
        manifest_saved = bool(manifest_path) and os.path.isfile(manifest_path) \
            and os.path.getsize(manifest_path) > 0
        base_known = bool(o.thinlto_out or o.thinlto_base_in or o.thinlto_archive)
        base_digest = trusted_thinlto_base(o.thinlto_base_in, pulled=bool(o.thinlto_out),
                                           loads=loads)
        thinlto_base = ('cold' if base_digest == 'cold' else
                        'restored' if base_digest else '')
        thinlto_check = 'none'
        archive = o.thinlto_archive
        archive_ok = False
        if archive:
            thinlto_check = thinlto_check_from_child(reported)
            with contextlib.suppress(artifact.ArtifactError):
                archive_ok = artifact.regular_file(archive) and os.path.getsize(archive) > 0
        state = CacheState(
            mode=mode, base=loads.base, pull_security=len(pull_lines),
            serve_security=len(serve_lines),
            cas_mismatch=stop.stats.get('cas_mismatch_count') if stop and stop.stats else None,
            stopped=bool(stop and stop.saved), manifest_saved=manifest_saved,
            ac_writes=stop.stats.get('ac_writes') if stop and stop.stats else None,
            build_ok=build_ok, thinlto_base=thinlto_base, thinlto_check=thinlto_check,
            thinlto_archive=archive_ok)
        decision = decide_publish(state)
        for line in pull_lines + serve_lines:
            self.error(line)
        if decision.failure:
            self.error(decision.failure, title='SECURITY: CAS SHA-256 mismatch detected'
                       if decision.security else 'Remote cache')
            if decision.security:
                self.note('> [!CAUTION]')
                self.note('> **SECURITY: CAS SHA-256 mismatch detected.** The job failed on '
                          'purpose; nothing was attested or published.')
                self.note()
        manifest_sha256 = ''
        manifest_out = ''
        if decision.manifest:
            manifest_out = o.manifest_out or default_dir(
                os.path.join('zelium-cache-manifest', 'ac.new.zst'), self.environ)
            os.makedirs(os.path.dirname(os.path.abspath(manifest_out)), exist_ok=True)
            shutil.move(manifest_path, manifest_out)
            manifest_sha256 = artifact.file_sha256(manifest_out)
            self.note(f'Manifest with {decision.reason} handed to a publish job, which checks, '
                      'attests and publishes it.')
        elif mode != 'off' or o.mode != 'off':
            self.note(f'Manifest not published: {decision.reason}.')
        self.note()
        mismatches = _count(state.cas_mismatch)
        self.outputs.update({
            'cache-mode': mode,
            'base': loads.base if self.prepared else '',
            'warm-manifests': str(loads.warm_count),
            'thinlto': loads.thinlto,
            'thinlto-sha256': loads.thinlto_sha256,
            'build-status': str(status),
            'build-ok': str(build_ok).lower(),
            'cas-mismatches': ('' if mode == 'off'
                               else str(-1 if mismatches is None else mismatches)),
            'ac-writes': str(_count(state.ac_writes) or 0),
            'should-publish': str(decision.manifest).lower(),
            'publish-reason': decision.reason,
            'manifest': manifest_out,
            'manifest-sha256': manifest_sha256,
            'security': str(decision.security).lower(),
        })
        if base_known:
            self.outputs['thinlto-base'] = base_digest
            self.echo(f'The link started from: {base_digest or "nothing known"} (what this job '
                      'and the jobs before it handed the build, not what the build reports)')
        if archive:
            archive_sha256 = artifact.file_sha256(archive) if decision.thinlto else ''
            self.outputs.update({
                'thinlto-check': thinlto_check,
                'thinlto-publish': str(decision.thinlto).lower(),
                'thinlto-reset': str(decision.thinlto_reset).lower(),
                'thinlto-reason': decision.thinlto_reason,
                'thinlto-archive-sha256': archive_sha256,
            })
            published = 'published by a publish job' if decision.thinlto else 'not published'
            self.note(f'ThinLTO cache: {published} ({decision.thinlto_reason}).')
            self.note()
        for name, value in reported.items():
            if name in o.forward_outputs:
                self.outputs[name] = value
        self.flush_summary()
        self.write_outputs()
        self.echo(f'Remote cache: {mode}; {self.outputs["ac-writes"]} results stored, '
                  f'{self.outputs["cas-mismatches"] or "no"} digest mismatches, manifest to '
                  f'publish: {decision.manifest} ({decision.reason})')
        self.cleanup()
        if build_ok:
            return 1 if decision.failure else 0
        return status if isinstance(status, int) and 0 < status < (1 << 31) else 1

    def cleanup(self):
        if self.session is not None:
            self.session.abandon()
        if self.job is not None and not self.o.keep_state:
            proxy.remove_tree(self.state_dir)


def run_cache(options, command, *, environ=None, proxy_command=None, runner=subprocess.run,
              verifier=None, sleep=time.sleep, run=None, echo=print, out=None):
    """cache run: see the module's documentation. Returns the exit status.

    proxy_command: how to run the proxy, instead of obtaining it (see obtain_proxy); verifier:
    instead of gh attestation verify, verifier(path, policy, epoch) -> attest.Result; run: how to
    run the build (proxy.run_untrusted's arguments).
    """
    if not command:
        raise CacheError('no build command')
    reserved = RESERVED_OUTPUTS & set(options.forward_outputs)
    if reserved:
        raise CacheError(f'the build cannot report the outputs of the cache: '
                         f'{", ".join(sorted(reserved))}')
    environ = os.environ if environ is None else environ

    def default_run(command, env, cwd, stop_commands):
        return proxy.run_untrusted(command, env=env, environ=environ, cwd=cwd,
                                   stop_commands=stop_commands)

    job = _Run(options, command, environ=environ, proxy_command=proxy_command, runner=runner,
               verifier=verifier, sleep=sleep, run=run or default_run, echo=echo, out=out)
    with proxy.handle_termination():
        try:
            return job.execute()
        finally:
            job.cleanup()


# --- The publish jobs. ---

def _proxy_for(args, state_dir, environ, runner):
    command, _ = obtain_proxy(state_dir, proxy_path=args.proxy, proxy_sha256=args.proxy_sha256,
                              zelium_root=args.zelium_root, go=args.go, go_cache=args.go_cache,
                              environ=environ, runner=runner,
                              echo=lambda text: print(text, file=sys.stderr))
    return command


def _check_write(mode):
    if mode != 'write':
        raise CacheError(f"the cache's mode is {mode!r}, not write: nothing is attested")


def inspect_manifest(manifest, expected_sha256, slot, proxy_command, state_dir, *,
                     runner=subprocess.run, environ=None):
    """The manifest a build job saved, copied into state_dir and checked against the digest it
    reported and with reapi-trust-proxy inspect: the copy's path. CacheError otherwise."""
    slots.validate(slot)
    copy = os.path.join(state_dir, 'ac.new.zst')
    shutil.copyfile(manifest, copy)
    os.chmod(copy, 0o600)
    try:
        artifact.verify_file(copy, expected_sha256)
    except artifact.ArtifactError as error:
        raise CacheError(f'SECURITY: manifest mismatch: {error}; it is not attested') from error
    done = runner([*proxy_command, 'inspect', '-in', copy, '-expected-slot', slot],
                  capture_output=True, text=True, check=False,
                  env=gha.untrusted_env(environ))
    sys.stderr.write((done.stdout or '') + (done.stderr or ''))
    if done.returncode != 0:
        raise CacheError('reapi-trust-proxy inspect rejected the manifest; it is not attested')
    return copy


def _push(proxy_command, kind, slot, path, timeout, upstream, environ, *, backoff=PUSH_BACKOFF,
          sleep=time.sleep, runner=subprocess.run):
    command = [*proxy_command, f'push-{kind}', '-slot', slot, '-in', path, '-timeout', timeout,
               *upstream]
    for attempt in range(1, backoff.attempts + 1):
        done = runner(command, capture_output=True, text=True, check=False,
                      env=gha.untrusted_env(environ))
        sys.stderr.write(done.stderr or '')
        if done.returncode == 0:
            pushed = [line for line in (done.stdout or '').splitlines()
                      if line.startswith('pushed ')]
            return pushed[-1] if pushed else 'pushed'
        if attempt < backoff.attempts:
            gha.warning(f'push-{kind} of {slot} failed (attempt {attempt} of {backoff.attempts}, '
                        f'exit {done.returncode}). Trying again in {backoff.wait(attempt):g} s')
            sleep(backoff.wait(attempt))
    return None


def cold_slot_digests(slot, revoked=()):
    """What a slot may hold for a build that linked cold to replace it: no file (''), a reset
    marker (the unsigned one of old, or this slot's own), or a revoked file. Anything else came
    after the build looked, or is a file nobody may overwrite unseen."""
    accepted = {'', hashlib.sha256(THINLTO_RESET_MARKER).hexdigest()}
    with contextlib.suppress(ThinltoRefused):
        accepted.add(hashlib.sha256(thinlto_reset_marker(slot)).hexdigest())
    return accepted | set(revoked)


def stat_file(proxy_command, slot, upstream, environ, *, runner=subprocess.run,
              backoff=PULL_BACKOFF, sleep=time.sleep):
    """The digest a slot's file pointer names ('' when there is none), or None when it cannot be
    read. Only as good as the untrusted server's word: it keeps honest builds apart."""
    command = [*proxy_command, 'stat-file', '-slot', slot, '-allow-missing', '-timeout', '2m',
               *upstream]
    for attempt in range(1, backoff.attempts + 1):
        done = runner(command, capture_output=True, text=True, check=False,
                      env=gha.untrusted_env(environ))
        if done.returncode == 0:
            for line in reversed((done.stdout or '').splitlines()):
                match = re.fullmatch(r'present .* sha256=([0-9a-f]{64})', line.strip())
                if match:
                    return match[1]
                if line.startswith('missing '):
                    return ''
            return None
        if attempt < backoff.attempts:
            sleep(backoff.wait(attempt))
    return None


# --- The command. ---

def _codes(text):
    try:
        return frozenset(int(code) for code in text.split(',') if code.strip())
    except ValueError as error:
        raise argparse.ArgumentTypeError(f'expected exit codes like 0,42: {text!r}') from error


def _bool(text):
    value = str(text).strip().lower()
    if value in ('true', '1', 'yes'):
        return True
    if value in ('false', '0', 'no', ''):
        return False
    raise argparse.ArgumentTypeError(f'expected true or false, not {text!r}')


def _epoch(text):
    """--min-epoch: a number from 0, or empty for none (an unset repository variable)"""
    value = str(text).strip()
    if not value:
        return None
    if not re.fullmatch(r'[0-9]{1,6}', value):
        raise argparse.ArgumentTypeError(f'an epoch is a number from 0, not {text!r}')
    return int(value)


def _thinlto_base(text):
    try:
        return thinlto_base_value(text)
    except ValueError as error:
        raise argparse.ArgumentTypeError(str(error)) from error


def _revoked_args(p):
    p.add_argument('--revoked-digest', action='append', default=[],
                   help='turn down a file of this SHA-256 (repeatable)')
    p.add_argument('--revoked-file', action='append', default=[],
                   help='turn down every file this list names (attest.read_revoked; repeatable)')
    p.add_argument('--revoked-file-optional', action='store_true',
                   help='a --revoked-file that is not there lists nothing')


def _revoked(args):
    """The revoked digests of --revoked-digest and --revoked-file; CacheError for a bad list"""
    try:
        digests = attest.revoked(args.revoked_digest, args.revoked_file,
                                 optional=args.revoked_file_optional)
    except ValueError as error:
        raise CacheError(f'the revoked digests cannot be read: {error}') from error
    bad = [digest for digest in digests if not artifact.DIGEST.fullmatch(digest)]
    if bad:
        raise CacheError(f'not SHA-256 digests in hex: {", ".join(sorted(bad))}')
    return digests


def _proxy_args(p):
    p.add_argument('--proxy', help='a reapi-trust-proxy binary (default: build it from '
                   '--zelium-root)')
    p.add_argument('--proxy-sha256', help="the binary's SHA-256 (required with --proxy in "
                   'GitHub Actions)')
    p.add_argument('--zelium-root', default=str(proxy.ROOT))
    p.add_argument('--go', default='go')
    p.add_argument('--go-cache', help='a Go cache to use and keep (default: a fresh one)')
    p.add_argument('--state-dir', help='where the cache keeps its files (default: '
                   '$RUNNER_TEMP/zelium-reapi)')


def _loads_args(p):
    p.add_argument('--platform', required=True, choices=platforms.names())
    p.add_argument('--mode', required=True, choices=MODES)
    p.add_argument('--slot', default='')
    p.add_argument('--signer-workflow', help="the workflow that signs the slot's manifests "
                   "(default: the platform's build signer; a warm-up shard's own slot: the "
                   "warm-up's)")
    p.add_argument('--repo', help="the repository whose main signs (default: the platform's)")
    p.add_argument('--warm-key', default='', help='<Helium version>-<12 hex digits>: also the '
                   "manifests a warm-up of that Helium left")
    p.add_argument('--thinlto-out', default='', help="where to put the slot's verified ThinLTO "
                   'cache archive')
    p.add_argument('--min-epoch', type=_epoch, help='turn down files of an older epoch, and fail '
                   'for a slot of one (empty or 0: none)')
    _revoked_args(p)
    p.add_argument('--gh', default='gh')
    _proxy_args(p)


def _parser():
    parser = argparse.ArgumentParser(prog='cache', description=__doc__.split('\n\n', 1)[0])
    commands = parser.add_subparsers(dest='command', required=True)

    p = commands.add_parser('run', help='the cache around a build, in one step')
    _loads_args(p)
    p.add_argument('--thinlto-archive', default='', help='where the build packs its ThinLTO '
                   'cache to publish')
    p.add_argument('--thinlto-base-in', type=_thinlto_base, default='',
                   help="an earlier job's thinlto-base: cold, or the SHA-256 of the archive it "
                   'handed the build')
    p.add_argument('--listen-host', help="the proxy's address (default: loopback, or Docker's "
                   "bridge gateway)")
    p.add_argument('--mem-budget-mib', type=int)
    p.add_argument('--manifest-out', help='where the manifest to publish goes')
    p.add_argument('--stats-out', help="write the proxy's counters here as JSON")
    p.add_argument('--ok-status', type=_codes, default=frozenset({0}),
                   help="the build's exit statuses that count as success (default: 0)")
    p.add_argument('--address-env', action='append', default=[],
                   help="also put the proxy's address in this variable")
    p.add_argument('--mode-env', action='append', default=[],
                   help='also put the mode in this variable')
    p.add_argument('--forward-output', action='append', default=[],
                   help='a step output the build may set through ZELIUM_CHILD_OUTPUT')
    p.add_argument('--allow-workflow-commands', action='store_true',
                   help="let the runner act on the build's workflow commands")
    p.add_argument('--cwd', help="the build's working directory")
    p.add_argument('--keep-state', action='store_true')
    p.add_argument('build', nargs=argparse.REMAINDER)

    p = commands.add_parser('check', help='whether the cache can run')
    p.add_argument('--mode', required=True, choices=MODES)
    p.add_argument('--slot', default='')

    p = commands.add_parser('pull-manifests', help='pull and verify what a build starts from')
    _loads_args(p)

    p = commands.add_parser('decide', help='decide_publish on the given state')
    p.add_argument('--state', help='a JSON object of CacheState fields (flags override it)')
    p.add_argument('--mode', choices=MODES)
    p.add_argument('--base', choices=BASES)
    p.add_argument('--pull-security', type=int)
    p.add_argument('--serve-security', type=int)
    p.add_argument('--cas-mismatches', help='the count as reported (-1 or empty: none)')
    p.add_argument('--stopped', type=_bool)
    p.add_argument('--manifest-saved', type=_bool)
    p.add_argument('--ac-writes')
    p.add_argument('--build-ok', type=_bool)
    p.add_argument('--thinlto-base', help='cold, or the SHA-256 of the archive restored')
    p.add_argument('--thinlto-check', choices=(*THINLTO_CHECKS, 'identical'))
    p.add_argument('--thinlto-archive', type=_bool)

    for name, help_ in (('inspect-manifest', 'check a manifest a build job saved, to attest'),
                        ('publish-manifest', 'check a manifest a build job saved, and push it')):
        p = commands.add_parser(name, help=help_)
        p.add_argument('--manifest', required=True)
        p.add_argument('--expected-sha256', required=True)
        p.add_argument('--slot', required=True)
        p.add_argument('--mode', required=True, choices=MODES)
        if name == 'inspect-manifest':
            p.add_argument('--output', default='manifest', type=gha.output_name,
                           help="the step output for the checked copy's path")
        _proxy_args(p)

    p = commands.add_parser('publish-file', help="push a file if the slot holds the build's base")
    p.add_argument('--file', required=True)
    p.add_argument('--expected-sha256', required=True)
    p.add_argument('--slot', required=True)
    p.add_argument('--base', required=True, help='cold, or the SHA-256 the slot must still hold')
    p.add_argument('--mode', required=True, choices=MODES)
    _revoked_args(p)
    _proxy_args(p)

    p = commands.add_parser('reset-file', help="replace a slot's file with its reset marker")
    p.add_argument('--slot', required=True)
    p.add_argument('--mode', required=True, choices=MODES)
    p.add_argument('--expected-sha256', help='the SHA-256 the marker must have: the one '
                   '`thinlto reset-marker` wrote for the attestation')
    _proxy_args(p)

    p = commands.add_parser('cleanup', help='delete the state directory and the client key')
    p.add_argument('--state-dir')
    return parser


def _int_or_text(text):
    if text is None:
        return None
    text = str(text).strip()
    return int(text) if re.fullmatch(r'-?[0-9]+', text) else (text or None)


def _decide(args):
    fields = {}
    if args.state:
        with open(args.state, encoding='utf-8') as file:
            data = json.load(file)
        known = {field.name for field in dataclasses.fields(CacheState)}
        fields.update({key: value for key, value in data.items() if key in known})
    for name, value in (('mode', args.mode), ('base', args.base),
                        ('pull_security', args.pull_security),
                        ('serve_security', args.serve_security),
                        ('stopped', args.stopped), ('manifest_saved', args.manifest_saved),
                        ('build_ok', args.build_ok), ('thinlto_archive', args.thinlto_archive)):
        if value is not None:
            fields[name] = value
    if args.cas_mismatches is not None:
        fields['cas_mismatch'] = _int_or_text(args.cas_mismatches)
    if args.ac_writes is not None:
        fields['ac_writes'] = _int_or_text(args.ac_writes)
    if args.thinlto_base is not None:
        base = args.thinlto_base.strip().lower()
        fields['thinlto_base'] = ('cold' if base == 'cold' else
                                  'restored' if artifact.DIGEST.fullmatch(base) else '')
    if args.thinlto_check is not None:
        fields['thinlto_check'] = {'identical': 'match'}.get(args.thinlto_check,
                                                             args.thinlto_check)
    decision = decide_publish(CacheState(**fields))
    print(json.dumps(dataclasses.asdict(decision), indent=2))
    for name, value in (('should-publish', decision.manifest),
                        ('publish-reason', decision.reason),
                        ('thinlto-publish', decision.thinlto),
                        ('thinlto-reason', decision.thinlto_reason),
                        ('thinlto-reset', decision.thinlto_reset),
                        ('security', decision.security)):
        gha.set_output(name, str(value).lower() if isinstance(value, bool) else value)
    if decision.failure:
        gha.error(decision.failure, title='SECURITY: CAS SHA-256 mismatch detected'
                  if decision.security else 'Remote cache')
        return 1
    return 0


def _with_secrets(mode, slot):
    mode, reason = check_settings(mode, slot)
    if mode == 'off':
        raise CacheError(f'the cache cannot run: {reason or "mode off"}')


def main(argv=None, *, runner=subprocess.run, sleep=time.sleep):
    args = _parser().parse_args(argv)
    environ = os.environ
    state_dir = getattr(args, 'state_dir', None) or default_dir('zelium-reapi')
    try:
        if args.command == 'check':
            mask_endpoint()
            mode, reason = check_settings(args.mode, args.slot)
            if reason:
                gha.warning(f'building without the remote cache: {reason}', title='Remote cache')
            print(f'remote cache: {mode}' + (f', slot {args.slot}' if mode != 'off' else ''))
            gha.set_output('enabled', str(mode != 'off').lower())
            gha.set_output('mode', mode)
            return 0
        if args.command == 'decide':
            return _decide(args)
        if args.command == 'cleanup':
            proxy.remove_tree(state_dir)
            return 0
        if args.command == 'run':
            build = args.build[1:] if args.build[:1] == ['--'] else args.build
            options = RunOptions(
                platform=args.platform, mode=args.mode, slot=args.slot,
                signer=args.signer_workflow, repo=args.repo, warm_key=args.warm_key,
                thinlto_out=args.thinlto_out, thinlto_archive=args.thinlto_archive,
                thinlto_base_in=args.thinlto_base_in, min_epoch=args.min_epoch,
                revoked=tuple(sorted(_revoked(args))),
                proxy_path=args.proxy, proxy_sha256=args.proxy_sha256,
                zelium_root=args.zelium_root, go=args.go, go_cache=args.go_cache, gh=args.gh,
                listen_host=args.listen_host, mem_budget_mib=args.mem_budget_mib,
                state_dir=args.state_dir, manifest_out=args.manifest_out,
                stats_out=args.stats_out, ok_status=args.ok_status,
                address_env=tuple(args.address_env), mode_env=tuple(args.mode_env),
                forward_outputs=tuple(args.forward_output),
                stop_commands=not args.allow_workflow_commands, cwd=args.cwd,
                keep_state=args.keep_state)
            return run_cache(options, build, runner=runner, sleep=sleep)
        if args.command == 'pull-manifests':
            return _pull_manifests(args, state_dir, runner, sleep)
        mask_endpoint()
        fresh_dir(state_dir)
        try:
            return _publish(args, state_dir, environ, runner, sleep)
        finally:
            shutil.rmtree(os.path.join(state_dir, 'pki'), ignore_errors=True)
    except TamperedError as error:
        gha.error(f'SECURITY: CAS SHA-256 mismatch detected: {error}',
                  title='SECURITY: CAS SHA-256 mismatch detected')
        return 1
    except (CacheError, proxy.ProxyError, slots.SlotError, artifact.ArtifactError) as error:
        gha.error(str(error), title='Remote cache')
        return 1


def _pull_manifests(args, state_dir, runner, sleep):
    mask_endpoint()
    mode, reason = check_settings(args.mode, args.slot)
    if mode == 'off':
        print(json.dumps({'mode': 'off', 'reason': reason}))
        gha.set_output('mode', 'off')
        return 0
    fresh_dir(state_dir)
    command, _ = obtain_proxy(state_dir, proxy_path=args.proxy, proxy_sha256=args.proxy_sha256,
                              zelium_root=args.zelium_root, go=args.go, go_cache=args.go_cache,
                              runner=runner, echo=lambda text: print(text, file=sys.stderr))
    job = CacheJob(args.platform, args.slot, command, state_dir, mode=mode,
                   signer=args.signer_workflow, repo=args.repo, warm_key=args.warm_key,
                   thinlto_out=args.thinlto_out, min_epoch=args.min_epoch,
                   revoked=_revoked(args), gh=args.gh, runner=runner, sleep=sleep,
                   echo=lambda text: print(text, file=sys.stderr))
    try:
        loads = job.prepare()
    finally:
        job.delete_pki()
    files = loads.files()
    print(json.dumps({'mode': loads.mode, 'base': loads.base, 'manifest': files['base'],
                      'warm': files['warm'], 'thinlto': loads.thinlto,
                      'thinlto-sha256': loads.thinlto_sha256}, indent=2))
    for name, value in (('mode', loads.mode), ('base', loads.base),
                        ('warm-manifests', loads.warm_count), ('thinlto', loads.thinlto),
                        ('thinlto-sha256', loads.thinlto_sha256)):
        gha.set_output(name, value)
    return 0


def _publish(args, state_dir, environ, runner, sleep):
    _check_write(args.mode)
    slots.validate(args.slot)
    command = _proxy_for(args, state_dir, environ, runner)
    if args.command in ('inspect-manifest', 'publish-manifest'):
        copy = inspect_manifest(args.manifest, args.expected_sha256, args.slot, command,
                                state_dir, runner=runner, environ=environ)
        if args.command == 'inspect-manifest':
            # The checked copy is what the attestation step signs.
            target = default_dir(os.path.join('zelium-cache-publish', 'ac.new.zst'))
            os.makedirs(os.path.dirname(target), exist_ok=True)
            shutil.copyfile(copy, target)
            artifact.verify_file(target, args.expected_sha256)
            print(target)
            gha.set_output(args.output, target)
            return 0
        _with_secrets('write', args.slot)
        upstream = write_pki(os.path.join(state_dir, 'pki'), environ)
        pushed = _push(command, 'manifest', args.slot, copy, '5m', upstream, environ,
                       sleep=sleep, runner=runner)
        if pushed:
            gha.summary(f'Published: `{pushed}`\n')
        else:
            # The attested file is still good; only the next build starts from the older one.
            gha.warning('could not publish the action-cache manifest; the next build starts '
                        'from the one before', title='Remote cache')
            gha.summary('Publishing the manifest failed; the slot keeps the one before.\n')
        return 0
    _with_secrets('write', args.slot)
    upstream = write_pki(os.path.join(state_dir, 'pki'), environ)
    if args.command == 'reset-file':
        marker = os.path.join(state_dir, 'reset')
        try:
            data = thinlto_reset_marker(args.slot)
        except ThinltoRefused as error:
            raise CacheError(str(error)) from error
        with open(marker, 'wb') as file:
            file.write(data)
        if args.expected_sha256:
            try:
                artifact.verify_file(marker, args.expected_sha256)
            except artifact.ArtifactError as error:
                raise CacheError(f'the reset marker of {args.slot} is not the one attested: '
                                 f'{error}') from error
        if not _push(command, 'file', args.slot, marker, '5m', upstream, environ, sleep=sleep,
                     runner=runner):
            raise CacheError(f'could not reset {args.slot}: the next builds may use what it held')
        gha.summary(f'`{args.slot}` reset: the next builds start without it until one publishes '
                    'a new one.\n')
        return 0
    base = args.base.strip().lower()
    if base != 'cold' and not artifact.DIGEST.fullmatch(base):
        raise CacheError("--base is neither 'cold' nor the SHA-256 of a restored file")
    revoked = _revoked(args)
    copy = os.path.join(state_dir, 'file')
    # Moved, not copied: it may be gigabytes, on the runner's small disk.
    shutil.move(args.file, copy)
    artifact.verify_file(copy, args.expected_sha256)
    current = stat_file(command, args.slot, upstream, environ, runner=runner, sleep=sleep)
    accepted = cold_slot_digests(args.slot, revoked) if base == 'cold' else {base}
    if current is None or current not in accepted:
        if current is None:
            what = 'could not be read'
        elif base == 'cold':
            what = (f'holds `{current[:12]}`, which this build did not start from (it linked '
                    'cold)')
        else:
            what = f'holds `{current[:12] or "nothing"}`, not `{base[:12]}`'
        gha.warning(f'{args.slot} changed since this build started (or {what}); not '
                    'publishing', title='Remote cache')
        gha.summary(f'Not published: `{args.slot}` {what}.\n')
        return 0
    pushed = _push(command, 'file', args.slot, copy, '30m', upstream, environ, sleep=sleep,
                   runner=runner)
    if pushed:
        gha.summary(f'Published: `{pushed}`\n')
    else:
        gha.warning(f'could not publish {args.slot}; the next build starts from the one before',
                    title='Remote cache')
        gha.summary(f'Publishing `{args.slot}` failed; the slot keeps the one before.\n')
    return 0
