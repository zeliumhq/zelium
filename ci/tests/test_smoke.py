import json
import os
import plistlib
import socket
import stat
import struct
import sys
import threading
import unittest
import urllib.error
import urllib.request

import support
from zelium_ci import smoke

FAKE_BROWSER = support.CI_DIR / 'tests' / 'fake_browser.py'
VERSIONS = ['--helium-version', '0.23.3.1', '--chromium-version', '159.0.8154.58']


class ArgumentsTest(unittest.TestCase):
    """The flags and defaults of the two copies it replaces"""

    def parse(self, argv):
        seen = []

        def run_once(args, work, env):
            seen.append((args, work, env))

        original = smoke.run_once
        smoke.run_once = run_once
        try:
            with support.captured():
                status = smoke.main(argv)
        finally:
            smoke.run_once = original
        return status, seen

    def test_defaults(self):
        status, seen = self.parse(['--browser', sys.executable, *VERSIONS])
        self.assertEqual(status, 0)
        args = seen[0][0]
        self.assertEqual(vars(args), {
            'browser': os.path.abspath(sys.executable), 'helium_version': '0.23.3.1',
            'chromium_version': '159.0.8154.58', 'product': 'Zelium', 'version_product': None,
            'version_flag': False, 'alive': 30, 'attempts': 2, 'no_sandbox': False,
            'extra_arg': [], 'work_dir': None, 'app': None, 'dmg': None})

    def test_every_flag(self):
        with support.temporary_dir() as work:
            status, seen = self.parse([
                '--browser', sys.executable, *VERSIONS, '--product', 'Zelium Dev',
                '--version-product', 'zelium', '--alive', '2.5', '--attempts', '3',
                '--no-sandbox', '--extra-arg=--a', '--extra-arg', 'b', '--work-dir', str(work)])
            self.assertEqual(status, 0)
            args, path, _ = seen[0]
            self.assertEqual((args.product, args.version_product, args.alive, args.attempts,
                              args.no_sandbox, args.extra_arg),
                             ('Zelium Dev', 'zelium', 2.5, 3, True, ['--a', 'b']))
            self.assertTrue(path.startswith(str(work)))

    def test_required(self):
        for argv in ([], ['--browser', 'x'], ['--browser', 'x', '--helium-version', '1'],
                     ['--browser', 'x', '--app', 'y', *VERSIONS],
                     ['--app', 'y', '--dmg', 'z', *VERSIONS], VERSIONS):
            with support.captured(), self.assertRaises(SystemExit) as raised:
                smoke.main(argv)
            self.assertEqual(raised.exception.code, 2)

    def test_missing_browser(self):
        with support.captured() as (_, err):
            status = smoke.main(['--browser', 'no-such-browser-here', *VERSIONS])
        self.assertEqual(status, 1)
        self.assertIn('error: no browser at no-such-browser-here', err.getvalue())
        for flag, what in (('--app', 'app bundle'), ('--dmg', 'disk image')):
            with support.captured() as (_, err):
                status = smoke.main([flag, 'no-such-thing-here', *VERSIONS])
            self.assertEqual(status, 1)
            self.assertIn(f'error: no {what} at no-such-thing-here', err.getvalue())

    def test_environment_of_the_browser(self):
        with support.environment(GITHUB_OUTPUT='/x/out', GH_TOKEN='t', ZELIUM_SMOKE_SEEN='1'):
            _, seen = self.parse(['--browser', sys.executable, *VERSIONS])
        env = seen[0][2]
        self.assertNotIn('GITHUB_OUTPUT', env)
        self.assertNotIn('GH_TOKEN', env)
        self.assertEqual(env['ZELIUM_SMOKE_SEEN'], '1')
        self.assertEqual(env['TMPDIR'], env['TEMP'])
        self.assertEqual(env['TMP'], env['TEMP'])


class AttemptsTest(unittest.TestCase):
    def run_with(self, failures, *extra):
        calls = []

        def run_once(args, work, env):
            calls.append(work)
            if failures:
                raise failures.pop(0)

        original = smoke.run_once
        smoke.run_once = run_once
        try:
            with support.captured() as (out, _):
                status = smoke.main(['--browser', sys.executable, *VERSIONS, *extra])
        finally:
            smoke.run_once = original
        return status, len(calls), out.getvalue()

    def test_a_retryable_failure_gets_a_second_launch(self):
        status, calls, out = self.run_with([smoke.SmokeError('no DevTools endpoint')])
        self.assertEqual((status, calls), (0, 2))
        self.assertIn('::error::smoke test, attempt 1 of 2: no DevTools endpoint', out)
        self.assertIn('passed in', out)

    def test_a_crash_is_never_retried(self):
        status, calls, _ = self.run_with([smoke.SmokeError('a target crashed', retry=False)])
        self.assertEqual((status, calls), (1, 1))

    def test_attempts_run_out(self):
        status, calls, out = self.run_with([smoke.SmokeError('x'), smoke.SmokeError('y')])
        self.assertEqual((status, calls), (1, 2))
        self.assertIn('attempt 2 of 2: y', out)
        status, calls, _ = self.run_with([smoke.SmokeError('x')], '--attempts', '1')
        self.assertEqual((status, calls), (1, 1))

    def test_fresh_profile_each_attempt(self):
        seen = []

        def run_once(args, work, env):
            seen.append(work)
            if len(seen) == 1:
                raise smoke.SmokeError('slow start')

        original = smoke.run_once
        smoke.run_once = run_once
        try:
            with support.captured():
                smoke.main(['--browser', sys.executable, *VERSIONS])
        finally:
            smoke.run_once = original
        self.assertEqual(len(set(seen)), 2)
        self.assertIn('attempt-1-', os.path.basename(seen[0]))
        self.assertIn('attempt-2-', os.path.basename(seen[1]))
        self.assertFalse(os.path.exists(seen[0]))


class WebSocketTest(unittest.TestCase):
    """DevTools' frames, against the other end of a socket pair"""

    def setUp(self):
        self.client_sock, self.server = socket.socketpair()
        self.addCleanup(self.client_sock.close)
        self.addCleanup(self.server.close)
        self.client = object.__new__(smoke.DevTools)
        self.client.sock, self.client.buffer, self.client.next_id = self.client_sock, b'', 0
        self.client.events = []
        self.server.settimeout(5)
        self.client_sock.settimeout(5)

    def send(self, payload, opcode=0x1, fin=True):
        header = bytes([(0x80 if fin else 0) | opcode])
        if len(payload) < 126:
            header += bytes([len(payload)])
        elif len(payload) < 1 << 16:
            header += bytes([126]) + struct.pack('>H', len(payload))
        else:
            header += bytes([127]) + struct.pack('>Q', len(payload))
        self.server.sendall(header + payload)

    def receive(self):
        """One frame the client sent: (opcode, unmasked payload)"""
        def read(count):
            data = b''
            while len(data) < count:
                data += self.server.recv(count - len(data))
            return data
        first, second = read(2)
        self.assertTrue(second & 0x80, 'a client frame must be masked')
        length = second & 0x7f
        if length == 126:
            length = struct.unpack('>H', read(2))[0]
        elif length == 127:
            length = struct.unpack('>Q', read(8))[0]
        mask = read(4)
        return first & 0x0f, bytes(b ^ mask[i % 4] for i, b in enumerate(read(length)))

    def in_thread(self, function, *args):
        """Writes from another thread, so that a frame bigger than the socket's buffers can't
        block the test"""
        thread = threading.Thread(target=function, args=args, daemon=True)
        thread.start()
        self.addCleanup(thread.join, 10)
        return thread

    def test_masked_frames_of_every_length(self):
        for size in (5, 125, 126, 300, 70000):
            payload = bytes(range(256)) * (size // 256) + bytes(size % 256)
            writer = self.in_thread(self.client._send_frame, 0x1, payload)
            self.assertEqual(self.receive(), (0x1, payload), size)
            writer.join(10)

    def test_messages_of_every_length(self):
        for size in (10, 200, 70000):
            message = {'id': 1, 'result': {'x': 'y' * size}}
            writer = self.in_thread(self.send, json.dumps(message).encode())
            self.assertEqual(self.client._message(), message)
            writer.join(10)

    def test_fragments_and_pings(self):
        self.send(b'{"id": 1, ', fin=False)
        self.send(b'ping-data', opcode=0x9)
        self.send(b'"result": {}}', opcode=0x0)
        self.assertEqual(self.client._message(), {'id': 1, 'result': {}})
        self.assertEqual(self.receive(), (0xA, b'ping-data'))

    def test_call_keeps_events_and_matches_ids(self):
        self.send(json.dumps({'method': 'Target.targetCrashed', 'params': {}}).encode())
        self.send(json.dumps({'id': 99, 'result': {}}).encode())
        self.send(json.dumps({'id': 1, 'result': {'product': 'Chrome/1'}}).encode())
        self.assertEqual(self.client.call('Browser.getVersion'), {'product': 'Chrome/1'})
        opcode, payload = self.receive()
        self.assertEqual(json.loads(payload),
                         {'id': 1, 'method': 'Browser.getVersion', 'params': {}})
        self.assertEqual(len(self.client.crashes()), 1)

    def test_call_errors(self):
        self.send(json.dumps({'id': 1, 'error': {'message': 'nope'}}).encode())
        with self.assertRaises(smoke.ProtocolError):
            self.client.call('Runtime.evaluate', session='S1')
        self.assertEqual(json.loads(self.receive()[1])['sessionId'], 'S1')
        self.send(b'', opcode=0x8)
        with self.assertRaisesRegex(smoke.SmokeError, 'closed the DevTools connection'):
            self.client.call('Browser.close')
        with self.assertRaisesRegex(smoke.SmokeError, 'no answer within'):
            self.client.call('Browser.getVersion', timeout=0.2)


class PageTest(unittest.TestCase):
    def test_serve_page(self):
        server = smoke.serve_page('abc123')
        self.addCleanup(server.server_close)
        self.addCleanup(server.shutdown)
        base = f'http://127.0.0.1:{server.server_address[1]}'
        with urllib.request.urlopen(base + '/token', timeout=10) as reply:
            self.assertEqual(reply.read(), b'abc123')
            self.assertEqual(reply.headers['Cache-Control'], 'no-store')
        with urllib.request.urlopen(base + '/smoke.html', timeout=10) as reply:
            page = reply.read().decode()
        self.assertIn("fetch('/token')", page)
        self.assertIn("'smoke:' + t + ':' + (6 * 7)", page)
        with self.assertRaises(urllib.error.HTTPError) as raised:
            urllib.request.urlopen(base + '/other', timeout=10)
        self.assertEqual(raised.exception.code, 404)
        raised.exception.close()


@unittest.skipUnless(os.name == 'posix', 'starts the fake browser through a #! script')
class EndToEndTest(unittest.TestCase):
    """smoke.py against fake_browser.py, which plays Chromium's DevTools endpoint"""

    def setUp(self):
        self.dir = support.temporary_dir()
        self.path = self.dir.__enter__()
        self.addCleanup(self.dir.__exit__, None, None, None)
        self.browser = self.path / 'zelium'
        self.browser.write_text(f'#!/bin/sh\nexec "{sys.executable}" "{FAKE_BROWSER}" "$@"\n',
                                encoding='utf-8')
        self.browser.chmod(self.browser.stat().st_mode | stat.S_IXUSR)

    def smoke(self, mode='ok', *extra, **env):
        values = {'FAKE_BROWSER_MODE': mode, 'FAKE_BROWSER_STATE': str(self.path / 'state'),
                  'FAKE_BROWSER_ENV': str(self.path / 'env'), 'GITHUB_OUTPUT': '/x/out',
                  'GH_TOKEN': 'secret'}
        values.update(env)
        with support.environment(**values), support.captured() as (out, _):
            status = smoke.main(['--browser', str(self.browser), *VERSIONS, '--alive', '1.5',
                                 '--work-dir', str(self.path), *extra])
        return status, out.getvalue()

    def test_passes(self):
        status, out = self.smoke('ok', '--version-flag')
        self.assertEqual(status, 0, out)
        self.assertIn('--version: Zelium 0.23.3.1 (Chromium 159.0.8154.58)', out)
        self.assertIn('loaded and ran its script', out)
        self.assertIn('screenshot: 4x3', out)
        self.assertIn('closed with status 0', out)
        if sys.platform.startswith('linux'):
            self.assertIn('chrome://sandbox: adequately sandboxed', out)
        names = (self.path / 'env').read_text(encoding='utf-8').split()
        self.assertNotIn('GITHUB_OUTPUT', names)
        self.assertNotIn('GH_TOKEN', names)
        self.assertIn('FAKE_BROWSER_MODE', names)
        self.assertEqual([p.name for p in self.path.iterdir() if p.name.startswith('zelium-')],
                         [])

    def test_retries_a_failed_start(self):
        status, out = self.smoke('flaky', '--no-sandbox')
        self.assertEqual(status, 0, out)
        self.assertIn('attempt 1 of 2: the browser exited with status 6', out)
        self.assertIn('(attempt 2)', out)

    def test_failures_without_retry(self):
        for mode, message in (('wrong-version', '/json/version names'),
                              ('no-name', "chrome://version does not say 'Zelium'"),
                              ('crash', 'a target crashed'),
                              ('exit-status', 'exited with status 3 after Browser.close'),
                              ('dump', 'crash dumps in the profile')):
            status, out = self.smoke(mode)
            self.assertEqual(status, 1, mode)
            self.assertIn(message, out, mode)
            self.assertIn('attempt 1 of 2', out, mode)
            self.assertNotIn('attempt 2 of 2', out, mode)
            self.assertIn("lines of the browser's log", out, mode)

    def test_gives_up_after_every_attempt(self):
        status, out = self.smoke('early-exit', '--attempts', '2')
        self.assertEqual(status, 1)
        self.assertIn('attempt 2 of 2: the browser exited with status 5', out)

    def test_version_flag_mismatch(self):
        status, out = self.smoke('ok', '--version-flag', '--version-product', 'Helium')
        self.assertEqual(status, 1)
        self.assertIn("not 'Helium 0.23.3.1 (Chromium 159.0.8154.58)'", out)


# hdiutil and ditto as smoke.py runs them, on any POSIX system: the disk image is a file that
# names a directory, which attach copies to the mount point and detach empties again.
FAKE_TOOLS = '''\
import os
import shutil
import sys

tool, args = sys.argv[1], sys.argv[2:]
with open(os.environ['FAKE_TOOLS_LOG'], 'a', encoding='utf-8') as log:
    log.write(' '.join([tool, *args]) + '\\n')
if tool == 'ditto':
    shutil.copytree(args[0], args[1], symlinks=True)
elif args[0] == 'attach':
    if os.environ.get('FAKE_ATTACH_FAIL'):
        sys.exit('hdiutil: attach failed - image not recognized')
    mount = args[args.index('-mountpoint') + 1]
    with open(args[-1], encoding='utf-8') as image:
        source = image.read().strip()
    for name in os.listdir(source):
        shutil.copytree(os.path.join(source, name), os.path.join(mount, name), symlinks=True)
elif args[0] == 'detach':
    if os.environ.get('FAKE_DETACH_BUSY') and '-force' not in args:
        sys.exit('hdiutil: could not unmount - Resource busy')
    for name in os.listdir(args[-1]):
        shutil.rmtree(os.path.join(args[-1], name))
else:
    sys.exit(2)
'''


@unittest.skipUnless(os.name == 'posix', 'starts the fake browser through a #! script')
class BundleTest(unittest.TestCase):
    """--app and --dmg against an app bundle whose executable is fake_browser.py"""

    def setUp(self):
        self.dir = support.temporary_dir()
        self.path = self.dir.__enter__()
        self.addCleanup(self.dir.__exit__, None, None, None)
        self.log = self.path / 'tools.log'
        tools = self.path / 'fake_tools.py'
        tools.write_text(FAKE_TOOLS, encoding='utf-8')
        for name in ('hdiutil', 'ditto'):
            script = self.path / name
            script.write_text(f'#!/bin/sh\nexec "{sys.executable}" "{tools}" {name} "$@"\n',
                              encoding='utf-8')
            script.chmod(0o755)
        self.saved = smoke.HDIUTIL, smoke.DITTO
        smoke.HDIUTIL, smoke.DITTO = str(self.path / 'hdiutil'), str(self.path / 'ditto')
        self.addCleanup(self.restore)

    def restore(self):
        smoke.HDIUTIL, smoke.DITTO = self.saved

    def app(self, where, name='Zelium.app', **info):
        """An app bundle at where/name, whose executable records its arguments and homes"""
        contents = where / name / 'Contents'
        (contents / 'MacOS').mkdir(parents=True)
        plist = {'CFBundleExecutable': 'Zelium', 'CFBundleName': 'Zelium',
                 'CFBundleIdentifier': 'org.zelium.zelium',
                 'CFBundleShortVersionString': '159.0.8154.58'}
        plist.update(info)
        with open(contents / 'Info.plist', 'wb') as file:
            plistlib.dump({k: v for k, v in plist.items() if v is not None}, file)
        executable = contents / 'MacOS' / 'Zelium'
        executable.write_text(
            '#!/bin/sh\n'
            f'printf \'%s\\n\' "$@" > "{self.path}/argv"\n'
            f'printf \'%s\\n\' "$HOME" "$CFFIXED_USER_HOME" > "{self.path}/homes"\n'
            f'exec "{sys.executable}" "{FAKE_BROWSER}" "$@"\n', encoding='utf-8')
        executable.chmod(0o755)
        return where / name

    def image(self, *apps):
        """A disk image (to the fake hdiutil) that holds apps"""
        content = self.path / f'image-{len(list(self.path.glob("image-*")))}'
        content.mkdir()
        for name in apps:
            self.app(content, name)
        dmg = self.path / f'{content.name}.dmg'
        dmg.write_text(str(content), encoding='utf-8')
        return dmg

    def smoke(self, *argv, **env):
        values = {'FAKE_BROWSER_STATE': str(self.path / 'state'),
                  'FAKE_BROWSER_ENV': str(self.path / 'env'), 'FAKE_TOOLS_LOG': str(self.log),
                  'GITHUB_OUTPUT': '/x/out', 'GH_TOKEN': 'secret'}
        values.update(env)
        work = self.path / 'work'
        work.mkdir(exist_ok=True)
        with support.environment(**values), support.captured() as (out, _):
            status = smoke.main([*argv, *VERSIONS, '--alive', '1.5', '--work-dir', str(work)])
        return status, out.getvalue()

    def calls(self):
        return self.log.read_text(encoding='utf-8').splitlines() if self.log.exists() else []

    def test_app(self):
        app = self.app(self.path)
        status, out = self.smoke('--app', str(app), '--extra-arg=--lang=en')
        self.assertEqual(status, 0, out)
        self.assertIn("Info.plist: 'Zelium' ('org.zelium.zelium'), version '159.0.8154.58'", out)
        self.assertIn('loaded and ran its script', out)
        argv = (self.path / 'argv').read_text(encoding='utf-8').splitlines()
        self.assertIn('--use-mock-keychain', argv)
        self.assertIn('--lang=en', argv)
        # Its own home in the attempt's directory, not the runner's; no job token.
        home, fixed = (self.path / 'homes').read_text(encoding='utf-8').splitlines()
        self.assertEqual(home, fixed)
        self.assertEqual(os.path.basename(home), smoke.HOME)
        self.assertTrue(home.startswith(str(self.path / 'work')), home)
        names = (self.path / 'env').read_text(encoding='utf-8').split()
        self.assertNotIn('GH_TOKEN', names)
        self.assertNotIn('GITHUB_OUTPUT', names)
        self.assertEqual(self.calls(), [])
        self.assertEqual(list((self.path / 'work').iterdir()), [])

    def test_app_bundle_mismatches(self):
        for name, info, message in (
                ('Other.app', {'CFBundleName': 'Helium'}, "names it 'Helium', not 'Zelium'"),
                ('Display.app', {'CFBundleName': 'Helium', 'CFBundleDisplayName': 'Zelium'},
                 None),
                ('Old.app', {'CFBundleShortVersionString': '158.0.1.2'},
                 "version '158.0.1.2', neither"),
                ('Helium.app', {'CFBundleShortVersionString': '0.23.3.1'}, None),
                ('Up.app', {'CFBundleExecutable': '../Zelium'}, 'names no executable'),
                ('None.app', {'CFBundleExecutable': None}, 'names no executable'),
                ('Gone.app', {'CFBundleExecutable': 'Gone'}, 'is not an executable file')):
            with self.subTest(app=name):
                status, out = self.smoke('--app', str(self.app(self.path, name, **info)))
                if message is None:
                    self.assertEqual(status, 0, out)
                else:
                    self.assertEqual(status, 1, out)
                    self.assertIn(message, out)
                    self.assertNotIn('attempt 1 of', out)
        app = self.app(self.path, 'Link.app')
        executable = app / 'Contents' / 'MacOS' / 'Zelium'
        executable.rename(app / 'Contents' / 'Zelium')
        executable.symlink_to('../Zelium')
        status, out = self.smoke('--app', str(app))
        self.assertEqual(status, 1, out)
        self.assertIn('is not an executable file', out)
        (app / 'Contents' / 'Info.plist').write_bytes(b'not a plist')
        status, out = self.smoke('--app', str(app))
        self.assertEqual(status, 1, out)
        self.assertIn('is not an Info.plist', out)

    def test_dmg(self):
        dmg = self.image('Zelium.app')
        status, out = self.smoke('--dmg', str(dmg))
        self.assertEqual(status, 0, out)
        self.assertIn(f'copied Zelium.app out of {dmg}', out)
        attach, ditto, detach = self.calls()
        mount = attach.split()[attach.split().index('-mountpoint') + 1]
        self.assertEqual(attach.split(), ['hdiutil', 'attach', '-nobrowse', '-readonly',
                                          '-noautoopen', '-mountpoint', mount, str(dmg)])
        self.assertTrue(ditto.startswith(f'ditto {mount}/Zelium.app '), ditto)
        self.assertEqual(detach, f'hdiutil detach {mount}')
        # The copy ran, not the image, and nothing stays behind.
        argv = (self.path / 'argv').read_text(encoding='utf-8').splitlines()
        self.assertIn('--use-mock-keychain', argv)
        self.assertEqual(list((self.path / 'work').iterdir()), [])

    def test_dmg_detached_whatever_happens(self):
        for apps, message in (((), 'holds no app bundle at its top'),
                              (('A.app', 'B.app'), 'holds A.app, B.app at its top'),
                              (('Other.app',), None)):
            with self.subTest(apps=apps):
                self.log.unlink(missing_ok=True)
                dmg = self.image(*apps)
                if message is None:
                    # One app, which fails its check after the image is detached.
                    status, out = self.smoke('--dmg', str(dmg), '--product', 'Helium')
                    message = "names it 'Zelium', not 'Helium'"
                else:
                    status, out = self.smoke('--dmg', str(dmg))
                self.assertEqual(status, 1, out)
                self.assertIn(message, out)
                self.assertEqual(self.calls()[-1].split()[:2], ['hdiutil', 'detach'])
        # A busy image is detached by force; one that stays attached is a warning.
        self.log.unlink()
        status, out = self.smoke('--dmg', str(self.image('Zelium.app')), FAKE_DETACH_BUSY='1')
        self.assertEqual(status, 0, out)
        self.assertEqual([call.split()[:3] for call in self.calls()[2:]],
                         [['hdiutil', 'detach', self.calls()[2].split()[2]],
                          ['hdiutil', 'detach', '-force']])
        self.assertNotIn('::warning::', out)

    def test_dmg_attach_fails(self):
        status, out = self.smoke('--dmg', str(self.image('Zelium.app')), FAKE_ATTACH_FAIL='1')
        self.assertEqual(status, 1, out)
        self.assertIn('hdiutil attach failed with status 1: hdiutil: attach failed', out)
        self.assertEqual([call.split()[1] for call in self.calls()], ['attach'])


if __name__ == '__main__':
    unittest.main()
