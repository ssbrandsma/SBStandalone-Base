#!/usr/bin/env python3
"""Compare aligned captures; ICY stripping is explicit, never silently assumed."""
import argparse,pathlib,json,hashlib
p=argparse.ArgumentParser();p.add_argument('left',type=pathlib.Path);p.add_argument('right',type=pathlib.Path);p.add_argument('--icy-metaint',type=int,default=0);p.add_argument('--output',type=pathlib.Path);a=p.parse_args();left=a.left.read_bytes();right=a.right.read_bytes()
if a.icy_metaint:
 audio=bytearray();offset=0
 while offset<len(left):
  n=min(a.icy_metaint,len(left)-offset);audio.extend(left[offset:offset+n]);offset+=n
  if offset==len(left):break
  length=left[offset]*16;offset+=1+length
 left=bytes(audio)
# Capture windows may begin at different offsets. Locate an actual 128-byte anchor.
anchor=right[:128];offset=left.find(anchor) if len(anchor)==128 else -1;overlap=min(len(right),len(left)-offset) if offset>=0 else 0
result={'left_sha256':hashlib.sha256(left).hexdigest(),'right_sha256':hashlib.sha256(right).hexdigest(),'icy_stripping_explicit':bool(a.icy_metaint),'equal_complete_payloads':left==right,'right_prefix_offset_in_left':offset,'overlapping_bytes':overlap,'equal_overlap':bool(overlap) and left[offset:offset+overlap]==right[:overlap],'limitation':'Different live connections need not contain the same program window. ICY strip requires body offset zero (or known metadata phase); compare connection/session groups separately.'}
if a.output:a.output.write_text(json.dumps(result,indent=2)+'\n')
print(json.dumps(result,indent=2))
