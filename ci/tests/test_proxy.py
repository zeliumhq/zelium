import ipaddress
import json
import os
import shutil
import subprocess
import sys
import tempfile
import textwrap
import time
import unittest
from pathlib import Path

import support
from zelium_ci import proxy
from zelium_ci.retry import Backoff

# A stand-in for reapi-trust-proxy: the commands and the files the CI code sees, steered by the
# JSON file FAKE_PROXY_CONFIG names, and a record of every call in FAKE_PROXY_RECORD.
FAKE_PROXY = textwrap.dedent(r'''
    import hashlib, json, os, re, signal, socket, sys, time

    config_file = os.environ.get('FAKE_PROXY_CONFIG')
    config = json.load(open(config_file)) if config_file else {}
    record = os.environ.get('FAKE_PROXY_RECORD')
    command, args = (sys.argv[1], sys.argv[2:]) if len(sys.argv) > 1 else ('', [])

    def log(*parts):
        print('reapi-trust-proxy:', *parts, file=sys.stderr, flush=True)

    def flags(args):
        values = {}
        i = 0
        while i < len(args):
            name = args[i].lstrip('-')
            if name in ('allow-write', 'allow-private-listen', 'allow-missing'):
                values[name] = True
                i += 1
                continue
            values.setdefault(name, []).append(args[i + 1])
            i += 2
        return values

    def one(values, name, default=None):
        return values.get(name, [default])[-1]

    if record:
        with open(record, 'a') as file:
            file.write(json.dumps({'command': command, 'args': args,
                                   'env': sorted(os.environ)}) + '\n')

    if command in ('-h', ''):
        print('usage')
        sys.exit(0)

    if command in ('pull-manifest', 'pull-file'):
        values = flags(args)
        slot, out = one(values, 'slot'), one(values, 'out')
        pull = config.get('pulls', {}).get(slot, {'result': 'missing'})
        result = pull['result']
        if result == 'security':
            log('SECURITY: rejected corrupt blob from upstream (mismatch #1)')
            sys.exit(1)
        if result == 'fail':
            log('pull: connection refused')
            sys.exit(1)
        if result == 'missing':
            print(f'missing slot={slot}')
            sys.exit(0)
        data = pull['content'].encode()
        open(out, 'wb').write(data)
        print(f'pulled slot={slot} size={len(data)} sha256={hashlib.sha256(data).hexdigest()}')
        sys.exit(0)

    if command == 'inspect':
        values = flags(args)
        slot = one(values, 'expected-slot')
        content = open(one(values, 'in')).read()
        if slot in config.get('inspect_fail', []) or 'unloadable' in content:
            log('inspect: not a manifest')
            sys.exit(1)
        print(f'ok slot={slot}')
        sys.exit(0)

    if command in ('push-manifest', 'push-file'):
        values = flags(args)
        if config.get('push_fail'):
            sys.exit(1)
        data = open(one(values, 'in'), 'rb').read()
        print(f'pushed slot={one(values, "slot")} size={len(data)} '
              f'sha256={hashlib.sha256(data).hexdigest()}')
        sys.exit(0)

    if command == 'stat-file':
        values = flags(args)
        if config.get('stat_fail'):
            log('stat-file: connection refused')
            sys.exit(1)
        digest = config.get('stat', {}).get(one(values, 'slot'))
        print(f'present slot=x size=1 sha256={digest}' if digest else 'missing slot=x')
        sys.exit(0)

    if command == 'stop':
        control = one(flags(args), 'control-file')
        open(control + '.stop', 'w').close()
        for _ in range(200):
            if os.path.exists(control + '.reply'):
                reply = json.load(open(control + '.reply'))
                if reply.get('no_reply'):
                    sys.exit(1)
                print('stats: ' + json.dumps(reply['stats']))
                sys.exit(0 if reply['ok'] else 1)
            time.sleep(0.05)
        log('stop: no reply')
        sys.exit(1)

    if command == 'serve':
        values = flags(args)
        control = one(values, 'control-file')
        attempt = re.search(r'control-([0-9]+)', control)[1]
        settings = dict(config.get('serve', {}))
        settings.update(config.get('attempts', {}).get(attempt, {}))
        if settings.get('refuse_warm') and 'load-ac-slot' in values:
            log('serve: -load-ac-slot: refused')
            sys.exit(1)
        if settings.get('refuse_load') and 'load-ac' in values:
            log('serve: -load-ac: refused')
            sys.exit(1)
        if settings.get('exit'):
            log('serve: failed')
            sys.exit(1)
        stats = {'ac_hits': 1, 'ac_writes': 0, 'cas_mismatch_count': 0}
        stats.update(settings.get('stats', {}))
        for key in settings.get('drop_stats', []):
            stats.pop(key, None)

        def finish(*_):
            save = one(values, 'save-ac')
            if save and not settings.get('no_save'):
                with open(save, 'wb') as f:
                    f.write(settings.get('manifest', 'saved manifest').encode())
            if one(values, 'summary-out'):
                with open(one(values, 'summary-out'), 'a') as f:
                    f.write(f'proxy summary of attempt {attempt}\n')
            if not settings.get('no_final_stats'):
                log('final stats: ' + json.dumps(stats))
            reply = ({'no_reply': True} if settings.get('stop_no_reply')
                     else {'ok': not settings.get('save_failed'), 'stats': stats})
            with open(control + '.reply.tmp', 'w') as f:
                f.write(json.dumps(reply))
            os.replace(control + '.reply.tmp', control + '.reply')
            os._exit(0)

        signal.signal(signal.SIGTERM, finish)
        if settings.get('ignore_term'):
            signal.signal(signal.SIGTERM, signal.SIG_IGN)
        if settings.get('never_ready'):
            while True:
                time.sleep(0.1)
        host = one(values, 'listen').rpartition(':')[0]
        listener = socket.socket()
        listener.bind((host, 0))
        listener.listen(16)
        address = f'{host}:{listener.getsockname()[1]}'
        if settings.get('wrong_address'):
            address = '127.0.0.1:1'
        pid = os.getpid() + (1 if settings.get('wrong_pid') else 0)
        info = {'addr': '127.0.0.1:1', 'token': 't', 'reapi': address, 'pid': pid}
        open(control + '.tmp', 'w').write(json.dumps(info))
        os.replace(control + '.tmp', control)
        log(f'serving REAPI on {address}')
        for line in settings.get('log', []):
            log(line)
        while not os.path.exists(control + '.stop'):
            time.sleep(0.05)
        if settings.get('hang_after_stop'):
            open(control + '.reply', 'w').write(json.dumps({'no_reply': True}))
            while True:
                time.sleep(0.1)
        os.remove(control)
        finish()

    log(f'unknown command {command}')
    sys.exit(2)
''')


class FakeProxy:
    """A fake reapi-trust-proxy in a temporary directory: .command runs it, .configure() steers
    it, .calls() lists what it was asked"""

    def __init__(self, directory):
        self.dir = Path(directory)
        self.script = self.dir / 'fake_proxy.py'
        self.script.write_text(FAKE_PROXY, encoding='utf-8')
        self.config = self.dir / 'fake_proxy.json'
        self.record = self.dir / 'fake_proxy.calls'
        self.configure({})
        self.command = [sys.executable, str(self.script)]

    def configure(self, config):
        self.config.write_text(json.dumps(config), encoding='utf-8')

    def env(self, base=None):
        env = dict(os.environ if base is None else base)
        env.update(FAKE_PROXY_CONFIG=str(self.config), FAKE_PROXY_RECORD=str(self.record))
        return env

    def calls(self, command=None):
        if not self.record.exists():
            return []
        calls = [json.loads(line) for line in self.record.read_text().splitlines()]
        return [call for call in calls if command is None or call['command'] == command]


def quiet(*_args, **_kwargs):
    pass


class Collect(list):
    def __call__(self, message, *_, **__):
        self.append(message)


class BuildProxyTest(unittest.TestCase):
    def setUp(self):
        self.tmp = support.temporary_dir()
        self.path = self.tmp.__enter__()
        self.addCleanup(self.tmp.__exit__, None, None, None)
        self.root = self.path / 'zelium'
        source = self.root / proxy.SOURCE
        source.mkdir(parents=True)
        (source / 'go.mod').write_text('module x\n')
        (source / 'go.sum').write_text('')

    def runner(self, build_status=(0,), smoke=0):
        statuses = list(build_status)
        calls = []

        def run(command, **kwargs):
            calls.append((list(command), kwargs))
            if command[:2] == ['go', 'build']:
                status = statuses.pop(0)
                if status == 0:
                    Path(command[command.index('-o') + 1]).write_bytes(b'binary')
                return support.Completed(status)
            if command[:1] == ['git']:
                return support.Completed(0, 'a' * 40 + '\n')
            return support.Completed(smoke)
        return run, calls

    def test_build_command_and_environment(self):
        run, calls = self.runner()
        environ = {'PATH': '/bin', 'GH_TOKEN': 'secret', 'GOFLAGS': '-mod=mod',
                   'GOPROXY': 'https://evil.example', 'GONOSUMDB': '*', 'GITHUB_OUTPUT': '/o',
                   'ZELIUM_CACHE_CLIENT_KEY': 'key', 'RUNNER_TEMP': str(self.path)}
        built = proxy.build_proxy(self.path / 'out' / 'reapi-trust-proxy', self.root,
                                  environ=environ, runner=run, echo=quiet)
        command, kwargs = calls[0]
        self.assertEqual(command[:2], ['go', 'build'])
        for flag in ('-trimpath', '-buildvcs=false', '-ldflags=-s -w -buildid='):
            self.assertIn(flag, command)
        self.assertEqual(command[-1], '.')
        self.assertEqual(kwargs['cwd'], str(self.root / proxy.SOURCE))
        env = kwargs['env']
        self.assertEqual((env['CGO_ENABLED'], env['GOENV'], env['GOFLAGS'], env['GOWORK']),
                         ('0', 'off', '-mod=readonly', 'off'))
        self.assertEqual(env['GOPROXY'], 'https://proxy.golang.org,direct')
        self.assertEqual(env['GOSUMDB'], 'sum.golang.org')
        for name in ('GH_TOKEN', 'GONOSUMDB', 'GITHUB_OUTPUT', 'ZELIUM_CACHE_CLIENT_KEY'):
            self.assertNotIn(name, env)
        # A Go cache of its own, gone afterwards.
        self.assertTrue(env['GOCACHE'].startswith(str(self.path)))
        self.assertFalse(os.path.exists(os.path.dirname(env['GOCACHE'])))
        # The binary must run on this machine.
        self.assertIn('-h', calls[1][0])
        self.assertEqual(built.sha256, proxy.artifact.file_sha256(built.path))
        self.assertEqual(built.commit, 'a' * 40)
        self.assertEqual(os.path.basename(built.path),
                         'reapi-trust-proxy.exe' if os.name == 'nt' else 'reapi-trust-proxy')

    def test_cross_build_for_windows_is_not_run(self):
        run, calls = self.runner()
        built = proxy.build_proxy(self.path / 'reapi-trust-proxy', self.root, goos='windows',
                                  goarch='arm64', runner=run, echo=quiet, environ={})
        self.assertTrue(built.path.endswith('reapi-trust-proxy.exe'))
        env = calls[0][1]['env']
        self.assertEqual((env['GOOS'], env['GOARCH']), ('windows', 'arm64'))
        self.assertFalse(any('-h' in command for command, _ in calls))

    def test_kept_go_cache(self):
        run, calls = self.runner()
        cache = self.path / 'gocache'
        proxy.build_proxy(self.path / 'p', self.root, cache_dir=cache, runner=run, echo=quiet,
                          environ={})
        self.assertEqual(calls[0][1]['env']['GOMODCACHE'], str(cache / 'mod'))

    def test_retries_then_fails(self):
        run, calls = self.runner(build_status=(1, 0))
        sleeps = support.Sleeps()
        warnings = Collect()
        proxy.build_proxy(self.path / 'p', self.root, runner=run, echo=quiet, environ={},
                          sleep=sleeps, warn=warnings, backoff=Backoff(attempts=3, delay=2))
        self.assertEqual(sleeps, [2])
        self.assertEqual(len(warnings), 1)
        run, _ = self.runner(build_status=(1, 1, 1))
        with self.assertRaisesRegex(proxy.ProxyError, 'failed'):
            proxy.build_proxy(self.path / 'p', self.root, runner=run, echo=quiet, environ={},
                              sleep=support.Sleeps(), warn=quiet)
        self.assertFalse(os.path.exists(self.path / 'p'))

    def test_binary_that_does_not_run(self):
        run, _ = self.runner(smoke=2)
        with self.assertRaisesRegex(proxy.ProxyError, 'exited 2'):
            proxy.build_proxy(self.path / 'p', self.root, runner=run, echo=quiet, environ={})

    def test_no_module(self):
        with self.assertRaisesRegex(proxy.ProxyError, 'go.mod'):
            proxy.build_proxy(self.path / 'p', self.path / 'elsewhere', echo=quiet)

    def test_binary_path(self):
        self.assertEqual(proxy.binary_path('a/p', 'windows'), 'a/p.exe')
        self.assertEqual(proxy.binary_path('a/p.EXE', 'windows'), 'a/p.EXE')
        self.assertEqual(proxy.binary_path('a/p', 'linux'), 'a/p')


class StatsTest(unittest.TestCase):
    def test_mismatch_count_takes_only_counts(self):
        for value, expected in ((0, 0), (3, 3), (None, None), (-1, None), (1.0, None),
                                (True, None), (False, None), ('0', None), ([], None)):
            self.assertEqual(proxy.mismatch_count({'cas_mismatch_count': value}), expected, value)
        self.assertIsNone(proxy.mismatch_count({}))
        self.assertIsNone(proxy.mismatch_count(None))
        self.assertIsNone(proxy.mismatch_count([0]))

    def test_reply_stats(self):
        self.assertEqual(proxy.reply_stats('noise\nstats: {"a": 1}\nstats: {"a": 2}\n'),
                         {'a': 2})
        for text in ('', 'stats: [1]', 'stats: {broken', 'stats {"a": 1}', None):
            self.assertIsNone(proxy.reply_stats(text), text)

    def test_final_stats_is_the_last_line_of_one_log(self):
        with support.temporary_dir() as path:
            log = path / 'serve-2.log'
            log.write_text('x final stats: {"cas_mismatch_count": 4}\n'
                           'reapi-trust-proxy: final stats: {"cas_mismatch_count": 0}\n')
            self.assertEqual(proxy.final_stats(log), {'cas_mismatch_count': 0})
            (path / 'serve-3.log').write_text('serving\n')
            self.assertIsNone(proxy.final_stats(path / 'serve-3.log'))
            self.assertIsNone(proxy.final_stats(path / 'missing.log'))

    def test_security_lines_of_every_log(self):
        with support.temporary_dir() as path:
            (path / 'serve-1.log').write_text('a\nreapi-trust-proxy: SECURITY: one\n')
            (path / 'serve-2.log').write_text('b\n')
            (path / 'pull.log').write_text('SECURITY: two\nSECURITY: three\n')
            (path / 'other.log').write_text('SECURITY: not a proxy log\n')
            self.assertEqual(len(proxy.security_lines(path)), 3)
            self.assertEqual(len(proxy.security_lines(path, pull=False)), 1)
            self.assertEqual(len(proxy.security_lines(path, serve=False)), 2)
            self.assertEqual(proxy.security_lines(path / 'none'), [])

    def test_child_environment(self):
        self.assertEqual(proxy.child_environment('127.0.0.1:5', 'write',
                                                 address_env=('SISO_REAPI_ADDRESS',),
                                                 mode_env=('ZELIUM_REMOTE_CACHE',)),
                         {'ZELIUM_REAPI_ADDRESS': '127.0.0.1:5',
                          'SISO_REAPI_ADDRESS': '127.0.0.1:5',
                          'ZELIUM_REAPI_MODE': 'write', 'ZELIUM_REMOTE_CACHE': 'write'})
        self.assertEqual(proxy.child_environment('', 'write'),
                         {'ZELIUM_REAPI_ADDRESS': '', 'ZELIUM_REAPI_MODE': 'off'})


class SessionTest(unittest.TestCase):
    def setUp(self):
        self.tmp = support.temporary_dir()
        self.path = self.tmp.__enter__()
        self.addCleanup(self.tmp.__exit__, None, None, None)
        self.fake = FakeProxy(self.path)
        self.state = self.path / 'state'
        self.state.mkdir()
        self.warnings = Collect()

    def session(self, **kwargs):
        session = proxy.ProxySession(self.fake.command, self.state, env=self.fake.env(),
                                     echo=quiet, warn=self.warnings, **kwargs)
        self.addCleanup(session.abandon)
        return session

    def test_serves_and_stops(self):
        self.fake.configure({'serve': {'stats': {'ac_writes': 2}}})
        session = self.session()
        self.assertTrue(session.start(['-expected-slot', 's'], save_ac=True))
        self.assertTrue(session.address.startswith('127.0.0.1:'))
        serve = self.fake.calls('serve')[0]['args']
        self.assertIn('-save-ac', serve)
        self.assertEqual(serve[serve.index('-listen') + 1], '127.0.0.1:0')
        self.assertIn(str(self.state / 'control-1.json'), serve)
        result = session.stop()
        self.assertEqual((result.attempt, result.saved, result.replied, result.mismatches,
                          result.ac_writes), (1, True, True, 0, 2))
        self.assertEqual(Path(result.manifest).read_text(), 'saved manifest')
        self.assertIn('attempt 1', Path(result.summary).read_text())
        self.assertFalse(session.running())

    def test_the_proxy_gets_no_secrets(self):
        env = self.fake.env({**os.environ, 'GH_TOKEN': 't', 'ZELIUM_CACHE_CLIENT_KEY': 'k',
                             'GITHUB_OUTPUT': '/o'})
        session = proxy.ProxySession(self.fake.command, self.state,
                                     environ=env, echo=quiet, warn=quiet)
        self.addCleanup(session.abandon)
        self.assertTrue(session.start())
        session.stop()
        names = self.fake.calls('serve')[0]['env']
        for name in ('GH_TOKEN', 'ZELIUM_CACHE_CLIENT_KEY', 'GITHUB_OUTPUT'):
            self.assertNotIn(name, names)

    def test_each_attempt_has_its_own_files(self):
        self.fake.configure({'attempts': {'1': {'exit': True}}})
        session = self.session()
        self.assertFalse(session.start())
        self.assertTrue(session.start())
        self.assertEqual(session.attempt, 2)
        session.stop()
        self.assertIn('serve: failed', (self.state / 'serve-1.log').read_text())
        self.assertNotIn('serve: failed', (self.state / 'serve-2.log').read_text())

    def test_a_control_file_of_another_process_is_refused(self):
        self.fake.configure({'serve': {'wrong_pid': True}})
        session = self.session()
        self.assertFalse(session.start())
        self.assertIn('names process', self.warnings[-1])

    def test_an_address_that_takes_no_connections_is_refused(self):
        self.fake.configure({'serve': {'wrong_address': True}})
        session = self.session()
        self.assertFalse(session.start())

    def test_a_private_address_is_not_loopback(self):
        with self.assertRaises(proxy.siso.SisoError):
            proxy.ProxySession(self.fake.command, self.state, listen_host='8.8.8.8',
                               address_kind='private')
        with self.assertRaises(proxy.siso.SisoError):
            # Docker's bridge gateway: private, not loopback.
            gateway = ipaddress.IPv4Network((172 << 24 | 17 << 16, 16))[1]
            proxy.ProxySession(self.fake.command, self.state, listen_host=str(gateway))

    @unittest.skipIf(os.name == 'nt', 'the fake proxy saves on SIGTERM, which Windows lacks')
    def test_a_stalled_start_is_stopped_before_the_next(self):
        self.fake.configure({'attempts': {'1': {'never_ready': True}}})
        session = self.session(ready_timeout=1)
        self.assertFalse(session.start())
        stalled = session.process
        self.assertIsNone(stalled)
        self.assertIn('did not serve within', self.warnings[-1])
        self.assertTrue(session.start())
        session.stop()

    @unittest.skipIf(os.name == 'nt', 'the fake proxy saves on SIGTERM, which Windows lacks')
    def test_counters_never_come_from_an_earlier_attempt(self):
        # Attempt 1 stalls and logs final stats when it is stopped; attempt 2 serves, answers no
        # stop, and dies without counters: there are none.
        self.fake.configure({'attempts': {'1': {'never_ready': True},
                                          '2': {'hang_after_stop': True, 'ignore_term': True}}})
        session = self.session(ready_timeout=1, exit_timeout=1, stop_timeout=2)
        self.assertFalse(session.start())
        self.assertTrue(session.start())
        result = session.stop()
        self.assertIn('final stats', (self.state / 'serve-1.log').read_text())
        self.assertEqual(result.attempt, 2)
        self.assertIsNone(result.stats)
        self.assertIsNone(result.mismatches)
        self.assertFalse(result.saved)

    @unittest.skipIf(os.name == 'nt', 'the fake proxy saves on SIGTERM, which Windows lacks')
    def test_without_a_reply_the_counters_come_from_its_own_log(self):
        self.fake.configure({'serve': {'stop_no_reply': True, 'stats': {'ac_writes': 1}}})
        session = self.session()
        self.assertTrue(session.start(save_ac=True))
        result = session.stop()
        self.assertEqual((result.replied, result.saved, result.mismatches), (False, False, 0))
        self.assertEqual(result.ac_writes, 1)

    def test_stop_without_a_proxy(self):
        result = self.session().stop()
        self.assertEqual((result.attempt, result.stats, result.saved), (0, None, False))


class RunUntrustedTest(unittest.TestCase):
    def test_environment_and_workflow_commands(self):
        script = ('import os, sys; print(sorted(k for k in os.environ if k.startswith(("GITHUB_",'
                  ' "GH_", "ZELIUM_", "ACTIONS_")))); sys.exit(3)')
        base_env = {k: v for k, v in os.environ.items()
                    if not k.startswith(('GITHUB_', 'GH_', 'ZELIUM_', 'ACTIONS_'))}
        environ = {**base_env, 'GITHUB_OUTPUT': '/o', 'GITHUB_ENV': '/e', 'GH_TOKEN': 't',
                   'ACTIONS_RUNTIME_TOKEN': 'r', 'ZELIUM_CACHE_ENDPOINT': 'grpcs://h:1',
                   'GITHUB_SHA': 'abc'}
        done = subprocess.run(
            [sys.executable, '-c',
             'import sys, json; sys.path.insert(0, sys.argv[1]);'
             'from zelium_ci import proxy;'
             'env = json.loads(sys.argv[2]);'
             'sys.exit(proxy.run_untrusted([sys.executable, "-c", sys.argv[3]], '
             'env={"ZELIUM_REAPI_ADDRESS": "127.0.0.1:9"}, environ=env))',
             str(support.CI_DIR), json.dumps(environ), script],
            capture_output=True, text=True, timeout=60, check=False)
        self.assertEqual(done.returncode, 3, done.stderr)
        lines = done.stdout.splitlines()
        self.assertTrue(lines[0].startswith('::stop-commands::'))
        token = lines[0].split('::')[2]
        self.assertEqual(lines[-1], f'::{token}::')
        self.assertEqual(lines[1], "['GITHUB_SHA', 'ZELIUM_REAPI_ADDRESS']")

    @unittest.skipIf(os.name == 'nt', 'process groups are POSIX')
    def test_stragglers_are_killed(self):
        with support.temporary_dir() as path:
            pid_file = path / 'pid'
            script = ('import subprocess, sys; p = subprocess.Popen([sys.executable, "-c", '
                      '"import time; time.sleep(60)"]); open(sys.argv[1], "w").write(str(p.pid))')
            status = proxy.run_untrusted([sys.executable, '-c', script, str(pid_file)],
                                         stop_commands=False)
            self.assertEqual(status, 0)
            pid = int(pid_file.read_text())
            deadline = time.monotonic() + 10
            while time.monotonic() < deadline:
                try:
                    os.kill(pid, 0)
                except ProcessLookupError:
                    break
                # A zombie until init reaps it: dead as far as the build goes.
                try:
                    with open(f'/proc/{pid}/stat') as file:
                        if file.read().split()[2] == 'Z':
                            break
                except OSError:
                    break
                time.sleep(0.1)
            else:
                self.fail('the build left a process behind')


class ServeAndRunTest(unittest.TestCase):
    def test_falls_back_and_runs_without_the_proxy(self):
        with support.temporary_dir() as path:
            fake = FakeProxy(path)
            fake.configure({'serve': {'exit': True}})
            state = path / 'state'
            state.mkdir()
            session = proxy.ProxySession(fake.command, state, env=fake.env(), echo=quiet,
                                         warn=quiet)
            seen = {}

            def run(command, env, cwd):
                seen.update(env)
                return 5

            served = proxy.serve_and_run(session, [['-a'], ['-b']], ['build'], mode='write',
                                         run=run, before_run=lambda index: seen.update(
                                             served=index))
            self.assertEqual((served.served, served.status, served.stop), (None, 5, None))
            self.assertEqual(seen['ZELIUM_REAPI_MODE'], 'off')
            self.assertIsNone(seen['served'])
            self.assertEqual(len(fake.calls('serve')), 2)


@unittest.skipUnless(os.environ.get('ZELIUM_CI_REAL_PROXY') == '1'
                     and shutil.which('go') and shutil.which('openssl'),
                     'set ZELIUM_CI_REAL_PROXY=1, with go and openssl, to build and run the '
                     'real proxy')
class RealProxyTest(unittest.TestCase):
    """reapi-trust-proxy itself, built from this checkout, against a server that is not there"""

    def test_build_serve_stop(self):
        with tempfile.TemporaryDirectory(prefix='zelium-ci-test-') as name:
            path = Path(name)
            built = proxy.build_proxy(path / 'bin' / 'reapi-trust-proxy', echo=quiet)
            pki = path / 'pki'
            pki.mkdir()
            openssl = ['openssl', 'req', '-x509', '-newkey', 'ec', '-pkeyopt',
                       'ec_paramgen_curve:P-256', '-nodes', '-days', '1', '-subj', '/CN=test']
            subprocess.run(openssl + ['-keyout', str(pki / 'client.key'), '-out',
                                      str(pki / 'client.crt')], check=True, capture_output=True)
            shutil.copy(pki / 'client.crt', pki / 'ca.crt')
            state = path / 'state'
            state.mkdir()
            session = proxy.ProxySession(built.path, state, echo=quiet, warn=quiet)
            self.addCleanup(session.abandon)
            upstream = ['-upstream', 'grpcs://127.0.0.1:1', '-upstream-ca', str(pki / 'ca.crt'),
                        '-upstream-cert', str(pki / 'client.crt'), '-upstream-key',
                        str(pki / 'client.key')]
            self.assertTrue(session.start(['-expected-slot', 'linux-x64-official', '-allow-write',
                                           *upstream], save_ac=True))
            result = session.stop()
            self.assertEqual((result.saved, result.replied, result.mismatches, result.ac_writes),
                             (True, True, 0, 0))
            self.assertTrue(os.path.getsize(result.manifest) > 0)
            self.assertEqual(proxy.final_stats(result.log), result.stats)
            # Without the server, a pull fails and logs no SECURITY: line.
            done = subprocess.run([built.path, 'pull-manifest', '-slot', 'linux-x64-official',
                                   '-out', str(state / 'ac.zst'), '-allow-missing', '-timeout',
                                   '5s', *upstream], capture_output=True, text=True, check=False)
            self.assertNotEqual(done.returncode, 0)
            self.assertNotIn('SECURITY:', done.stderr)


class CommandTest(unittest.TestCase):
    def test_scan(self):
        with support.temporary_dir() as path:
            with support.captured() as (out, _):
                self.assertEqual(proxy.main(['scan', str(path)]), 0)
            (path / 'serve-1.log').write_text('SECURITY: x\n')
            with support.captured() as (out, err), support.environment(GITHUB_ACTIONS=None):
                self.assertEqual(proxy.main(['scan', str(path)]), 1)
            self.assertIn('1 SECURITY: line', out.getvalue())

    def test_build_writes_outputs(self):
        with support.temporary_dir() as path:
            root = path / 'zelium'
            (root / proxy.SOURCE).mkdir(parents=True)
            (root / proxy.SOURCE / 'go.mod').write_text('module x\n')
            (root / proxy.SOURCE / 'go.sum').write_text('')

            def run(command, **_):
                if command[:2] == ['go', 'build']:
                    Path(command[command.index('-o') + 1]).write_bytes(b'bin')
                return support.Completed(0, '')

            output = path / 'out'
            with support.captured() as (out, _), support.environment(GITHUB_OUTPUT=str(output)):
                status = proxy.main(['build', '--out', str(path / 'p'), '--zelium-root',
                                     str(root), '--output', 'sha', '--path-output', 'bin'],
                                    runner=run)
            self.assertEqual(status, 0)
            digest = out.getvalue().strip()
            text = output.read_text()
            self.assertIn(f'sha={digest}\n', text)
            self.assertIn('bin=', text)


if __name__ == '__main__':
    unittest.main()
