#!/usr/bin/env python3
"""Prepare a hash-gated StandaloneRadio telemetry hook without changing playback."""
import argparse,difflib,hashlib,json
from pathlib import Path
p=argparse.ArgumentParser();p.add_argument('--source',type=Path,required=True);p.add_argument('--output',type=Path,required=True);a=p.parse_args()
old=a.source.read_text();anchor='\t\t\tdecode:start('
if old.count(anchor)!=1 or 'diagnosticStream' in old:raise SystemExit('Unexpected/already instrumented StreamPlayer source')
new=old.replace(anchor,'\t\t\tif decode.diagnosticStream then decode:diagnosticStream(playStation.url or "") end\n'+anchor)
a.output.mkdir(parents=True,exist_ok=True);(a.output/'StreamPlayer.lua').write_text(new,newline='\n')
manifest={'original_md5':hashlib.md5(a.source.read_bytes()).hexdigest(),'normalized_original_md5':hashlib.md5(old.encode()).hexdigest(),'original_sha256':hashlib.sha256(a.source.read_bytes()).hexdigest(),'instrumented_sha256':hashlib.sha256(new.encode()).hexdigest(),'source':'StandaloneRadio/StreamPlayer.lua','changes':'optional native metadata call before the existing unchanged decode:start'}
(a.output/'radio-manifest.json').write_text(json.dumps(manifest,indent=2)+'\n')
(a.output/'radio.patch').write_text(''.join(difflib.unified_diff(old.splitlines(True),new.splitlines(True),fromfile='a/StreamPlayer.lua',tofile='b/StreamPlayer.lua')),newline='\n')
