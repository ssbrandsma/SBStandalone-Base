#!/usr/bin/env python3
"""Fetch pinned browser assets, verify content; no npm install or runtime CDN."""
import hashlib
import io
from pathlib import Path
import tarfile
import urllib.request

ROOT = Path(__file__).resolve().parent / 'web/vendor'
PACKAGES = [
    ('https://registry.npmjs.org/@xterm/xterm/-/xterm-6.0.0.tgz', {
        'package/lib/xterm.js': ('xterm.js', '14903579ff54664cd72f8e8699e6961a6272c21863ec1c3b118cdc8af5d4a972'),
        'package/css/xterm.css': ('xterm.css', '854a7c0fb70e8b1a083c16797ab827299fb18744f5ad34f227b48337e33293c6'),
        'package/LICENSE': ('XTERM-LICENSE', 'b569f629d00f2626a8100df2a1798210535621e42164dfd426a6fe5aac7b0ccd'),
    }),
    ('https://registry.npmjs.org/@xterm/addon-fit/-/addon-fit-0.11.0.tgz', {
        'package/lib/addon-fit.js': ('addon-fit.js', 'ba3ea256ce0620a0992a197d6c9baea64823fc93d8da07a9e366ca9943c18527'),
        'package/LICENSE': ('FIT-LICENSE', 'e256f01188af527e4d06d21d06fbf785ae9c50d4b328bf03cbe0ba7f0aa4228f'),
    }),
]
ROOT.mkdir(exist_ok=True, parents=True)
for url, members in PACKAGES:
    with urllib.request.urlopen(url, timeout=30) as response:
        payload = response.read(4 * 1024 * 1024)
    with tarfile.open(fileobj=io.BytesIO(payload), mode='r:gz') as archive:
        for member, (name, expected) in members.items():
            data = archive.extractfile(member).read()
            assert hashlib.sha256(data).hexdigest() == expected, name
            (ROOT / name).write_bytes(data)
            print(name, len(data), expected)
