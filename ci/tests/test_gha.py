import io
import re
import unittest

import support
from zelium_ci import gha


def parse_file_command(text):
    """Reads a GITHUB_OUTPUT or GITHUB_ENV file as the runner does: {name: value}"""
    values = {}
    lines = re.split(r'\r\n|\r|\n', text)
    i = 0
    while i < len(lines):
        line = lines[i]
        i += 1
        if not line:
            continue
        equals, heredoc = line.find('='), line.find('<<')
        if equals >= 0 and (heredoc < 0 or equals < heredoc):
            values[line[:equals]] = line[equals + 1:]
            continue
        name, delimiter = line[:heredoc], line[heredoc + 2:]
        body = []
        while lines[i] != delimiter:
            body.append(lines[i])
            i += 1
        i += 1
        values[name] = '\n'.join(body)
    return values


class FileCommandTest(unittest.TestCase):
    def setUp(self):
        self.dir = support.temporary_dir()
        self.path = self.dir.__enter__()
        self.addCleanup(self.dir.__exit__, None, None, None)
        self.env = {var: str(self.path / var) for var in gha.FILE_COMMAND_VARS}

    def read(self, var):
        return (self.path / var).read_text(encoding='utf-8')

    def test_single_line_output(self):
        self.assertTrue(gha.set_output('verdict', 'verified', self.env))
        self.assertEqual(self.read('GITHUB_OUTPUT'), 'verdict=verified\n')

    def test_value_cannot_add_a_second_output(self):
        for value in ('x\nmode=write', 'x\rmode=write', 'x\r\nmode=write'):
            (self.path / 'GITHUB_OUTPUT').unlink(missing_ok=True)
            gha.set_output('note', value, self.env)
            parsed = parse_file_command(self.read('GITHUB_OUTPUT'))
            self.assertEqual(list(parsed), ['note'], value)
            self.assertNotIn('mode', parsed)

    def test_multiline_round_trip(self):
        value = 'line one\nline two\nname<<EOF\nEOF'
        gha.set_output('body', value, self.env)
        gha.set_output('after', '1', self.env)
        parsed = parse_file_command(self.read('GITHUB_OUTPUT'))
        self.assertEqual(parsed, {'body': value, 'after': '1'})

    def test_value_with_heredoc_marker_on_one_line(self):
        gha.set_output('weird', 'a<<b=c', self.env)
        self.assertEqual(parse_file_command(self.read('GITHUB_OUTPUT')), {'weird': 'a<<b=c'})

    def test_delimiter_never_in_value(self):
        text = gha._assignment('x', 'a\nb')
        delimiter = text.splitlines()[0].split('<<', 1)[1]
        self.assertTrue(delimiter.startswith('ghadelimiter_'))
        self.assertNotIn(delimiter, 'a\nb')

    def test_names_are_checked(self):
        for name in ('', 'a=b', 'a<<b', 'a\nb', '1abc', 'a b'):
            with self.assertRaises(ValueError, msg=name):
                gha.set_output(name, 'v', self.env)
        with self.assertRaises(ValueError):
            gha.set_env('A-B', 'v', self.env)
        self.assertTrue(gha.set_output('repro-slot', 'v', self.env))

    def test_env_and_path_and_summary(self):
        gha.set_env('ZELIUM_MODE', 'read', self.env)
        gha.add_path('/opt/tools', self.env)
        gha.summary('## Cache', self.env)
        gha.summary('done\n', self.env)
        self.assertEqual(parse_file_command(self.read('GITHUB_ENV')), {'ZELIUM_MODE': 'read'})
        self.assertEqual(self.read('GITHUB_PATH'), '/opt/tools\n')
        self.assertEqual(self.read('GITHUB_STEP_SUMMARY'), '## Cache\ndone\n')
        for bad in ('', 'a\nb', 'a\rb'):
            with self.assertRaises(ValueError):
                gha.add_path(bad, self.env)

    def test_outside_actions_nothing_is_written(self):
        self.assertFalse(gha.set_output('a', 'b', {}))
        self.assertFalse(gha.set_env('A', 'b', {}))
        self.assertFalse(gha.add_path('/x', {}))
        self.assertFalse(gha.summary('x', {}))


class WorkflowCommandTest(unittest.TestCase):
    def test_escaping(self):
        self.assertEqual(gha.escape_data('50%\r\nnext'), '50%25%0D%0Anext')
        self.assertEqual(gha.escape_property('a:b,c%'), 'a%3Ab%2Cc%25')
        self.assertEqual(gha.command('warning', 'x\ny', title='t:1', file=None),
                         '::warning title=t%3A1::x%0Ay')
        self.assertEqual(gha.command('error', 'boom'), '::error::boom')

    def test_message_cannot_start_another_command(self):
        out = io.StringIO()
        gha.warning('bad\n::add-mask::x', environ={'GITHUB_ACTIONS': 'true'}, out=out)
        self.assertEqual(out.getvalue().count('\n'), 1)
        self.assertEqual(out.getvalue(), '::warning::bad%0A::add-mask::x\n')

    def test_annotations_outside_actions(self):
        out = io.StringIO()
        gha.warning('careful', environ={}, out=out)
        gha.error('broken', file='a.py', line=3, environ={}, out=out)
        self.assertEqual(out.getvalue(), 'warning: careful\nerror: a.py:3: broken\n')

    def test_annotations_in_actions(self):
        out = io.StringIO()
        gha.notice('hi', title='T', environ={'GITHUB_ACTIONS': 'true'}, out=out)
        self.assertEqual(out.getvalue(), '::notice title=T::hi\n')

    def test_mask_every_line(self):
        out = io.StringIO()
        gha.mask('first\n\nsecond%\n', out=out)
        self.assertEqual(out.getvalue(), '::add-mask::first\n::add-mask::second%25\n')

    def test_stop_commands(self):
        out = io.StringIO()
        with gha.stop_commands(out=out) as token:
            out.write('::error::from the build\n')
        lines = out.getvalue().splitlines()
        self.assertRegex(token, r'^[0-9a-f]{32}$')
        self.assertEqual(lines, [f'::stop-commands::{token}', '::error::from the build', '',
                                 f'::{token}::'])

    def test_stop_commands_resume_on_a_line_of_its_own(self):
        # A child whose output ends without a newline must not glue its last line to the token.
        out = io.StringIO()
        with gha.stop_commands(out=out) as token:
            out.write('no newline at the end')
        lines = out.getvalue().splitlines()
        self.assertEqual(lines[-2:], ['no newline at the end', f'::{token}::'])

    def test_stop_commands_resumes_after_an_error(self):
        out = io.StringIO()
        with self.assertRaises(RuntimeError):
            with gha.stop_commands(out=out) as token:
                raise RuntimeError
        self.assertEqual(out.getvalue().splitlines()[-1], f'::{token}::')

    def test_in_actions(self):
        self.assertTrue(gha.in_actions({'GITHUB_ACTIONS': 'true'}))
        self.assertFalse(gha.in_actions({'GITHUB_ACTIONS': 'false'}))
        self.assertFalse(gha.in_actions({}))


class UntrustedEnvTest(unittest.TestCase):
    ENV = {
        'PATH': '/usr/bin', 'HOME': '/home/runner', 'GITHUB_ACTIONS': 'true',
        'GITHUB_REPOSITORY': 'zeliumhq/zelium', 'GITHUB_WORKSPACE': '/w',
        'GITHUB_OUTPUT': '/t/out', 'GITHUB_ENV': '/t/env', 'GITHUB_PATH': '/t/path',
        'GITHUB_STATE': '/t/state', 'GITHUB_STEP_SUMMARY': '/t/summary',
        'GH_TOKEN': 'x', 'GITHUB_TOKEN': 'y', 'ACTIONS_RUNTIME_TOKEN': 'z',
        'ACTIONS_ID_TOKEN_REQUEST_TOKEN': 'z', 'ACTIONS_ID_TOKEN_REQUEST_URL': 'https://t',
        'ACTIONS_RESULTS_URL': 'https://r', 'ZELIUM_CACHE_CLIENT_KEY': 'k',
        'ZELIUM_CACHE_ENDPOINT': 'grpcs://h', 'RUNNER_TEMP': '/t',
    }

    def test_strips_file_commands_and_tokens(self):
        env = gha.untrusted_env(self.ENV)
        self.assertEqual(sorted(env), ['GITHUB_ACTIONS', 'GITHUB_REPOSITORY', 'GITHUB_WORKSPACE',
                                       'HOME', 'PATH', 'RUNNER_TEMP'])
        for var in gha.FILE_COMMAND_VARS:
            self.assertNotIn(var, env)

    def test_case_insensitive_like_windows(self):
        env = gha.untrusted_env({'Path': 'C:\\x', 'github_output': 'o', 'Gh_Token': 't',
                                 'actions_runtime_token': 'r', 'GitHub_Env': 'e'})
        self.assertEqual(env, {'Path': 'C:\\x'})

    def test_drop_and_keep(self):
        env = gha.untrusted_env(self.ENV, drop=('home',), keep=('GITHUB_STEP_SUMMARY',))
        self.assertNotIn('HOME', env)
        self.assertEqual(env['GITHUB_STEP_SUMMARY'], '/t/summary')
        self.assertNotIn('GITHUB_OUTPUT', env)

    def test_does_not_change_its_input(self):
        before = dict(self.ENV)
        gha.untrusted_env(self.ENV)
        self.assertEqual(self.ENV, before)

    def test_default_is_this_process(self):
        with support.environment(GITHUB_OUTPUT='/tmp/x', ZELIUM_TEST_KEEP='1'):
            env = gha.untrusted_env()
        self.assertNotIn('GITHUB_OUTPUT', env)
        self.assertEqual(env.get('ZELIUM_TEST_KEEP'), '1')


if __name__ == '__main__':
    unittest.main()
