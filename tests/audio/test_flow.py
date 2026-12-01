"""Synthetic protocol controls through actual native publisher and HTTP collector.
Does not claim playback or hardware performance qualification.
"""
import importlib.util,json,os,pathlib,socket,subprocess,sys,tempfile,time
ROOT=pathlib.Path(__file__).resolve().parents[2]
spec=importlib.util.spec_from_file_location('monitor',ROOT/'tests/monitor/test_monitor_http.py');m=importlib.util.module_from_spec(spec);spec.loader.exec_module(m)
with tempfile.TemporaryDirectory() as directory:
 root=pathlib.Path(directory);diag=root/'diag';diag.mkdir(mode=0o700);config=root/'config';config.mkdir()
 env=os.environ|{'SB_AUDIO_DIAG_DIR':str(diag),'SB_AUDIO_DIAG_INTERVAL_MS':'250'};children=[];server=None
 def spawn(path):
  p=subprocess.Popen([path],env=env,stdin=subprocess.PIPE,stdout=subprocess.PIPE,text=True);children.append(p);assert json.loads(p.stdout.readline())['fields']==38;return p
 def cmd(p,line):p.stdin.write(line+'\n');p.stdin.flush();assert p.stdout.readline().strip()=='ok'
 try:
  pcm=spawn(sys.argv[2]);output=spawn(sys.argv[3]);port=26000+os.getpid()%1000;base=f'http://127.0.0.1:{port}'
  cmd(pcm,'set 0 100');cmd(pcm,'fifo 0 800 4096 1 0 48000 8');cmd(output,'fifo 0 800 4096 1 0 48000 8')
  server=subprocess.Popen([sys.argv[1],'--port',str(port),'--web-root',str(ROOT/'native/sbwebserver/web'),'--config-dir',str(config)],env=env,stdout=subprocess.DEVNULL,stderr=subprocess.DEVNULL)
  for _ in range(100):
   try:socket.create_connection(('127.0.0.1',port),.1).close();break
   except OSError:time.sleep(.03)
  cookie=m.pair(base,config)
  def get():
   code,body,_=m.request(base,'/api/audio-diagnostics',cookie);assert code==200;return json.loads(body)
  time.sleep(.35);first=get();assert len(first['columns'])==62
  cmd(pcm,'add 0 100');cmd(pcm,'fifo 400 1600 4096 1 50 48000 8');cmd(output,'add 1 50');cmd(output,'fifo 400 1600 4096 1 50 48000 8')
  time.sleep(.3);second=get();flow=second['pipeline_flow']['sources']['output'];assert flow['accounting_residual_frames']==0,flow
  assert flow['metrics']['consumed_frames']['value']==50
  assert len(second['history'][-1])==62
  # Producer generation makes a reset distinguishable and invalidates identity.
  cmd(pcm,'set 16 1');cmd(pcm,'set 0 4294967280');cmd(pcm,'fifo 400 1600 4096 1 50 48000 8');cmd(output,'fifo 400 1600 4096 1 50 48000 8');time.sleep(.3);before=get()['pipeline_flow']['sources']['pcm']['metrics']['produced_frames']['value']
  cmd(pcm,'add 0 32');cmd(pcm,'fifo 400 1856 4096 1 50 48000 8');time.sleep(.3);after=get()['pipeline_flow']['sources']['pcm']['metrics']['produced_frames']['value'];assert after-before==32
  times=[r[0] for r in get()['history']];assert all(b-a>=250 for a,b in zip(times,times[1:])),times
  print('PASS coherent independent FIFO accounting, generation, wrap, explicit metric states, bounded history and minimum sampling intervals')
 finally:
  if server:server.terminate();server.wait(timeout=5)
  for p in children:p.stdin.close();p.wait(timeout=5)
