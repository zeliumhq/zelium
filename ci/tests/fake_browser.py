"""A stand-in for the browser in smoke.py's tests: just enough of Chromium's DevTools endpoint.

    fake_browser.py --version
    fake_browser.py --headless --remote-debugging-port=0 --user-data-dir=DIR ... about:blank

It listens on 127.0.0.1, writes DevToolsActivePort into the profile, answers /json/version and
the WebSocket calls smoke.py makes, loads http:// pages by fetching their /token, and exits 0
after Browser.close. FAKE_BROWSER_MODE changes one thing:

    ok              everything works (the default)
    wrong-version   /json/version names another Chromium
    no-name         chrome://version lacks the product's name
    crash           a target crashes once the page is on screen
    exit-status     exits 3 after Browser.close
    dump            leaves a crash dump in the profile
    flaky           exits before DevTools is up on its first start (FAKE_BROWSER_STATE)
    early-exit      exits before DevTools is up, every time

FAKE_BROWSER_ENV, when set, is a file it writes the names of its environment variables to.
"""

import base64
import hashlib
import json
import os
import socketserver
import struct
import sys
import threading
import urllib.request
import zlib

PRODUCT = os.environ.get('FAKE_BROWSER_PRODUCT', 'Zelium')
HELIUM = os.environ.get('FAKE_BROWSER_HELIUM', '0.23.3.1')
CHROMIUM = os.environ.get('FAKE_BROWSER_CHROMIUM', '159.0.8154.58')
MODE = os.environ.get('FAKE_BROWSER_MODE', 'ok')
GUID = b'258EAFA5-E914-47DA-95CA-C5AB0DC85B11'


def png(width=4, height=3):
    def chunk(kind, data):
        return (struct.pack('>I', len(data)) + kind + data
                + struct.pack('>I', zlib.crc32(kind + data) & 0xffffffff))
    raw = b''.join(b'\0' + b'\x22\xaa\x77' * width for _ in range(height))
    header = struct.pack('>IIBBBBB', width, height, 8, 2, 0, 0, 0)
    return (b'\x89PNG\r\n\x1a\n' + chunk(b'IHDR', header)
            + chunk(b'tEXt', b'Comment\0zelium smoke test, a fake browser\'s screenshot' * 2)
            + chunk(b'IDAT', zlib.compress(raw)) + chunk(b'IEND', b''))


class Browser:
    def __init__(self, profile):
        self.profile = profile
        self.targets = {}
        self.sessions = {}
        self.done = threading.Event()
        self.version = CHROMIUM if MODE != 'wrong-version' else '1.2.3.4'

    def evaluate(self, url, expression):
        if expression == '1 + 1':
            return 2
        if url == 'chrome://version':
            name = '' if MODE == 'no-name' else PRODUCT
            return f'{name}\t{HELIUM} (Official Build)\nChromium\t{CHROMIUM}\nOS\tLinux\n'
        if url == 'chrome://sandbox':
            return 'Namespace Sandbox\tYes\nYou are adequately sandboxed.'
        if expression == 'document.title':
            base = url.rsplit('/', 1)[0]
            with urllib.request.urlopen(base + '/token', timeout=10) as reply:
                return f'smoke:{reply.read().decode()}:42'
        return None

    def call(self, message, send):
        method, params = message['method'], message.get('params', {})
        session = message.get('sessionId')
        result = {}
        if method == 'Browser.getVersion':
            result = {'product': f'Chrome/{self.version}'}
        elif method == 'Target.createTarget':
            target = f'T{len(self.targets) + 1}'
            self.targets[target] = params['url']
            result = {'targetId': target}
        elif method == 'Target.attachToTarget':
            session_id = f'S{len(self.sessions) + 1}'
            self.sessions[session_id] = params['targetId']
            result = {'sessionId': session_id}
        elif method == 'Runtime.evaluate':
            url = self.targets[self.sessions[session]]
            value = self.evaluate(url, params['expression'])
            result = {'result': {'type': 'string', 'value': value}}
        elif method == 'Page.captureScreenshot':
            result = {'data': base64.b64encode(png()).decode()}
            if MODE == 'crash':
                send({'method': 'Target.targetCrashed',
                      'params': {'targetId': self.sessions[session], 'status': 'crashed'}})
        elif method == 'Browser.close':
            send({'id': message['id'], 'result': {}})
            self.done.set()
            return
        reply = {'id': message['id'], 'result': result}
        if session:
            reply['sessionId'] = session
        send(reply)


def serve(browser, port_box):
    class Handler(socketserver.BaseRequestHandler):
        def handle(self):
            data = b''
            while b'\r\n\r\n' not in data:
                chunk = self.request.recv(4096)
                if not chunk:
                    return
                data += chunk
            head, rest = data.split(b'\r\n\r\n', 1)
            lines = head.decode().split('\r\n')
            path = lines[0].split()[1]
            headers = {name.lower(): value.strip()
                       for name, _, value in (line.partition(':') for line in lines[1:])}
            port = port_box[0]
            if path == '/json/version':
                body = json.dumps({
                    'Browser': f'Chrome/{browser.version}',
                    'webSocketDebuggerUrl': f'ws://127.0.0.1:{port}/devtools/browser/fake',
                }).encode()
                self.request.sendall(b'HTTP/1.1 200 OK\r\nContent-Type: application/json\r\n'
                                     + f'Content-Length: {len(body)}\r\n\r\n'.encode() + body)
                return
            key = headers.get('sec-websocket-key', '').encode()
            accept = base64.b64encode(hashlib.sha1(key + GUID).digest()).decode()
            self.request.sendall(('HTTP/1.1 101 Switching Protocols\r\nUpgrade: websocket\r\n'
                                  f'Connection: Upgrade\r\nSec-WebSocket-Accept: {accept}\r\n\r\n')
                                 .encode())
            self.buffer = rest
            lock = threading.Lock()

            def send(message):
                payload = json.dumps(message).encode()
                header = b'\x81' + (bytes([len(payload)]) if len(payload) < 126 else
                                    b'\x7e' + struct.pack('>H', len(payload)) if
                                    len(payload) < 65536 else
                                    b'\x7f' + struct.pack('>Q', len(payload)))
                with lock:
                    self.request.sendall(header + payload)

            while not browser.done.is_set():
                try:
                    message = self.frame()
                except (ConnectionError, OSError):
                    return
                if message is None:
                    return
                browser.call(json.loads(message), send)

        def read(self, count):
            while len(self.buffer) < count:
                chunk = self.request.recv(65536)
                if not chunk:
                    raise ConnectionError
                self.buffer += chunk
            data, self.buffer = self.buffer[:count], self.buffer[count:]
            return data

        def frame(self):
            first, second = self.read(2)
            length = second & 0x7f
            if length == 126:
                length = struct.unpack('>H', self.read(2))[0]
            elif length == 127:
                length = struct.unpack('>Q', self.read(8))[0]
            mask = self.read(4)
            payload = bytes(b ^ mask[i % 4] for i, b in enumerate(self.read(length)))
            if first & 0x0f == 0x8:
                return None
            return payload

    server = socketserver.ThreadingTCPServer(('127.0.0.1', 0), Handler)
    server.daemon_threads = True
    port_box.append(server.server_address[1])
    threading.Thread(target=server.serve_forever, daemon=True).start()
    return server


def main(argv):
    if argv == ['--version']:
        print(f'{PRODUCT} {HELIUM} (Chromium {CHROMIUM}) unknown')
        return 0
    profile = next(arg.split('=', 1)[1] for arg in argv if arg.startswith('--user-data-dir='))
    if os.environ.get('FAKE_BROWSER_ENV'):
        with open(os.environ['FAKE_BROWSER_ENV'], 'w', encoding='utf-8') as file:
            file.write('\n'.join(sorted(os.environ)))
    if MODE == 'early-exit':
        return 5
    if MODE == 'flaky':
        state = os.environ['FAKE_BROWSER_STATE']
        if not os.path.exists(state):
            open(state, 'w', encoding='utf-8').close()
            return 6
    browser = Browser(profile)
    port_box = []
    server = serve(browser, port_box)
    with open(os.path.join(profile, 'DevToolsActivePort'), 'w', encoding='utf-8') as file:
        file.write(f'{port_box[0]}\n/devtools/browser/fake\n')
    if MODE == 'dump':
        os.makedirs(os.path.join(profile, 'Crashpad', 'reports'), exist_ok=True)
        open(os.path.join(profile, 'Crashpad', 'reports', 'x.dmp'), 'wb').close()
    browser.done.wait(120)
    server.shutdown()
    return 3 if MODE == 'exit-status' else 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
