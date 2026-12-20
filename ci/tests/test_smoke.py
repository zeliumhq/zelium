import json
import os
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
            'extra_arg': [], 'work_dir': None})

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
        for argv in ([], ['--browser', 'x'], ['--browser', 'x', '--helium-version', '1']):
            with support.captured(), self.assertRaises(SystemExit) as raised:
                smoke.main(argv)
            self.assertEqual(raised.exception.code, 2)

    def test_missing_browser(self):
        with support.captured() as (_, err):
            status = smoke.main(['--browser', 'no-such-browser-here', *VERSIONS])
        self.assertEqual(status, 1)
        self.assertIn('error: no browser at no-such-browser-here', err.getvalue())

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


if __name__ == '__main__':
    unittest.main()
