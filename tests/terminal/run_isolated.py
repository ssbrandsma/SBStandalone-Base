#!/usr/bin/env python3
"""Run synthetic OS fixtures only within a private Linux mount namespace."""
import os
from pathlib import Path
import shutil
import subprocess
import sys

if os.geteuid() != 0 or not shutil.which('unshare'):
    print('SKIP: isolated terminal authentication tests require root and unshare')
    sys.exit(77)
probe = subprocess.run(['unshare', '--mount', '--propagation', 'private', 'true'], capture_output=True)
if probe.returncode:
    print('SKIP: private mount namespace unavailable')
    sys.exit(77)
sys.exit(subprocess.call(['unshare', '--mount', '--propagation', 'private', sys.executable,
                         str(Path(__file__).with_name('test_terminal.py')), *sys.argv[1:]]))
