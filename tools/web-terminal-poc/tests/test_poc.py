#!/usr/bin/env python3
"""Actual unprivileged PTY/WS integration. Stdlib only; no credential fixtures logged."""
import argparse
import ctypes
import base64
import hashlib
import http.client
import json
import os
from pathlib import Path
import secrets
import signal
import socket
import struct
import subprocess
import tempfile
import time
import unittest


class WS:
    def __init__(self, case, extra=None, authenticated=True):
        self.case = case
        self.sock = socket.create_connection(('127.0.0.1', case.port), timeout=3)
        self.sock.settimeout(3)
        self.buffer = b''
        headers = {'Host': case.host, 'Origin': case.origin, 'Upgrade': 'websocket',
                   'Connection': 'Upgrade', 'Sec-WebSocket-Version': '13',
                   'Sec-WebSocket-Key': base64.b64encode(secrets.token_bytes(16)).decode(),
                   'Sec-WebSocket-Protocol': 'sb-wp1'}
        if authenticated:
            headers['Cookie'] = case.cookie
        for key, value in (extra or {}).items():
            if value is None:
                headers.pop(key, None)
            else:
                headers[key] = value
        raw = 'GET /terminal HTTP/1.1\r\n' + ''.join(f'{k}: {v}\r\n' for k, v in headers.items()) + '\r\n'
        self.sock.sendall(raw.encode())
        reply = b''
        while b'\r\n\r\n' not in reply:
            block = self.sock.recv(4096)
            if not block:
                break
            reply += block
        head, _, self.buffer = reply.partition(b'\r\n\r\n')
        self.code = int(head.split(b' ')[1])
        if self.code == 101:
            expected = base64.b64encode(hashlib.sha1((headers['Sec-WebSocket-Key'] + '258EAFA5-E914-47DA-95CA-C5AB0DC85B11').encode()).digest())
            assert b'Sec-WebSocket-Accept: ' + expected in head
        self.output = b''

    def send(self, data, opcode=2, masked=True, final=True, declared=None):
        if isinstance(data, str):
            data = data.encode()
        n = len(data) if declared is None else declared
        frame = bytes([(128 if final else 0) | opcode])
        frame += bytes([(128 if masked else 0) | (n if n < 126 else 126 if n < 65536 else 127)])
        if n >= 65536:
            frame += struct.pack('!Q', n)
        elif n >= 126:
            frame += struct.pack('!H', n)
        if masked:
            mask = secrets.token_bytes(4)
            frame += mask + bytes(b ^ mask[i % 4] for i, b in enumerate(data))
        else:
            frame += data
        self.sock.sendall(frame)

    def exact(self, n):
        while len(self.buffer) < n:
            data = self.sock.recv(65536)
            if not data:
                raise EOFError('Fixture socket closed')
            self.buffer += data
        result, self.buffer = self.buffer[:n], self.buffer[n:]
        return result

    def receive(self):
        h = self.exact(2)
        n = h[1] & 127
        if n == 126:
            n = struct.unpack('!H', self.exact(2))[0]
        elif n == 127:
            n = struct.unpack('!Q', self.exact(8))[0]
        assert not h[1] & 128
        data = self.exact(n)
        if h[0] & 15 == 9:
            self.send(data, 10)
            return b''
        if h[0] & 15 == 8:
            raise EOFError('Fixture closed')
        return data

    def expect(self, marker, timeout=5):
        if isinstance(marker, str):
            marker = marker.encode()
        deadline = time.monotonic() + timeout
        while marker not in self.output:
            if time.monotonic() > deadline:
                raise AssertionError('Expected terminal marker not received')
            self.output += self.receive()
        index = self.output.index(marker) + len(marker)
        before, self.output = self.output[:index], self.output[index:]
        return before

    def close(self):
        self.sock.close()


class TerminalTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        if os.getuid() == 0 or os.geteuid() == 0:
            raise RuntimeError('Run fixtures as an unprivileged user, never root')
        cls.work = tempfile.TemporaryDirectory(prefix='sb-wp1-test-')
        # Host-only orphan recovery for deliberately killing the harness below.
        if ctypes.CDLL(None).prctl(36, 1, 0, 0, 0):
            raise RuntimeError('Host subreaper unavailable')
        cls.root = Path(cls.work.name)
        (cls.root / 'fixture-file').write_text('fixture\n')
        probe = socket.socket()
        probe.bind(('127.0.0.1', 0))
        cls.port = probe.getsockname()[1]
        probe.close()
        cls.host = f'127.0.0.1:{cls.port}'
        cls.origin = 'http://' + cls.host
        cls.token = secrets.token_hex(32)
        cls.cookie = 'wp1=' + cls.token
        cls.launch()
        cls.measurements = {}

    @classmethod
    def launch(cls):
        r, w = os.pipe()
        os.write(w, cls.token.encode())
        os.close(w)
        cls.process = subprocess.Popen([str(ARGS.build / 'wp1-harness'), '--port', str(cls.port),
            '--web-root', str(ARGS.web), '--supervisor', str(ARGS.build / 'wp1-supervisor'),
            '--fixture-fd', str(r)], pass_fds=(r,), cwd=cls.root,
            stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        os.close(r)
        for _ in range(100):
            try:
                if cls.request('/')[0] == 200:
                    break
            except OSError:
                time.sleep(.03)
        else:
            raise AssertionError('Harness did not start')

    @classmethod
    def request(cls, path, method='GET', body=None, headers=None):
        h = {'Cookie': cls.cookie}
        h.update(headers or {})
        c = http.client.HTTPConnection('127.0.0.1', cls.port, timeout=3)
        c.request(method, path, body, h)
        res = c.getresponse()
        result = res.status, res.read(), dict(res.getheaders())
        c.close()
        return result

    @classmethod
    def stats(cls):
        return json.loads(cls.request('/stats')[1])

    def idle(self):
        for _ in range(150):
            if not self.stats()['active']:
                return
            time.sleep(.02)
        self.fail('Owned terminal resources did not terminate')

    def connect(self):
        self.idle()
        ws = WS(self)
        self.assertEqual(ws.code, 101)
        ws.expect('wp1$ ')
        return ws

    def tearDown(self):
        # Tests explicitly close their connections; diagnose lifecycle leaks.
        self.idle()

    def test_01_commands_and_controlling_terminal(self):
        ws = self.connect()
        ws.send(b'echo WP1_ECHO; pwd; ls; test -t 0 && test -t 1 && echo WP1_TTY\r')
        ws.expect('WP1_ECHO\r\n')
        ws.expect(str(self.root) + '\r\n')
        ws.expect('fixture-file')
        ws.expect('WP1_TTY\r\n')
        shell = self.stats()['shell']
        self.assertNotEqual(Path(f'/proc/{shell}/stat').read_text().split()[6], '0')
        self.assertEqual(Path(f'/proc/{shell}/status').read_text().split('Uid:')[1].split()[0], str(os.getuid()))
        self.assertEqual(Path(f'/proc/{shell}/status').read_text().split('NoNewPrivs:')[1].split()[0], '1')
        self.assertLessEqual(len(list(Path(f'/proc/{shell}/fd').iterdir())), 4)
        ws.close()

    def test_02_resize_interrupt_and_eof(self):
        ws = self.connect()
        ws.send('R037111', 1)
        ws.send(b'stty size\r')
        ws.expect('37 111\r\n')
        ws.expect('wp1$ ')
        ws.send(b'sleep 30\r')
        for _ in range(50):
            s = self.stats()
            if s['foreground'] > 0 and s['foreground'] != s['shell']:
                break
            time.sleep(.02)
        start = time.monotonic()
        ws.send(b'\x03')
        ws.expect('wp1$ ', timeout=2)
        self.assertLess(time.monotonic() - start, 2)
        ws.send(b'cat\r')
        time.sleep(.1)
        ws.send(b'WP1_CAT\r')
        ws.expect('WP1_CAT\r\n')
        ws.send(b'\x04')
        ws.expect('wp1$ ')
        ws.send(b'\x04')
        with self.assertRaises((EOFError, ConnectionResetError)):
            while True:
                ws.receive()
        ws.close()

    def test_03_fullscreen_top_and_vi(self):
        ws = self.connect()
        ws.send(b'top -d 0.2 -n 1\r')
        ws.expect('Tasks:')
        ws.expect('wp1$ ')
        self.assertTrue(ARGS.vi and ARGS.vi.is_file(), 'Provide the host vi fixture path')
        ws.send(str(ARGS.vi).encode() + b' -u NONE -N draft.txt\r')
        ws.expect(b'\x1b[?1049h')
        ws.send(b'iWP1_EDITED\x1b:wq\r')
        ws.expect('wp1$ ')
        self.assertEqual((self.root / 'draft.txt').read_text(), 'WP1_EDITED\n')
        ws.close()

    def test_04_singleton_and_disconnect_job_cleanup(self):
        pending = WS(self)
        second = WS(self)
        self.assertEqual(second.code, 409)
        second.close()
        pending.close()
        self.idle()
        ws = self.connect()
        second = WS(self)
        self.assertEqual(second.code, 409)
        second.close()
        ws.send(b'sleep 30\r')
        time.sleep(.15)
        state = self.stats()
        ws.close()
        self.idle()
        for pid in [state['supervisor'], state['shell'], state['foreground']]:
            if pid:
                self.assertFalse(Path(f'/proc/{pid}').exists())

    def test_05_repeated_cycles(self):
        time.sleep(.05)  # Let the final /stats HTTP connection close first.
        baseline = len(list(Path(f'/proc/{self.process.pid}/fd').iterdir()))
        for _ in range(20):
            ws = self.connect()
            ws.send('close', 1)
            ws.close()
            self.idle()
        time.sleep(.05)
        self.assertEqual(len(list(Path(f'/proc/{self.process.pid}/fd').iterdir())), baseline)
        self.assertEqual(Path(f'/proc/{self.process.pid}/task/{self.process.pid}/children').read_text().strip(), '')

    def test_05b_background_job_cleanup(self):
        ws = self.connect()
        ws.send(b'sleep 30 &\r')
        time.sleep(.15)
        shell = self.stats()['shell']
        owned = []
        for p in Path('/proc').glob('[0-9]*/stat'):
            try:
                fields = p.read_text().rsplit(')',1)[1].split()
                if int(fields[3]) == shell:
                    owned.append(int(p.parent.name))
            except (OSError, ValueError):
                continue
        self.assertGreaterEqual(len(owned), 2)
        ws.close()
        self.idle()
        for pid in owned:
            self.assertFalse(Path(f'/proc/{pid}').exists())

    def test_06_upgrade_security(self):
        cases = [{'Origin': None}, {'Origin': 'null'}, {'Origin': 'https://evil.example'},
                 {'Origin': self.origin + '\r\nOrigin: ' + self.origin},
                 {'Host': 'evil.example'}, {'Sec-WebSocket-Version': '12'},
                 {'Sec-WebSocket-Key': 'x'}, {'Sec-WebSocket-Protocol': 'other'},
                 {'Sec-WebSocket-Extensions': 'unknown-extension'},
                 {'Content-Length': '64'}, {'Transfer-Encoding': 'chunked'}]
        for extra in cases:
            ws = WS(self, extra)
            self.assertNotEqual(ws.code, 101)
            ws.close()
        ws = WS(self, authenticated=False)
        self.assertEqual(ws.code, 401)
        ws.close()
        self.assertEqual(self.request('/fixture', 'POST', self.token,
            {'Origin': 'http://evil.example'})[0], 403)

    def test_07_bad_frames(self):
        for data, kwargs in [(b'bad', {'masked': False}), (b'x', {'final': False}),
                             (b'x', {'opcode': 3}), (b'', {'declared': 8193}),
                             (b'', {'declared': 2**32}), (b'R001080', {'opcode': 1}),
                             (b'{"command":"bad"}', {'opcode': 1})]:
            ws = self.connect()
            ws.send(data, **kwargs)
            with self.assertRaises((EOFError, ConnectionResetError)):
                while True:
                    ws.receive()
            ws.close()
            self.idle()

    def test_08_supervisor_crash(self):
        ws = self.connect()
        ws.send(b'sleep 30\r')
        time.sleep(.2)
        state = self.stats()
        os.kill(state['supervisor'], signal.SIGKILL)
        with self.assertRaises((EOFError, ConnectionResetError)):
            while True:
                ws.receive()
        ws.close()
        self.idle()
        for pid in [state['supervisor'], state['shell'], state['foreground']]:
            self.assertFalse(Path(f'/proc/{pid}').exists())
        again = self.connect()
        again.close()

    def test_08b_stalled_supervisor_cleanup_deadline(self):
        ws = self.connect()
        state = self.stats()
        os.kill(state['supervisor'], signal.SIGSTOP)
        ws.close()
        self.idle()
        for pid in [state['supervisor'], state['shell']]:
            self.assertFalse(Path(f'/proc/{pid}').exists())

    def test_09_slow_browser_is_bounded(self):
        ws = self.connect()
        ws.sock.setsockopt(socket.SOL_SOCKET, socket.SO_RCVBUF, 1024)
        rss = self.proc_usage(self.process.pid)['rss_kib']
        ws.send(b'yes WP1_OUTPUT\r')
        time.sleep(4)
        state = self.stats()
        self.assertLessEqual(state['send_peak'], 65536 + 256)
        self.assertLessEqual(state['recv_peak'], 12288)
        self.assertLess(self.proc_usage(self.process.pid)['rss_kib'] - rss, 2048)
        self.measurements['slow_browser'] = state
        ws.close()

    @staticmethod
    def proc_usage(pid):
        stat = Path(f'/proc/{pid}/stat').read_text().split()
        return {'cpu_ticks': int(stat[13]) + int(stat[14]),
                'child_cpu_ticks': int(stat[15]) + int(stat[16]),
                'rss_kib': int(stat[23]) * os.sysconf('SC_PAGE_SIZE') // 1024}

    def test_10_rate_measurements(self):
        ws = self.connect()
        state = self.stats()
        pids = [self.process.pid, state['supervisor'], state['shell']]
        before = [self.proc_usage(p) for p in pids]
        start = time.monotonic()
        # Keep an actual connection alive and service ping frames during idle.
        ws.sock.settimeout(.2)
        while time.monotonic() - start < 3:
            try:
                ws.receive()
            except socket.timeout:
                pass
        after = [self.proc_usage(p) for p in pids]
        self.measurements['idle'] = {'seconds': time.monotonic() - start,
            'cpu_ticks': sum(a['cpu_ticks'] - b['cpu_ticks'] for a, b in zip(after, before)),
            'process_rss_kib': after}
        rates = []
        ws.sock.settimeout(3)
        # Fixed host workload program created by the runner, not an API command parameter.
        for rate in (1024, 10240, 51200):
            marker = f'WP1_RATE_END_{rate}'.encode()
            cmd = f'/usr/bin/python3 {self.root}/rate.py {rate}\r'.encode()
            ws.send(cmd)
            ws.expect(b'WP1_RATE_BEGIN\r\n')
            start = time.monotonic()
            cpu0 = sum(self.proc_usage(p)['cpu_ticks'] for p in pids)
            collected = ws.output
            ws.output = b''
            while marker not in collected:
                data = ws.receive()
                collected += data
            duration = time.monotonic() - start
            payload = collected.partition(marker)[0]
            self.assertEqual(payload.count(b'x'), (rate//10)*20)
            ws.output = collected.partition(marker)[2]
            ws.expect('wp1$ ')
            cpu1 = sum(self.proc_usage(p)['cpu_ticks'] for p in pids)
            rates.append({'requested_bytes_per_second': rate, 'payload_bytes': payload.count(b'x'),
                          'seconds': duration, 'cpu_ticks': cpu1-cpu0,
                          'rss_kib': [self.proc_usage(p)['rss_kib'] for p in pids]})
        self.measurements['rates'] = rates
        self.measurements['clock_ticks_per_second'] = os.sysconf('SC_CLK_TCK')
        self.measurements['final_buffers'] = self.stats()
        ws.close()

    def test_10b_binary_input_throughput(self):
        emitter = self.root / 'input.py'
        emitter.write_text('import sys,hashlib\nprint("WP1_INPUT_READY",flush=True)\ndata=sys.stdin.buffer.read(65536)\nprint(hashlib.sha256(data).hexdigest(),flush=True)\n')
        ws = self.connect()
        ws.send(f'stty raw -echo; /usr/bin/python3 {emitter}; stty sane\r')
        ws.expect(b'WP1_INPUT_READY\n')
        data = bytes(range(256))*256
        start = time.monotonic()
        for off in range(0,len(data),4096):
            ws.send(data[off:off+4096])
            time.sleep(.005)
        ws.expect(hashlib.sha256(data).hexdigest())
        duration = time.monotonic() - start
        self.measurements['binary_input'] = {'bytes':len(data),'seconds':duration,
            'bytes_per_second':len(data)/duration,'sha256_matches':True,'buffers':self.stats()}
        ws.close()

    def test_11_harness_crash(self):
        ws = self.connect()
        ws.send(b'sleep 30\r')
        time.sleep(.15)
        state = self.stats()
        self.process.kill()
        self.process.wait(timeout=3)
        ws.close()
        # Supervisor sees parent death; test runner reaps its adopted process.
        deadline = time.monotonic() + 4
        while time.monotonic() < deadline:
            try:
                reaped, _ = os.waitpid(state['supervisor'], os.WNOHANG)
                if reaped:
                    break
            except ChildProcessError:
                break
            time.sleep(.02)
        for pid in [state['supervisor'], state['shell'], state['foreground']]:
            self.assertFalse(Path(f'/proc/{pid}').exists())
        type(self).launch()

    def test_12_private_ipc_validation(self):
        for malformed in [b'wrong', b'BAD1\x07\0\0\0', b'SBT1\x07\x01\0\0',
                          b'SBT1\x07\0\0\x01x', b'SBT1\x07\0\0\0' + b'x'*8192]:
            local, child = socket.socketpair(socket.AF_UNIX, socket.SOCK_SEQPACKET)
            pid = os.posix_spawn(str(ARGS.build / 'wp1-supervisor'),
                [str(ARGS.build / 'wp1-supervisor'), '--ipc-fd', '3'], {'PATH':'/usr/bin:/bin'},
                file_actions=[(os.POSIX_SPAWN_DUP2, child.fileno(), 3)])
            child.close()
            local.send(malformed)
            local.settimeout(3)
            try:
                self.assertEqual(local.recv(100), b'')
            except ConnectionResetError:
                pass
            local.close()
            _, status = os.waitpid(pid, 0)
            self.assertNotEqual(os.waitstatus_to_exitcode(status), 0)

    @classmethod
    def tearDownClass(cls):
        cls.process.terminate()
        cls.process.wait(timeout=5)
        if ARGS.results:
            ARGS.results.write_text(json.dumps(cls.measurements, indent=2))
        cls.work.cleanup()


if __name__ == '__main__':
    parser = argparse.ArgumentParser()
    parser.add_argument('--build', type=Path, required=True)
    parser.add_argument('--web', type=Path, required=True)
    parser.add_argument('--vi', type=Path, required=True)
    parser.add_argument('--results', type=Path)
    ARGS, remaining = parser.parse_known_args()
    # Fixed bounded emitter; output bytes never enter a test/server log.
    original = TerminalTests.launch.__func__
    def launch(cls):
        (cls.root / 'rate.py').write_text('import os,sys,time\nrate=int(sys.argv[1]);print("WP1_RATE_BEGIN",flush=True)\nstart=time.monotonic()\nfor i in range(20):\n os.write(1,b"x"*(rate//10));time.sleep(max(0,start+(i+1)/10-time.monotonic()))\nprint("WP1_RATE_END_"+str(rate),flush=True)\n')
        original(cls)
    TerminalTests.launch = classmethod(launch)
    unittest.main(argv=[__file__] + remaining, verbosity=2)
