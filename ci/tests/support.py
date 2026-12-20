"""Shared by the tests: puts ci/ on sys.path, so that `import zelium_ci` finds this checkout's."""

import contextlib
import io
import os
import sys
import tempfile
from pathlib import Path

CI_DIR = Path(__file__).resolve().parent.parent
ROOT = CI_DIR.parent
if str(CI_DIR) not in sys.path:
    sys.path.insert(0, str(CI_DIR))


@contextlib.contextmanager
def captured():
    """Captures stdout and stderr: yields (out, err) StringIOs"""
    out, err = io.StringIO(), io.StringIO()
    with contextlib.redirect_stdout(out), contextlib.redirect_stderr(err):
        yield out, err


@contextlib.contextmanager
def environment(**values):
    """Sets (or with None, removes) environment variables for the block"""
    saved = {name: os.environ.get(name) for name in values}
    try:
        for name, value in values.items():
            if value is None:
                os.environ.pop(name, None)
            else:
                os.environ[name] = value
        yield
    finally:
        for name, value in saved.items():
            if value is None:
                os.environ.pop(name, None)
            else:
                os.environ[name] = value


@contextlib.contextmanager
def temporary_dir():
    with tempfile.TemporaryDirectory(prefix='zelium-ci-test-') as name:
        yield Path(name)


class Completed:
    """What subprocess.run returns, for fake runners"""

    def __init__(self, returncode=0, stdout='', stderr=''):
        self.returncode, self.stdout, self.stderr = returncode, stdout, stderr


class FakeRunner:
    """A subprocess.run stand-in that answers with the given results in turn and records calls"""

    def __init__(self, *results):
        self.results = list(results)
        self.calls = []

    def __call__(self, command, **kwargs):
        self.calls.append((list(command), kwargs))
        result = self.results.pop(0) if len(self.results) > 1 else self.results[0]
        if isinstance(result, BaseException):
            raise result
        return result


class Sleeps(list):
    """A time.sleep stand-in that records the waits"""

    def __call__(self, seconds):
        self.append(seconds)
