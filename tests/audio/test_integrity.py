#!/usr/bin/env python3
"""Native protocol integrity fixtures, not hardware/decoder performance tests."""
import importlib.util,json,os,pathlib,socket,struct,subprocess,sys,tempfile,time
ROOT=pathlib.Path(__file__).resolve().parents[2]
spec=importlib.util.spec_from_file_location('monitor',ROOT/'tests/monitor/test_monitor_http.py');m=importlib.util.module_from_spec(spec);spec.loader.exec_module(m)
roles=['stream','output','aac','decoder','mp3','pcm','proxy','slimproto']
def main():
 with tempfile.TemporaryDirectory() as directory:
  root=pathlib.Path(directory);diag=root/'diag';diag.mkdir(mode=0o700);config=root/'config';config.mkdir();log=root/'messages'
  log.write_text('normal sync error 4096 0\nAuthorization: Bearer AUTH_SECRET\nhttps://u:URL_SECRET@example.invalid/a?key=PARAM_SECRET\ntoken=TOKEN_SECRET\n')
  env=os.environ|{'SB_AUDIO_DIAG_DIR':str(diag),'SB_AUDIO_DIAG_INTERVAL_MS':'250','SB_AUDIO_DIAG_HISTORY_SECONDS':'60','SB_LOG_MESSAGES_PATH':str(log)}
  producers={};meta={};server=None
  def spawn(role):
   p=subprocess.Popen([str(pathlib.Path(sys.argv[2])/('test_audio_producer_'+role))],env=env,stdin=subprocess.PIPE,stdout=subprocess.PIPE,text=True);meta[role]=json.loads(p.stdout.readline());producers[role]=p
  def command(role,operation,metric,value):
   p=producers[role];p.stdin.write(f'{operation} {metric} {value}\n');p.stdin.flush();assert p.stdout.readline().strip()=='ok'
  orphan=diag/'.stream.tmp';orphan.write_bytes(b'partial constructor');orphan.chmod(0o600)
  for role in roles:spawn(role)
  assert not orphan.exists(),'Constructor must reclaim its bounded staging file'
  port=25500+os.getpid()%1000;base=f'http://127.0.0.1:{port}'
  def get(path='/api/audio-diagnostics'):
   status,body,headers=m.request(base,path,cookie);assert status==200,(status,body);return json.loads(body)
  try:
   command('stream','set',meta['stream']['session'],1);command('decoder','url',0,0)
   server=subprocess.Popen([sys.argv[1],'--port',str(port),'--web-root',str(ROOT/'native/sbwebserver/web'),'--config-dir',str(config)],env=env,stdout=subprocess.DEVNULL,stderr=subprocess.DEVNULL)
   for _ in range(100):
    try:socket.create_connection(('127.0.0.1',port),.1).close();break
    except OSError:time.sleep(.05)
   cookie=m.pair(base,config);initial=get()
   assert set(roles)==set(initial['sources']) and all(s['available'] for s in initial['sources'].values())
   assert initial['sources']['aac']['metric_state']['sync_errors']=='measured_zero'
   assert initial['sources']['stream']['metric_state']['work_us']=='unsupported'
   assert initial['sources']['output']['metric_state']['used_bytes']=='unobserved'
   assert initial['stream_url']=='https://[redacted]@example.invalid/audio?[redacted]'
   # Multiple real native occupancy updates within one aligned producer bucket.
   time.sleep(.27-time.monotonic()%.25)
   for used in [100,300,70]:command('stream','occupancy',4095,used)
   command('output','occupancy',8191,4800)
   command('aac','add',meta['aac']['sync'],1);time.sleep(.4);second=get()
   deadline=time.monotonic()+1.5
   while not any(r[16:18]==[70,300] for r in second['history']) and time.monotonic()<deadline:time.sleep(.05);second=get()
   assert any(r[16:18]==[70,300] for r in second['history'])
   event=next(e for e in second['events'] if e['source']=='aac' and e['type']==meta['aac']['sync'])
   assert 0<event['time_us']<=second['monotonic_ms']*1000+1000
   after=get('/api/audio-diagnostics?after_event='+str(second['event_cursor']))
   assert after['events']==[]
   command('aac','burst',6,10000);time.sleep(.35);overflow=get()
   assert overflow['native_event_drops']>0 and len(overflow['events'])<=4096
   assert overflow['sources']['aac']['cumulative']['errors']==10000
   with (diag/'mp3.bin').open('r+b') as f:f.write(struct.pack('<I',99))
   time.sleep(.3);assert get()['sources']['mp3']['state']=='unsupported_abi'
   with (diag/'mp3.bin').open('r+b') as f:f.write(struct.pack('<I',2))
   command('aac','head',0,4294967294);time.sleep(.3);wrap_base=get()['event_cursor']
   command('aac','burst',6,3);time.sleep(.3);wrapped=get('/api/audio-diagnostics?after_event='+str(wrap_base))
   assert len([e for e in wrapped['events'] if e['source']=='aac' and e['type']==6])==3
   with (diag/'stream.bin').open('r+b') as f:
    f.seek(16);identity=f.read(8);f.seek(16);f.write(bytes([identity[0]^1])+identity[1:])
   time.sleep(.3);assert get()['sources']['stream']['state']=='unavailable'
   with (diag/'stream.bin').open('r+b') as f:f.seek(16);f.write(identity)
   # A dead producer and a restarted producer are not stale/live measurements.
   old=producers['stream'];old.stdin.close();old.wait(timeout=3)
   time.sleep(.3);assert get()['sources']['stream']['state']=='unavailable'
   spawn('stream');command('stream','set',meta['stream']['session'],1);command('stream','add',meta['stream']['input'],7)
   time.sleep(.3);restarted=get();assert restarted['session_id']!=initial['session_id']
   assert restarted['sources']['stream']['cumulative']['input_bytes']==7
   time.sleep(3);stale=get();assert stale['sources']['output']['state']=='stale'
   assert stale['sources']['output']['metric_state']['used_bytes']=='stale' and stale['history'][-1][6]==-1
   report=get('/api/audio-diagnostics/report');encoded=json.dumps(report)
   for secret in ['TOP_SECRET','QUERY_SECRET','FRAGMENT_SECRET','AUTH_SECRET','URL_SECRET','PARAM_SECRET','TOKEN_SECRET']:assert secret not in encoded,secret
   assert 'normal sync error 4096 0' in report['messages_tail']
   for key in ['hardware_platform','firmware_version','instrumentation_version','metric_definitions','configuration','events','history','sources','threads','stream_url']:assert key in report
   assert len(report['history'])<=report['capacity'] and len(encoded)<2*1024*1024
   print('PASS all 8 native producers, interval extrema, exact event timestamps/cursors, overflow visibility, producer restart, stale/unsupported/zero states and redacted offline report')
  finally:
   if server:server.terminate();server.wait(timeout=5)
   for p in producers.values():
    if p.poll() is None:p.stdin.close();p.wait(timeout=3)
if __name__=='__main__':main()
