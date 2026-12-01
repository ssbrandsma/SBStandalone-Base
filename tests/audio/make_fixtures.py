#!/usr/bin/env python3
"""Generate redistributable 1 kHz test tones and deliberate corruption copies."""
import argparse,hashlib,json,pathlib,subprocess
p=argparse.ArgumentParser();p.add_argument('--ffmpeg',default='ffmpeg');p.add_argument('--ffprobe',default='ffprobe');p.add_argument('--output',type=pathlib.Path,required=True);a=p.parse_args();a.output.mkdir(parents=True,exist_ok=True)
records={}
for codec,extension,encoder,bitrate in [('aac','aac','aac','320k'),('mp3','mp3','libmp3lame','96k')]:
 out=a.output/('tone.'+extension)
 cmd=[a.ffmpeg,'-hide_banner','-loglevel','error','-y','-f','lavfi','-i','sine=frequency=1000:duration=3:sample_rate=48000','-ac','2','-c:a',encoder,'-b:a',bitrate]
 cmd+=['-f','adts'] if codec=='aac' else ['-write_xing','0','-id3v2_version','0']
 subprocess.run(cmd+[str(out)],check=True)
 properties=json.loads(subprocess.check_output([a.ffprobe,'-v','error','-show_streams','-show_format','-of','json',str(out)],text=True))
 data=out.read_bytes();bad=a.output/('corrupt.'+extension)
 damaged=bytearray(data)
 if codec=='aac':
  offset=0;frame=0
  while offset+7<len(damaged):
   length=((damaged[offset+3]&3)<<11)|(damaged[offset+4]<<3)|(damaged[offset+5]>>5)
   if length<7 or offset+length>len(damaged):break
   if 5<=frame<=10:damaged[offset+7:offset+length]=b'\xff'*(length-7)
   frame+=1;offset+=length
 else:damaged=b'\x55'*8192+damaged
 bad.write_bytes(damaged)
 records[out.name]={'sha256':hashlib.sha256(data).hexdigest(),'bytes':len(data),'ffprobe':properties,'command':cmd[1:]+[out.name]}
 records[bad.name]={'sha256':hashlib.sha256(bad.read_bytes()).hexdigest(),'bytes':bad.stat().st_size,'corruption':'ADTS frame payloads 5-10 overwritten while preserving framing' if codec=='aac' else '8192 bytes 0x55 prepended; deliberately invalid input'}
(a.output/'fixtures.json').write_text(json.dumps(records,indent=2)+'\n')
