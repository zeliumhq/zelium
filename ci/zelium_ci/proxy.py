"""reapi-trust-proxy in a CI job: built from this checkout by the job that runs it, and run as a
child of the step that builds, so that nothing of it outlives that step.

build_proxy() builds tools/reapi-trust-proxy statically (CGO_ENABLED=0) and without paths or build
IDs in the binary (-trimpath, -buildid=), from what go.sum pins and nothing else: -mod=readonly,
Go's checksum database, no user configuration (GOENV=off), no cgo, and unless told otherwise a Go
cache of its own that it deletes afterwards. A job that runs the proxy builds it, so it needs no
job that builds it for others, no artifact of the binary and no digest to check that against.

ProxySession runs `reapi-trust-proxy serve` as a child of this process:
- every start (attempt n) logs to serve-<n>.log, and has a control file, summary and saved
  manifest of its own, so that nothing an attempt that did not serve wrote is taken for the
  attempt that did;
- the proxy listens on HOST:0, the system picks the port, and the address comes from the control
  file, which must name this very process (its pid) and an address of the platform's kind
  (siso.check_address) that takes connections;
- an attempt that does not serve in time is stopped before the next one starts;
- stop() asks the proxy to stop through its control endpoint, waits while it writes its manifest,
  its summary and its final counters, and kills it only after that.

The counters come from the proxy's reply to stop, else from the final stats line of the log of the
attempt that served, never from another attempt's log. mismatch_count() takes cas_mismatch_count
only as an integer from 0, and anything else as no count at all. security_lines() finds the
SECURITY: lines of every attempt's log and of the pulls' log (pull.log).

run_untrusted() runs a build with gha.untrusted_env(): without GITHUB_OUTPUT, GITHUB_ENV,
GITHUB_PATH, GITHUB_STATE, GITHUB_STEP_SUMMARY, the job's tokens and the cache's credentials, and
with the runner's workflow commands stopped while it runs, so that it can set no output of the
step. What the step reports, the trusted process that ran the build writes after it exits.

    python3 ci/zelium_ci proxy build --out PATH [--zelium-root DIR] [--goos OS] [--goarch ARCH]
        [--go PROGRAM] [--go-cache DIR] [--output NAME] [--path-output NAME]
    python3 ci/zelium_ci proxy scan DIR

`build` prints the binary's SHA-256 (with --output and --path-output, also as those step outputs;
on Windows, or with --goos windows, the binary's name ends in .exe). `scan` prints the SECURITY:
lines of the proxy's logs in DIR and exits 1 when there are any.
"""

from __future__ import annotations

import argparse
import contextlib
import dataclasses
import glob
import ipaddress
import json
import os
import re
import shutil
import signal
import socket
import stat
import subprocess
import sys
import tempfile
import threading
import time
from pathlib import Path

from . import artifact, gha, siso
from .retry import Backoff

ROOT = Path(__file__).resolve().parents[2]
SOURCE = 'tools/reapi-trust-proxy'
NAME = 'reapi-trust-proxy'
LDFLAGS = '-s -w -buildid='
# Go's settings that could make the build fetch or trust something other than what go.sum pins,
# or build something other than a static binary for the target; build_proxy sets its own.
GO_DROP = ('GOFLAGS', 'GOPROXY', 'GOSUMDB', 'GONOSUMDB', 'GONOSUMCHECK', 'GONOPROXY',
           'GOPRIVATE', 'GOINSECURE', 'GOWORK', 'GOENV', 'GOPATH', 'GOCACHE', 'GOMODCACHE',
           'GOTOOLCHAIN', 'GOEXPERIMENT', 'GOOS', 'GOARCH', 'GOAMD64', 'GOARM', 'GOARM64',
           'GO386', 'GOVCS', 'GOAUTH', 'CGO_ENABLED', 'CGO_CFLAGS', 'CGO_LDFLAGS', 'CC', 'CXX')
# Fetching modules may fail for a moment.
BUILD_BACKOFF = Backoff(attempts=3, delay=10)
BUILD_TIMEOUT = 1800

READY_TIMEOUT = 90.0
STOP_TIMEOUT = 300.0
EXIT_TIMEOUT = 60.0
PROBE_TIMEOUT = 5.0
PULL_LOG = 'pull.log'
SECURITY = 'SECURITY:'
_FINAL_STATS = re.compile(r'final stats: (\{.*\})\s*$')
# The variables a build finds the proxy in, besides those the caller names.
ADDRESS_ENV = 'ZELIUM_REAPI_ADDRESS'
MODE_ENV = 'ZELIUM_REAPI_MODE'


class ProxyError(RuntimeError):
    """The proxy could not be built, started or stopped as it must be"""


# --- Building it. ---

@dataclasses.dataclass(frozen=True)
class BuiltProxy:
    path: str
    sha256: str
    commit: str


def target_is_windows(goos=None):
    return (goos or ('windows' if os.name == 'nt' else '')) == 'windows'


def binary_path(out, goos=None):
    """out, with .exe for a Windows binary"""
    out = os.fspath(out)
    if target_is_windows(goos) and not out.lower().endswith('.exe'):
        out += '.exe'
    return out


def go_env(cache_dir, *, goos=None, goarch=None, environ=None):
    """The environment of go build: the job's without its secrets or Go settings, and Go's own"""
    env = gha.untrusted_env(environ, drop=GO_DROP)
    env.update({
        'CGO_ENABLED': '0',
        'GOENV': 'off',
        'GOFLAGS': '-mod=readonly',
        'GOWORK': 'off',
        'GOPROXY': 'https://proxy.golang.org,direct',
        'GOSUMDB': 'sum.golang.org',
        'GOPATH': os.path.join(cache_dir, 'path'),
        'GOCACHE': os.path.join(cache_dir, 'build'),
        'GOMODCACHE': os.path.join(cache_dir, 'mod'),
    })
    if goos:
        env['GOOS'] = goos
    if goarch:
        env['GOARCH'] = goarch
    return env


def remove_tree(path):
    """Deletes a directory, Go's read-only module cache included"""
    for root, dirs, files in os.walk(path):
        for name in dirs:
            with contextlib.suppress(OSError):
                os.chmod(os.path.join(root, name), stat.S_IRWXU)
        for name in files:
            with contextlib.suppress(OSError):
                os.chmod(os.path.join(root, name), stat.S_IREAD | stat.S_IWRITE)
    shutil.rmtree(path, ignore_errors=True)


def source_commit(root=ROOT, runner=subprocess.run):
    """The commit of the checkout at root, or 'unknown'"""
    try:
        done = runner(['git', '-C', str(root), 'rev-parse', 'HEAD'], capture_output=True,
                      text=True, timeout=60, check=False)
    except (OSError, subprocess.SubprocessError):
        return 'unknown'
    commit = (done.stdout or '').strip()
    return commit if done.returncode == 0 and re.fullmatch(r'[0-9a-f]{40}', commit) else 'unknown'


def build_proxy(out_path, zelium_root=ROOT, *, go='go', goos=None, goarch=None, cache_dir=None,
                environ=None, runner=subprocess.run, backoff=BUILD_BACKOFF, sleep=time.sleep,
                echo=print, warn=gha.warning, timeout=BUILD_TIMEOUT):
    """Builds reapi-trust-proxy from zelium_root into out_path (.exe added for Windows)

    cache_dir: a Go cache to keep using; by default one of its own, deleted afterwards. A binary
    for this machine (no goos or goarch) must answer -h. Returns a BuiltProxy; raises ProxyError.
    """
    environ = os.environ if environ is None else environ
    source = Path(zelium_root) / SOURCE
    for name in ('go.mod', 'go.sum'):
        if not (source / name).is_file():
            raise ProxyError(f'no {SOURCE}/{name} in {zelium_root}')
    out = os.path.abspath(binary_path(out_path, goos))
    os.makedirs(os.path.dirname(out), exist_ok=True)
    with contextlib.suppress(FileNotFoundError):
        os.remove(out)
    temporary = cache_dir is None
    cache = (tempfile.mkdtemp(prefix='zelium-go-', dir=environ.get('RUNNER_TEMP') or None)
             if temporary else os.path.abspath(cache_dir))
    command = [go, 'build', '-trimpath', '-buildvcs=false', f'-ldflags={LDFLAGS}', '-o', out, '.']
    try:
        env = go_env(cache, goos=goos, goarch=goarch, environ=environ)
        target = f'{goos or "this OS"}/{goarch or "this architecture"}'
        for attempt in range(1, backoff.attempts + 1):
            echo(f'go build -trimpath -buildvcs=false -ldflags="{LDFLAGS}" '
                 f'({SOURCE}, CGO_ENABLED=0, {target})')
            try:
                code = runner(command, cwd=str(source), env=env, timeout=timeout,
                              check=False).returncode
            except subprocess.TimeoutExpired:
                code = 124
            except OSError as error:
                raise ProxyError(f'{go} cannot run: {error}') from error
            if code == 0:
                break
            if attempt == backoff.attempts:
                raise ProxyError(f'go build of {NAME} failed (exit {code})')
            wait = backoff.wait(attempt)
            warn(f'go build of {NAME} failed (attempt {attempt} of {backoff.attempts}, exit '
                 f'{code}). Trying again in {wait:g} s')
            sleep(wait)
    finally:
        if temporary:
            remove_tree(cache)
    if not os.path.isfile(out):
        raise ProxyError(f'go build wrote no {out}')
    if goos is None and goarch is None:
        try:
            done = runner([out, '-h'], capture_output=True, text=True, timeout=60, check=False)
        except (OSError, subprocess.SubprocessError) as error:
            raise ProxyError(f'{out} does not run: {error}') from error
        if done.returncode != 0:
            raise ProxyError(f'{out} -h exited {done.returncode}')
    built = BuiltProxy(out, artifact.file_sha256(out), source_commit(zelium_root, runner))
    echo(f'{NAME} {built.commit[:12]}: sha256 {built.sha256}')
    return built


# --- What the proxy logged. ---

def counter(stats, name):
    """A counter of the proxy's stats: an integer from 0, else None"""
    if not isinstance(stats, dict):
        return None
    value = stats.get(name)
    if isinstance(value, bool) or not isinstance(value, int) or value < 0:
        return None
    return value


def mismatch_count(stats):
    """cas_mismatch_count of the proxy's stats, or None when it is missing or not a count"""
    return counter(stats, 'cas_mismatch_count')


def _json_object(text):
    try:
        value = json.loads(text)
    except ValueError:
        return None
    return value if isinstance(value, dict) else None


def reply_stats(stdout):
    """The counters of `reapi-trust-proxy stop`'s reply (its last stats: line), or None"""
    lines = [line for line in (stdout or '').splitlines() if line.startswith('stats: ')]
    return _json_object(lines[-1][len('stats: '):]) if lines else None


def final_stats(log):
    """The counters on the last final stats line of one serve log, or None"""
    try:
        with open(log, encoding='utf-8', errors='replace') as file:
            matches = [_FINAL_STATS.search(line) for line in file]
    except OSError:
        return None
    matches = [match for match in matches if match]
    return _json_object(matches[-1][1]) if matches else None


def security_lines(directory, *, serve=True, pull=True):
    """The SECURITY: lines of every serve-<n>.log in directory and of its pull.log"""
    paths = sorted(glob.glob(os.path.join(glob.escape(str(directory)), 'serve-*.log'))) \
        if serve else []
    if pull:
        paths.append(os.path.join(directory, PULL_LOG))
    lines = []
    for path in paths:
        try:
            with open(path, encoding='utf-8', errors='replace') as file:
                lines += [line.rstrip('\r\n') for line in file if SECURITY in line]
        except FileNotFoundError:
            continue
    return lines


def log_tail(path, count=60):
    try:
        with open(path, encoding='utf-8', errors='replace') as file:
            return [line.rstrip('\r\n') for line in file][-count:]
    except OSError:
        return []


def show_log(path, count=60, echo=print):
    lines = log_tail(path, count)
    if lines:
        echo(f'::group::{NAME} log ({os.path.basename(path)})')
        for line in lines:
            echo(line)
        echo('::endgroup::')


# --- Running it. ---

def join_host_port(host, port):
    return f'[{host}]:{port}' if ':' in host else f'{host}:{port}'


def _same_host(a, b):
    a, b = a.strip('[]'), b.strip('[]')
    try:
        return ipaddress.ip_address(a) == ipaddress.ip_address(b)
    except ValueError:
        return a == b


def _detached():
    """Popen's arguments for a process that a signal to this one's group (Ctrl+C or Ctrl+Break
    at the build's deadline, say) does not reach"""
    if os.name == 'nt':
        return {'creationflags': subprocess.CREATE_NEW_PROCESS_GROUP
                | subprocess.CREATE_NO_WINDOW}
    return {'start_new_session': True}


@dataclasses.dataclass
class StopResult:
    """How the proxy that served ended"""

    attempt: int
    stats: dict | None
    # stop's reply said that the proxy saved its manifest and summary.
    saved: bool
    # The counters are stop's reply (else the log's final stats line, or nothing).
    replied: bool
    log: str
    summary: str
    manifest: str

    @property
    def mismatches(self):
        return mismatch_count(self.stats)

    @property
    def ac_writes(self):
        return counter(self.stats, 'ac_writes')


class ProxySession:
    """reapi-trust-proxy serve, run by this process (see the module's documentation)

    command: how to run the proxy (its path, or an interpreter and a script). address_kind:
    'loopback' or 'private' (siso.ADDRESS_KINDS), which listen_host must be.
    """

    def __init__(self, command, state_dir, *, listen_host='127.0.0.1', address_kind='loopback',
                 env=None, environ=None, ready_timeout=READY_TIMEOUT, stop_timeout=STOP_TIMEOUT,
                 exit_timeout=EXIT_TIMEOUT, popen=subprocess.Popen, runner=subprocess.run,
                 echo=print, warn=gha.warning):
        self.command = [command] if isinstance(command, (str, os.PathLike)) else list(command)
        self.command = [os.fspath(part) for part in self.command]
        self.state_dir = os.path.abspath(state_dir)
        siso.check_address(join_host_port(listen_host, 1), address_kind)
        self.listen_host = listen_host
        self.address_kind = address_kind
        self.env = dict(env) if env is not None else gha.untrusted_env(environ)
        self.ready_timeout, self.stop_timeout = ready_timeout, stop_timeout
        self.exit_timeout = exit_timeout
        self._popen, self._runner, self._echo, self._warn = popen, runner, echo, warn
        self.attempt = 0
        self.process = None
        self.address = None
        self._starting = None

    def _path(self, pattern, attempt=None):
        return os.path.join(self.state_dir, pattern.format(attempt or self.attempt))

    def log_file(self, attempt=None):
        return self._path('serve-{}.log', attempt)

    def control_file(self, attempt=None):
        return self._path('control-{}.json', attempt)

    def summary_file(self, attempt=None):
        return self._path('summary-{}.md', attempt)

    def manifest_file(self, attempt=None):
        return self._path('ac-{}.new.zst', attempt)

    def serve_command(self, args, attempt, save_ac):
        command = [*self.command, 'serve', '-listen', join_host_port(self.listen_host, 0)]
        if self.address_kind == 'private':
            command.append('-allow-private-listen')
        command += ['-control-addr', '127.0.0.1:0', '-control-file', self.control_file(attempt),
                    '-summary-out', self.summary_file(attempt),
                    '-spool-dir', os.path.join(self.state_dir, 'spool')]
        if save_ac:
            command += ['-save-ac', self.manifest_file(attempt)]
        return command + [str(arg) for arg in args]

    def _read_control(self, attempt):
        try:
            with open(self.control_file(attempt), encoding='utf-8') as file:
                return _json_object(file.read())
        except OSError:
            return None

    def _control_problem(self, info, process):
        if info.get('pid') != process.pid:
            return f'its control file names process {info.get("pid")!r}, not {process.pid}'
        address = info.get('reapi')
        if not isinstance(address, str):
            return 'its control file names no REAPI address'
        try:
            siso.check_address(address, self.address_kind)
        except siso.SisoError as error:
            return str(error)
        host, _, port = address.rpartition(':')
        if not _same_host(host, self.listen_host) or not port.isdigit() or int(port) == 0:
            return f'it serves on {address}, not on {self.listen_host}:PORT'
        return None

    def _probe(self, address):
        host, _, port = address.rpartition(':')
        try:
            with socket.create_connection((host.strip('[]'), int(port)), timeout=PROBE_TIMEOUT):
                return True
        except OSError:
            return False

    def _end(self, process, grace):
        """Stops a process of the proxy: asks it first (SIGTERM, on which it saves what it has
        and logs its counters), kills it after grace seconds"""
        if process.poll() is None:
            with contextlib.suppress(OSError):
                process.terminate()
            try:
                process.wait(grace)
            except subprocess.TimeoutExpired:
                with contextlib.suppress(OSError):
                    process.kill()
                with contextlib.suppress(subprocess.TimeoutExpired):
                    process.wait(10)

    def start(self, args=(), *, save_ac=False):
        """Starts the proxy with serve args beyond the session's own (-listen, -control-file,
        -summary-out, -spool-dir and with save_ac -save-ac) and waits until it serves

        True when it serves; False when it exited first, its control file did not hold up, or
        it did not serve within ready_timeout, in which case it is stopped.
        """
        self.abandon()
        self.attempt += 1
        attempt = self.attempt
        os.makedirs(os.path.join(self.state_dir, 'spool'), exist_ok=True)
        for path in (self.control_file(), self.summary_file(), self.manifest_file()):
            with contextlib.suppress(FileNotFoundError):
                os.remove(path)
        command = self.serve_command(args, attempt, save_ac)
        try:
            with open(self.log_file(), 'ab') as log:
                process = self._popen(command, stdin=subprocess.DEVNULL, stdout=log,
                                      stderr=subprocess.STDOUT, env=self.env,
                                      cwd=self.state_dir, **_detached())
        except OSError as error:
            self._warn(f'{NAME} cannot run: {error}')
            return False
        self._starting = process
        deadline = time.monotonic() + self.ready_timeout
        try:
            while True:
                info = self._read_control(attempt)
                if info is not None:
                    problem = self._control_problem(info, process)
                    if problem is None and not self._probe(info['reapi']):
                        problem = f'it takes no connections on {info["reapi"]}'
                    if problem:
                        self._warn(f'{NAME} (attempt {attempt}) does not serve as it must: '
                                   f'{problem}')
                        self._end(process, 10)
                        show_log(self.log_file(attempt), echo=self._echo)
                        return False
                    self.process, self.address = process, info['reapi']
                    self._echo(f'{NAME} {process.pid} serves on {self.address} (attempt {attempt})')
                    return True
                if process.poll() is not None:
                    show_log(self.log_file(attempt), echo=self._echo)
                    self._warn(f'{NAME} exited with {process.returncode} before it served '
                               f'(attempt {attempt})')
                    return False
                if time.monotonic() > deadline:
                    self._warn(f'{NAME} did not serve within {self.ready_timeout:g} s (attempt '
                               f'{attempt}); stopping it')
                    self._end(process, 10)
                    show_log(self.log_file(attempt), echo=self._echo)
                    return False
                time.sleep(0.2)
        finally:
            self._starting = None

    def running(self):
        return self.process is not None and self.process.poll() is None

    def abandon(self):
        """Ends a proxy of this session that still runs, without asking for its counters"""
        for process in (self._starting, self.process):
            if process is not None:
                self._end(process, 10)
        self._starting = self.process = None

    def stop(self):
        """Stops the proxy that serves: through its control endpoint, then waiting until it
        exits; one that does not answer is stopped with SIGTERM (on Windows, killed) and killed
        after exit_timeout. Returns a StopResult, also when it no longer ran."""
        attempt, process = self.attempt, self.process
        stats, saved, replied = None, False, False
        control = self.control_file(attempt)
        if process is not None and os.path.isfile(control):
            try:
                done = self._runner(
                    [*self.command, 'stop', '-control-file', control, '-timeout',
                     f'{int(self.stop_timeout)}s'],
                    capture_output=True, text=True, timeout=self.stop_timeout + 60, env=self.env,
                    check=False)
            except (OSError, subprocess.SubprocessError) as error:
                self._warn(f'{NAME} stop failed: {error}')
            else:
                for line in ((done.stdout or '') + (done.stderr or '')).splitlines():
                    self._echo(line)
                saved = done.returncode == 0
                stats = reply_stats(done.stdout)
                replied = stats is not None
        elif process is not None:
            self._warn(f'{NAME} has no control file: it no longer serves')
        if process is not None and replied:
            # It exits once it has replied.
            try:
                process.wait(self.exit_timeout)
            except subprocess.TimeoutExpired:
                self._warn(f'{NAME} {process.pid} still runs after it stopped; killing it')
                self._end(process, 5)
        elif process is not None:
            self._end(process, self.exit_timeout)
        self.process = None
        if stats is None:
            saved = False
            stats = final_stats(self.log_file(attempt)) if attempt else None
        return StopResult(attempt, stats, saved and stats is not None, replied,
                          self.log_file(attempt), self.summary_file(attempt),
                          self.manifest_file(attempt))


# --- Running untrusted code. ---

class Terminated(KeyboardInterrupt):
    """This process was asked to end (SIGTERM, SIGHUP)"""


@contextlib.contextmanager
def handle_termination():
    """While it lasts, SIGTERM and SIGHUP raise Terminated, so that the finally blocks that stop
    the proxy and the build run"""
    if threading.current_thread() is not threading.main_thread():
        yield
        return
    saved = {}

    def handler(signum, _frame):
        raise Terminated(f'signal {signum}')

    for name in ('SIGTERM', 'SIGHUP'):
        number = getattr(signal, name, None)
        if number is not None:
            with contextlib.suppress(OSError, ValueError):
                saved[number] = signal.signal(number, handler)
    try:
        yield
    finally:
        for number, previous in saved.items():
            with contextlib.suppress(OSError, ValueError):
                signal.signal(number, previous)


def _kill_group(process, sig):
    with contextlib.suppress(OSError):
        os.killpg(process.pid, sig)


def _end_tree(process, grace):
    if os.name == 'nt':
        try:
            process.wait(grace)
            return
        except subprocess.TimeoutExpired:
            pass
        with contextlib.suppress(OSError, subprocess.SubprocessError):
            subprocess.run(['taskkill', '/T', '/F', '/PID', str(process.pid)],
                           capture_output=True, timeout=60, check=False)
        with contextlib.suppress(subprocess.TimeoutExpired):
            process.wait(10)
        return
    _kill_group(process, signal.SIGTERM)
    try:
        process.wait(grace)
    except subprocess.TimeoutExpired:
        _kill_group(process, signal.SIGKILL)
        with contextlib.suppress(subprocess.TimeoutExpired):
            process.wait(10)


def run_untrusted(command, *, env=None, environ=None, cwd=None, stop_commands=True,
                  popen=subprocess.Popen, grace=30):
    """Runs command as code the job does not trust and returns its exit status

    Its environment is gha.untrusted_env(environ) with env added; with stop_commands, the runner
    acts on no workflow command it prints. On POSIX it runs in a process group of its own, which
    is killed once it exits, stragglers and all; when this process is interrupted, the build is
    asked to stop (SIGTERM, on Windows the console's Ctrl+C) and killed after grace seconds.
    """
    child_env = gha.untrusted_env(environ)
    child_env.update({name: str(value) for name, value in (env or {}).items()})
    kwargs = {} if os.name == 'nt' else {'start_new_session': True}
    sys.stdout.flush()
    sys.stderr.flush()
    with gha.stop_commands() if stop_commands else contextlib.nullcontext():
        process = popen([str(part) for part in command], env=child_env, cwd=cwd, **kwargs)
        try:
            return process.wait()
        except BaseException:
            _end_tree(process, grace)
            raise
        finally:
            if os.name != 'nt':
                _kill_group(process, signal.SIGKILL)
            sys.stdout.flush()


def child_environment(address, mode, *, address_env=(), mode_env=()):
    """The variables a build finds the proxy in: ZELIUM_REAPI_ADDRESS, ZELIUM_REAPI_MODE and the
    caller's names for them (empty and 'off' without the proxy)"""
    if not address:
        address, mode = '', 'off'
    env = {name: address for name in (ADDRESS_ENV, *address_env)}
    env.update({name: mode for name in (MODE_ENV, *mode_env)})
    return env


@dataclasses.dataclass
class ServeRun:
    # The index of the attempt that served, or None.
    served: int | None
    status: int
    stop: StopResult | None


def serve_and_run(session, attempts, command, *, mode='read', save_ac=False, address_env=(),
                  mode_env=(), env=None, cwd=None, before_run=None, run=run_untrusted):
    """Starts the proxy with the first of attempts (lists of serve args) that serves, runs command
    as untrusted code with the proxy's address, and stops the proxy

    Without an attempt that serves, command runs without the proxy (its mode 'off').
    before_run(served) runs between the two, and may raise to run nothing. Returns a ServeRun.
    """
    served = None
    try:
        for index, args in enumerate(attempts):
            if session.start(args, save_ac=save_ac):
                served = index
                break
        if before_run is not None:
            before_run(served)
        child_env = dict(env or {})
        child_env.update(child_environment(session.address if served is not None else '', mode,
                                           address_env=address_env, mode_env=mode_env))
        status = run(command, env=child_env, cwd=cwd)
    finally:
        result = session.stop() if served is not None else None
        session.abandon()
    return ServeRun(served, status, result)


# --- The command. ---

def _parser():
    parser = argparse.ArgumentParser(prog='proxy', description=__doc__.split('\n\n', 1)[0])
    commands = parser.add_subparsers(dest='command', required=True)
    p = commands.add_parser('build', help='build reapi-trust-proxy from this checkout')
    p.add_argument('--out', required=True, help='the binary to write (.exe added for Windows)')
    p.add_argument('--zelium-root', default=str(ROOT), help='the zelium checkout to build from')
    p.add_argument('--goos')
    p.add_argument('--goarch')
    p.add_argument('--go', default='go', help='the go program')
    p.add_argument('--go-cache', help='a Go cache to use and keep (default: a fresh one)')
    p.add_argument('--output', type=gha.output_name,
                   help="the step output to write the binary's SHA-256 to")
    p.add_argument('--path-output', type=gha.output_name,
                   help="the step output to write the binary's path to")
    p = commands.add_parser('scan', help="the SECURITY: lines of a state directory's logs")
    p.add_argument('dir')
    return parser


def main(argv=None, *, runner=subprocess.run, sleep=time.sleep):
    args = _parser().parse_args(argv)
    if args.command == 'scan':
        lines = security_lines(args.dir)
        for line in lines:
            gha.error(line, title='SECURITY: CAS SHA-256 mismatch detected')
        print(f'{len(lines)} SECURITY: line{"" if len(lines) == 1 else "s"}')
        return 1 if lines else 0
    try:
        built = build_proxy(args.out, args.zelium_root, go=args.go, goos=args.goos,
                            goarch=args.goarch, cache_dir=args.go_cache, runner=runner,
                            sleep=sleep, echo=lambda text: print(text, file=sys.stderr))
    except ProxyError as error:
        gha.error(str(error), title=f'{NAME} build failed')
        return 1
    print(built.sha256, flush=True)
    if args.output:
        gha.set_output(args.output, built.sha256)
    if args.path_output:
        gha.set_output(args.path_output, built.path)
    return 0
