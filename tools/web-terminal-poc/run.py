#!/usr/bin/env python3
"""Run the disposable loopback fixture as an existing unprivileged host user."""
import argparse
import os
from pathlib import Path
import secrets
import signal
import subprocess
import time

p = argparse.ArgumentParser()
p.add_argument('--build', type=Path, required=True)
p.add_argument('--state-dir', type=Path, required=True)
p.add_argument('--port', type=int, default=19088)
p.add_argument('--seconds', type=int, default=300)
a = p.parse_args()
if os.getuid() == 0 or os.geteuid() == 0:
    raise SystemExit('Refusing root: use an existing unprivileged host user')
a.state_dir.mkdir(mode=0o700, exist_ok=False)
token_path = a.state_dir / 'fixture.token'
token = secrets.token_hex(32).encode()
fd = os.open(token_path, os.O_WRONLY | os.O_CREAT | os.O_EXCL, 0o600)
os.write(fd, token)
os.close(fd)
r, w = os.pipe()
os.write(w, token)
os.close(w)
child = subprocess.Popen([str(a.build.resolve() / 'wp1-harness'), '--port', str(a.port),
    '--web-root', str(Path(__file__).resolve().parent / 'web'),
    '--supervisor', str(a.build.resolve() / 'wp1-supervisor'), '--fixture-fd', str(r)],
    pass_fds=(r,), cwd=a.state_dir, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
os.close(r)
(a.state_dir / 'harness.pid').write_text(str(child.pid))
stopping = False
def stop(*_):
    global stopping
    stopping = True
signal.signal(signal.SIGTERM, stop)
signal.signal(signal.SIGINT, stop)
print(f'WP1 fixture: http://127.0.0.1:{a.port}/; token file: {token_path}', flush=True)
try:
    deadline = time.monotonic() + max(1, min(900, a.seconds))
    while child.poll() is None and not stopping and time.monotonic() < deadline:
        time.sleep(.1)
finally:
    if child.poll() is None:
        child.terminate()
    result = child.wait(timeout=5)
    token_path.unlink(missing_ok=True)
    (a.state_dir / 'harness.pid').unlink(missing_ok=True)
if result:
    raise SystemExit(f'Fixture harness exited with status {result}')
