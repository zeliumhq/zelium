"""Trying a network operation again, so that a service failing for a moment fails no build.

One loop for every caller: call() for a Python function, run() and the `retry` command for a
program. A Backoff says how many attempts there are and how long to wait between them:
exponential (delay, delay * factor, ...) by default, or linear (delay, 2 * delay, ...).

    python3 ci/zelium_ci retry [--attempts N] [--delay S] [--factor F | --linear]
        [--max-delay S] [--timeout S] [--retry-on CODES] [--what TEXT] -- COMMAND [ARG...]

The command runs until it exits 0, --attempts times at most (RETRY_TIMES, else 4), and `retry`
exits with its last status; a command that runs longer than --timeout counts as status 124. With
--retry-on only those statuses are tried again. The command finds the number of its attempt in
RETRY_ATTEMPT.
"""

from __future__ import annotations

import argparse
import dataclasses
import http.client
import os
import subprocess
import time
import urllib.error

from . import gha

ATTEMPTS = 4
DELAY = 15.0
TIMED_OUT = 124

# What a failed transfer raises: socket and urllib errors (OSError), http.client's own, and a
# download command's exit.
NETWORK_ERRORS = (OSError, http.client.HTTPException, subprocess.CalledProcessError)


@dataclasses.dataclass(frozen=True)
class Backoff:
    """How often to try, and how long to wait after each failed attempt"""

    attempts: int = ATTEMPTS
    delay: float = DELAY
    factor: float = 2.0
    linear: bool = False
    max_delay: float | None = None

    def __post_init__(self):
        if self.attempts < 1:
            raise ValueError(f'attempts must be at least 1, not {self.attempts}')
        if self.delay < 0 or self.factor < 1:
            raise ValueError('delay must not be negative, nor factor below 1')
        if self.max_delay is not None and self.max_delay < 0:
            raise ValueError('max_delay must not be negative')

    def wait(self, attempt):
        """Seconds to wait after failed attempt number attempt (1 for the first)"""
        if attempt < 1:
            raise ValueError(f'attempt numbers start at 1, not {attempt}')
        wait = self.delay * attempt if self.linear else self.delay * self.factor ** (attempt - 1)
        return wait if self.max_delay is None else min(wait, self.max_delay)

    def waits(self):
        """Every wait, in order: one fewer than there are attempts"""
        return [self.wait(attempt) for attempt in range(1, self.attempts)]


def is_transient(error):
    """Whether another attempt may succeed: not after an HTTP answer that will be the same"""
    if isinstance(error, urllib.error.HTTPError):
        return error.code >= 500 or error.code in (408, 429)
    return True


def _seconds(value):
    return f'{value:g} s'


def call(action, what, *, backoff=Backoff(), errors=NETWORK_ERRORS, transient=is_transient,
         sleep=time.sleep, warn=gha.warning):
    """Returns action(), calling it again after one of errors, backoff.attempts times in all

    An error for which transient() is false, and the last attempt's error, are raised.
    """
    for attempt in range(1, backoff.attempts):
        try:
            return action()
        except errors as error:  # pylint: disable=catching-non-exception
            if transient is not None and not transient(error):
                raise
            wait = backoff.wait(attempt)
            reason = str(error).rstrip('.') or type(error).__name__
            warn(f'{what} failed (attempt {attempt} of {backoff.attempts}): {reason}. '
                 f'Trying again in {_seconds(wait)}')
            sleep(wait)
    return action()


def run(command, what=None, *, backoff=Backoff(), retry_on=None, timeout=None, env=None,
        sleep=time.sleep, warn=gha.warning, runner=subprocess.run):
    """Runs command until it exits 0, backoff.attempts times at most; returns its last status

    retry_on: the statuses to try again after (default: any but 0). timeout: seconds per attempt;
    an attempt that takes longer is stopped and counts as status 124. The command's output is not
    captured, and its environment (env, else this process's) has RETRY_ATTEMPT set.
    """
    what = what or ' '.join(str(part) for part in command)
    base = dict(os.environ if env is None else env)
    status = 0
    for attempt in range(1, backoff.attempts + 1):
        try:
            status = runner(list(command), env={**base, 'RETRY_ATTEMPT': str(attempt)},
                            timeout=timeout, check=False).returncode
        except subprocess.TimeoutExpired:
            status = TIMED_OUT
        except OSError as error:  # no such program: no attempt will find it
            warn(f'{what} cannot run: {error}')
            return 127
        if status == 0:
            return 0
        if retry_on is not None and status not in retry_on:
            return status
        if attempt == backoff.attempts:
            break
        wait = backoff.wait(attempt)
        warn(f'{what} failed (attempt {attempt} of {backoff.attempts}, exit {status}). '
             f'Trying again in {_seconds(wait)}')
        sleep(wait)
    warn(f'{what} failed {backoff.attempts} times; the last time: exit {status}')
    return status


def _codes(text):
    try:
        return frozenset(int(code) for code in text.split(',') if code.strip())
    except ValueError as error:
        raise argparse.ArgumentTypeError(f'expected exit codes like 1,75: {text!r}') from error


def main(argv=None, *, runner=subprocess.run, sleep=time.sleep):
    parser = argparse.ArgumentParser(
        prog='retry', description=__doc__.split('\n\n', 1)[0],
        epilog='Put -- before the command.')
    default_attempts = os.environ.get('RETRY_TIMES', '')
    parser.add_argument('--attempts', type=int,
                        default=int(default_attempts) if default_attempts.isdigit() else ATTEMPTS)
    parser.add_argument('--delay', type=float, default=DELAY,
                        help='seconds to wait after the first failure')
    parser.add_argument('--factor', type=float, default=2.0,
                        help='the next wait is this many times as long (exponential backoff)')
    parser.add_argument('--linear', action='store_true',
                        help='wait delay, 2 * delay, 3 * delay ... instead')
    parser.add_argument('--max-delay', type=float, help='the longest wait, in seconds')
    parser.add_argument('--timeout', type=float, help='seconds one attempt may take')
    parser.add_argument('--retry-on', type=_codes, help='only these exit codes are tried again')
    parser.add_argument('--what', help='what the command does, for the warnings')
    parser.add_argument('command', nargs=argparse.REMAINDER)
    args = parser.parse_args(argv)
    command = args.command[1:] if args.command[:1] == ['--'] else args.command
    if not command:
        parser.error('no command given')
    try:
        backoff = Backoff(args.attempts, args.delay, args.factor, args.linear, args.max_delay)
    except ValueError as error:
        parser.error(str(error))
    return run(command, args.what, backoff=backoff, retry_on=args.retry_on,
               timeout=args.timeout, runner=runner, sleep=sleep)
