#!/usr/bin/env python3
"""Synthetic chroot browser fixture. Its first stdout line is PRIVATE IPC,
not a log: the controlling test reads it through an anonymous OS pipe only."""
import argparse
import json
import sys
import tempfile
import crypt
from pathlib import Path
from test_terminal import Fixture

p=argparse.ArgumentParser()
p.add_argument('--web',type=Path,required=True);p.add_argument('--helper',type=Path,required=True)
p.add_argument('--assets',type=Path,required=True);p.add_argument('--vi',type=Path);p.add_argument('--music',type=Path)
p.add_argument('--baby-profile',action='store_true')
args=p.parse_args()
# Match the release package's flat frontend layout, including System navigation.
assets=tempfile.TemporaryDirectory(prefix='sb-terminal-browser-assets-')
stage=Path(assets.name)
for directory in (args.assets,args.assets/'js',args.assets/'css',args.assets/'vendor/uplot'):
    for file in directory.iterdir():
        if file.is_file() and not (stage/file.name).exists():(stage/file.name).symlink_to(file)
args.assets=stage;f=Fixture(args)
try:
    if args.baby_profile:
        (f.root/'etc/squeezeos.version').write_text('9.0.2 r17160\n')
        (f.root/'etc/shells').unlink()
        lines=(f.root/'etc/shadow').read_text().splitlines()
        lines[0]='root:'+crypt.crypt(f.password,'$1$fixture$')+':13826:0:99999:7:::'
        (f.root/'etc/shadow').write_text('\n'.join(lines)+'\n');(f.root/'etc/shadow').chmod(0o644)
    print(json.dumps({'url':f'https://127.0.0.1:{f.tp}/','cookie':f.cookie,'password':f.password,'root':str(f.root)}),flush=True)
    sys.stdin.readline()
finally:f.close();assets.cleanup()
