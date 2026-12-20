import subprocess
import sys
import unittest
import urllib.error

import support
from zelium_ci import retry
from zelium_ci.retry import Backoff


class BackoffTest(unittest.TestCase):
    def test_exponential(self):
        self.assertEqual(Backoff(attempts=4, delay=15).waits(), [15, 30, 60])
        self.assertEqual(Backoff(attempts=5, delay=5, factor=3).waits(), [5, 15, 45, 135])

    def test_linear_like_the_old_shell_helper(self):
        # retry.sh: 30 s, 60 s, 90 s between four attempts.
        self.assertEqual(Backoff(attempts=4, delay=30, linear=True).waits(), [30, 60, 90])

    def test_powershell_helper_shape(self):
        # retry.ps1 and retry.py: 15 s doubling, four attempts.
        self.assertEqual(Backoff().waits(), [15, 30, 60])

    def test_max_delay(self):
        self.assertEqual(Backoff(attempts=5, delay=10, max_delay=25).waits(), [10, 20, 25, 25])

    def test_single_attempt_never_waits(self):
        self.assertEqual(Backoff(attempts=1).waits(), [])

    def test_invalid(self):
        for kwargs in ({'attempts': 0}, {'delay': -1}, {'factor': 0.5}, {'max_delay': -1}):
            with self.assertRaises(ValueError, msg=kwargs):
                Backoff(**kwargs)
        with self.assertRaises(ValueError):
            Backoff().wait(0)


class CallTest(unittest.TestCase):
    def setUp(self):
        self.sleeps = support.Sleeps()
        self.warnings = []

    def call(self, action, **kwargs):
        return retry.call(action, 'Downloading x', sleep=self.sleeps,
                          warn=self.warnings.append, **kwargs)

    def test_returns_first_success(self):
        self.assertEqual(self.call(lambda: 7), 7)
        self.assertEqual(self.sleeps, [])

    def test_retries_then_succeeds(self):
        results = [OSError('reset'), OSError('reset'), 'ok']

        def action():
            result = results.pop(0)
            if isinstance(result, Exception):
                raise result
            return result

        self.assertEqual(self.call(action, backoff=Backoff(attempts=4, delay=2)), 'ok')
        self.assertEqual(self.sleeps, [2, 4])
        self.assertEqual(self.warnings[0],
                         'Downloading x failed (attempt 1 of 4): reset. Trying again in 2 s')

    def test_raises_after_last_attempt(self):
        calls = []

        def action():
            calls.append(1)
            raise OSError('down')

        with self.assertRaises(OSError):
            self.call(action, backoff=Backoff(attempts=3, delay=1))
        self.assertEqual(len(calls), 3)
        self.assertEqual(self.sleeps, [1, 2])

    def test_permanent_http_error_is_not_retried(self):
        def action():
            raise urllib.error.HTTPError('https://x', 404, 'Not Found', {}, None)

        with self.assertRaises(urllib.error.HTTPError):
            self.call(action)
        self.assertEqual(self.sleeps, [])

    def test_other_errors_pass_through(self):
        def action():
            raise KeyError('bug')

        with self.assertRaises(KeyError):
            self.call(action)
        self.assertEqual(self.sleeps, [])

    def test_is_transient(self):
        def http(code):
            return urllib.error.HTTPError('https://x', code, 'm', {}, None)

        self.assertTrue(retry.is_transient(http(500)))
        self.assertTrue(retry.is_transient(http(503)))
        self.assertTrue(retry.is_transient(http(429)))
        self.assertTrue(retry.is_transient(http(408)))
        self.assertFalse(retry.is_transient(http(404)))
        self.assertFalse(retry.is_transient(http(403)))
        self.assertTrue(retry.is_transient(ConnectionResetError()))


class RunTest(unittest.TestCase):
    def setUp(self):
        self.sleeps = support.Sleeps()
        self.warnings = []

    def run_with(self, runner, **kwargs):
        return retry.run(['gh', 'api', 'x'], runner=runner, sleep=self.sleeps,
                         warn=self.warnings.append, **kwargs)

    def test_until_success(self):
        runner = support.FakeRunner(support.Completed(1), support.Completed(0))
        self.assertEqual(self.run_with(runner, backoff=Backoff(attempts=4, delay=3)), 0)
        self.assertEqual(self.sleeps, [3])
        self.assertEqual([call[1]['env']['RETRY_ATTEMPT'] for call in runner.calls], ['1', '2'])

    def test_gives_up_with_last_status(self):
        runner = support.FakeRunner(support.Completed(5))
        self.assertEqual(self.run_with(runner, backoff=Backoff(attempts=3, delay=1)), 5)
        self.assertEqual(len(runner.calls), 3)
        self.assertEqual(self.sleeps, [1, 2])
        self.assertIn('failed 3 times', self.warnings[-1])

    def test_retry_on_only_listed_statuses(self):
        runner = support.FakeRunner(support.Completed(75), support.Completed(2))
        self.assertEqual(self.run_with(runner, retry_on={75}, backoff=Backoff(delay=0)), 2)
        self.assertEqual(len(runner.calls), 2)

    def test_timeout_counts_as_124(self):
        runner = support.FakeRunner(subprocess.TimeoutExpired('gh', 1), support.Completed(0))
        self.assertEqual(self.run_with(runner, timeout=1, backoff=Backoff(delay=0)), 0)
        self.assertIn('exit 124', self.warnings[0])
        self.assertEqual(runner.calls[0][1]['timeout'], 1)

    def test_missing_program(self):
        runner = support.FakeRunner(FileNotFoundError('gh'))
        self.assertEqual(self.run_with(runner), 127)
        self.assertEqual(len(runner.calls), 1)

    def test_env_is_passed_with_attempt(self):
        runner = support.FakeRunner(support.Completed(0))
        self.run_with(runner, env={'ONLY': '1'})
        self.assertEqual(runner.calls[0][1]['env'], {'ONLY': '1', 'RETRY_ATTEMPT': '1'})


class MainTest(unittest.TestCase):
    def test_real_process_exit_status(self):
        sleeps = support.Sleeps()
        with support.captured():
            status = retry.main(['--attempts', '3', '--delay', '2', '--', sys.executable, '-c',
                                 'import os, sys; sys.exit(int(os.environ["RETRY_ATTEMPT"]) + 10)'],
                                sleep=sleeps)
        self.assertEqual(status, 13)
        self.assertEqual(sleeps, [2, 4])

    def test_success_on_second_attempt(self):
        with support.captured():
            status = retry.main(['--delay', '0', '--linear', '--', sys.executable, '-c',
                                 'import os, sys; sys.exit(os.environ["RETRY_ATTEMPT"] != "2")'],
                                sleep=support.Sleeps())
        self.assertEqual(status, 0)

    def test_retry_times_env_default(self):
        runner = support.FakeRunner(support.Completed(1))
        with support.environment(RETRY_TIMES='2'), support.captured():
            retry.main(['--delay', '0', 'false'], runner=runner, sleep=support.Sleeps())
        self.assertEqual(len(runner.calls), 2)

    def test_options(self):
        runner = support.FakeRunner(support.Completed(9))
        sleeps = support.Sleeps()
        with support.captured():
            status = retry.main(['--attempts', '4', '--delay', '10', '--max-delay', '15',
                                 '--retry-on', '9,10', '--', 'cmd'], runner=runner, sleep=sleeps)
        self.assertEqual(status, 9)
        self.assertEqual(sleeps, [10, 15, 15])

    def test_needs_a_command(self):
        with support.captured(), self.assertRaises(SystemExit):
            retry.main(['--attempts', '2'])
        with support.captured(), self.assertRaises(SystemExit):
            retry.main(['--attempts', '0', '--', 'x'])
        with support.captured(), self.assertRaises(SystemExit):
            retry.main(['--retry-on', 'a', '--', 'x'])


if __name__ == '__main__':
    unittest.main()
