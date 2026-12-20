import importlib
import subprocess
import sys
import unittest

import support
import zelium_ci
from zelium_ci import cli


class DispatchTest(unittest.TestCase):
    def test_usage(self):
        with support.captured() as (out, _):
            self.assertEqual(cli.main(['--help']), 0)
        for command in cli.COMMANDS:
            self.assertIn(command, out.getvalue())
        with support.captured():
            self.assertEqual(cli.main([]), 2)
        with support.captured() as (_, err):
            self.assertEqual(cli.main(['frobnicate']), 2)
        self.assertIn("unknown command 'frobnicate'", err.getvalue())

    def test_every_command_has_a_main(self):
        for command, (module, _) in cli.COMMANDS.items():
            self.assertTrue(callable(importlib.import_module(f'zelium_ci.{module}').main), command)

    def test_every_command_describes_itself(self):
        for command in cli.COMMANDS:
            with self.subTest(command=command), support.captured() as (out, _):
                try:
                    status = cli.main([command, '--help'])
                except SystemExit as done:  # argparse's --help
                    status = done.code
                self.assertEqual(status, 0)
                self.assertIn('usage:', out.getvalue())

    def test_package_names_every_module(self):
        modules = {module for module, _ in cli.COMMANDS.values()} | {'gha'}
        self.assertEqual(set(zelium_ci.__all__), modules)
        for module in zelium_ci.__all__:
            importlib.import_module(f'zelium_ci.{module}')
            self.assertRegex(zelium_ci.__doc__, rf'\n    {module} ')

    def test_usage_lines_fit(self):
        self.assertTrue(all(len(line) <= 100 for line in cli.usage().splitlines()))

    def test_dispatch(self):
        with support.captured() as (out, _):
            status = cli.main(['slot', 'thinlto', 'linux-x64-official'])
        self.assertEqual((status, out.getvalue()), (0, 'linux-x64-official.thinlto\n'))


class EntryPointTest(unittest.TestCase):
    """The ways a workflow starts it: by directory, as a module, and ci/smoke.py"""

    def run_python(self, *args, cwd=None):
        return subprocess.run([sys.executable, *args], capture_output=True, text=True,
                              cwd=cwd, timeout=60, check=False)

    def test_directory(self):
        done = self.run_python(str(support.CI_DIR / 'zelium_ci'), 'slot', 'build', '--platform',
                               'windows', '--arch', 'x64')
        self.assertEqual((done.returncode, done.stdout), (0, 'win-x64-official\n'), done.stderr)

    def test_module(self):
        done = self.run_python('-m', 'zelium_ci', 'platform', 'linux', cwd=str(support.CI_DIR))
        self.assertEqual(done.returncode, 0, done.stderr)
        self.assertIn('"siso_instance": "default_instance"', done.stdout)

    def test_smoke_script(self):
        done = self.run_python(str(support.CI_DIR / 'smoke.py'), '--help')
        self.assertEqual(done.returncode, 0, done.stderr)
        self.assertIn('--version-flag', done.stdout)
        done = self.run_python(str(support.CI_DIR / 'smoke.py'), '--browser', 'nowhere',
                               '--helium-version', '1', '--chromium-version', '2')
        self.assertEqual(done.returncode, 1)
        self.assertIn('no browser at nowhere', done.stderr)

    def test_retry_exit_status(self):
        done = self.run_python(str(support.CI_DIR / 'zelium_ci'), 'retry', '--attempts', '1',
                               '--', sys.executable, '-c', 'raise SystemExit(7)')
        self.assertEqual(done.returncode, 7, done.stderr)

    def test_gn_args_stdout_has_no_carriage_returns(self):
        with support.temporary_dir() as path:
            flags = path / 'flags.gn'
            flags.write_text('a = 1\nb = "x"\n', encoding='utf-8')
            done = subprocess.run([sys.executable, str(support.CI_DIR / 'zelium_ci'), 'gn-args',
                                   '--platform', 'windows', str(flags)],
                                  capture_output=True, timeout=60, check=False)
        self.assertEqual((done.returncode, done.stdout), (0, b'a=1\nb="x"\n'), done.stderr)


if __name__ == '__main__':
    unittest.main()
