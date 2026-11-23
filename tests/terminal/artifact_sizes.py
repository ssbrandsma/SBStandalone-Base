#!/usr/bin/env python3
"""Record release sizes/hashes against saved pre-terminal web binaries."""
import argparse
import hashlib
import json
from pathlib import Path
import zipfile
import zlib

p=argparse.ArgumentParser();p.add_argument('--packages',type=Path,required=True)
p.add_argument('--baseline',type=Path,required=True);p.add_argument('--output',type=Path,required=True)
p.add_argument('--previous-baby-package',type=Path)
a=p.parse_args();result={}
def compressed(data):
    c=zlib.compressobj(wbits=-15);return len(c.compress(data)+c.flush())
for target in ('baby','fab4'):
    path=a.packages/f'StandaloneBase-0.7.5-{target}.zip'
    with zipfile.ZipFile(path) as z:
        added=[i for i in z.infolist() if i.filename.startswith(('terminal','XTERM')) or i.filename=='sb-terminal-helper']
        native={}
        for member,mode in (('sbwebserver','normal'),('sbwebserver-network','network')):
            before=(a.baseline/f'{target}-{mode}').read_bytes();after=z.read(member)
            native[mode]={'baseline_bytes':len(before),'bytes':len(after),'increase_bytes':len(after)-len(before),
                          'compressed_increase_bytes':z.getinfo(member).compress_size-compressed(before)}
        result[target]={'package':path.name,'package_bytes':path.stat().st_size,
                        'sha256':hashlib.sha256(path.read_bytes()).hexdigest(),'native':native,
                        'added_members':{i.filename:{'bytes':i.file_size,'compressed_bytes':i.compress_size} for i in added},
                        'expanded_terminal_members_and_native_increase':sum(i.file_size for i in added)+sum(i['increase_bytes'] for i in native.values()),
                        'compressed_terminal_members_and_native_increase_excluding_zip_headers':sum(i.compress_size for i in added)+sum(i['compressed_increase_bytes'] for i in native.values())}
if a.previous_baby_package:
    previous=a.previous_baby_package
    result['previous_baby_package_comparison']={'name':previous.name,'sha256':hashlib.sha256(previous.read_bytes()).hexdigest(),
       'bytes':previous.stat().st_size,'whole_package_increase_bytes':result['baby']['package_bytes']-previous.stat().st_size,
       'scope':'Whole candidate comparison, including unrelated accumulated changes; not a terminal-only delta.'}
a.output.write_text(json.dumps(result,indent=2)+'\n');print(json.dumps(result,indent=2))
