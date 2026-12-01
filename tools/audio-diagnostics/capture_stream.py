#!/usr/bin/env python3
"""Opt-in bounded three-stage capture using trusted SSH; never restarts a service.
Requires producer startup with SB_AUDIO_CAPTURE_READY=1. Default duration 10s.
Data contains audio and remains separate from the ordinary JSON report.
"""
import argparse,os,pathlib,struct,time,json,hashlib,stat
MAGIC=0x53424331;CAP=96;CHUNK=4096;RECORD=36+CHUNK;SIZE=32+CAP*RECORD
STAGES=['proxy-in','proxy-out','decoder-ingress']
def decode(blob,generation):
 if len(blob)!=SIZE:raise ValueError('Wrong capture size')
 header=struct.unpack_from('<8I',blob);assert header[0]==MAGIC and header[1]==1 and header[3]==CAP
 records=[]
 for index in range(min(header[4],CAP)):
  values=struct.unpack_from('<9I',blob,32+index*RECORD)
  if values[0]!=1 or values[1]!=generation or values[8]>CHUNK:continue
  payload=blob[32+index*RECORD+36:32+index*RECORD+36+values[8]]
  records.append(dict(connection=values[2],native_session=values[3],offset=values[4]+(values[5]<<32),monotonic_us=values[6]+(values[7]<<32),payload=payload))
 return header,records

def header_records(blob,generation):
 header=struct.unpack_from('<8I',blob);records=[]
 for index in range(min(header[4],CAP)):
  values=struct.unpack_from('<9I',blob,32+index*RECORD)
  if values[0]==2 and values[1]==generation and values[8]<=CHUNK:
   records.append({'connection':values[2],'native_session':values[3],'headers':blob[32+index*RECORD+36:32+index*RECORD+36+values[8]].decode(errors='replace')})
 return records
def main():
 p=argparse.ArgumentParser(description=__doc__);p.add_argument('--host',required=True);p.add_argument('--user',default='root');p.add_argument('--key');p.add_argument('--seconds',type=int,default=10);p.add_argument('--output',type=pathlib.Path,required=True);p.add_argument('--directory',default='/tmp/sb-audio-diagnostics');a=p.parse_args()
 if not 1<=a.seconds<=30:p.error('seconds must be 1..30')
 import paramiko
 ssh=paramiko.SSHClient();ssh.load_system_host_keys();ssh.set_missing_host_key_policy(paramiko.RejectPolicy());ssh.connect(a.host,username=a.user,key_filename=a.key,password=os.getenv('SB_SSH_PASSWORD'),timeout=10);sftp=ssh.open_sftp();base=a.directory;armed_by_us=False
 try:
  for stage in STAGES:
   info=sftp.lstat(base+'/capture-'+stage+'.bin')
   if not stat.S_ISREG(info.st_mode) or info.st_mode&0o077:raise RuntimeError('Unsafe capture permissions: '+stage)
   if info.st_size!=SIZE:raise RuntimeError('Capture ABI mismatch: '+stage)
   with sftp.open(base+'/capture-'+stage+'.bin','rb') as f:header=struct.unpack('<8I',f.read(32))
   if header[0]!=MAGIC:raise RuntimeError('Producer capture initialization incomplete: '+stage)
   with sftp.open(f'/proc/{header[2]}/stat','rb') as f:process=f.read(4096).decode()
   ticks=int(process[process.rfind(')')+2:].split()[19]);assert ticks==header[6]+(header[7]<<32) and ticks>0,'Producer exited/restarted or identity unavailable: '+stage
  control=base+'/capture-control.bin'
  with sftp.open(control,'r+b') as f:
   old=struct.unpack('<8I',f.read(32))
   if old[0] not in (0,MAGIC) or old[1] not in (0,1):raise RuntimeError('Capture control ABI mismatch')
   if old[3]:raise RuntimeError('A capture is already armed; disarm it explicitly before starting another')
   generation=(old[2]+1)&0xffffffff;f.seek(12);f.write(struct.pack('<I',0));f.flush()
  time.sleep(.1)
  for stage in STAGES:
   with sftp.open(base+'/capture-'+stage+'.bin','r+b') as f:f.seek(16);f.write(struct.pack('<II',0,0));f.flush()
  _,out,_=ssh.exec_command('cat /proc/uptime');started=int(float(out.read().split()[0])*1000)&0xffffffff
  with sftp.open(control,'r+b') as f:f.write(struct.pack('<8I',MAGIC,1,generation,0,CAP,a.seconds*1000,started,0));f.flush();f.seek(12);f.write(struct.pack('<I',1));f.flush()
  armed_by_us=True
  print('Capture armed. Select/restart the intended stream now for complete stream/header alignment.',flush=True);time.sleep(a.seconds)
  with sftp.open(control,'r+b') as f:f.seek(12);f.write(struct.pack('<I',0));f.flush()
  armed_by_us=False;time.sleep(.1);a.output.mkdir(parents=True,exist_ok=True);manifest={'generation':generation,'duration_seconds':a.seconds,'bytes_per_stage_bound':CAP*CHUNK,'stages':{},'alignment':'Group records by connection and native_session; compare actual offsets and overlapping bytes. Independent upstream sessions are not assumed byte-identical.'}
  for stage in STAGES:
   with sftp.open(base+'/capture-'+stage+'.bin','rb') as f:blob=f.read(SIZE+1)
   header,records=decode(blob,generation);(a.output/(stage+'.sbcapture')).write_bytes(blob);groups={}
   for record in records:groups.setdefault((record['connection'],record['native_session']),[]).append(record)
   descriptions=[]
   for (connection,session),rows in groups.items():
    rows.sort(key=lambda r:r['offset']);payload=b''.join(r['payload'] for r in rows);name=f'{stage}-{connection}-{session}.bin';(a.output/name).write_bytes(payload)
    descriptions.append({'file':name,'sha256':hashlib.sha256(payload).hexdigest(),'bytes':len(payload),'connection':connection,'native_session':session,'records':[{k:v for k,v in r.items() if k!='payload'}|{'length':len(r['payload'])} for r in rows],'contiguous':all(x['offset']+len(x['payload'])==y['offset'] for x,y in zip(rows,rows[1:]))})
   captured_headers=header_records(blob,generation)
   manifest['stages'][stage]={'response_headers':captured_headers,'producer_pid':header[2],'capacity_reached':bool(header[5]),'groups':descriptions}
  (a.output/'manifest.json').write_text(json.dumps(manifest,indent=2)+'\n');print('Capture exported; capture is disarmed.')
 except FileNotFoundError:raise SystemExit('Native capture hooks are not active. Nothing was restarted. Install the matching capture-capable binaries and opt in at a planned producer startup.')
 finally:
  try:
   if armed_by_us:
    with sftp.open(base+'/capture-control.bin','r+b') as f:
     current=struct.unpack('<8I',f.read(32))
     if current[2]==generation:f.seek(12);f.write(struct.pack('<I',0));f.flush()
  except OSError:pass
  sftp.close();ssh.close()
if __name__=='__main__':main()
