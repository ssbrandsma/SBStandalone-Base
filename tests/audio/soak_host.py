#!/usr/bin/env python3
"""Real collector retention smoke test; no audio or hardware performance claim."""
import argparse,importlib.util,json,os,pathlib,socket,subprocess,tempfile,time
ROOT=pathlib.Path(__file__).resolve().parents[2]
spec=importlib.util.spec_from_file_location('monitor',ROOT/'tests/monitor/test_monitor_http.py');m=importlib.util.module_from_spec(spec);spec.loader.exec_module(m)
p=argparse.ArgumentParser();p.add_argument('--collector',required=True);p.add_argument('--seconds',type=int,default=70);p.add_argument('--output',type=pathlib.Path,required=True);a=p.parse_args()
assert a.seconds>=65,'Run beyond the configured 60-second retention'
with tempfile.TemporaryDirectory() as directory:
 root=pathlib.Path(directory);config=root/'config';config.mkdir();diag=root/'diag';diag.mkdir(mode=0o700)
 env=os.environ|{'SB_AUDIO_DIAG_DIR':str(diag),'SB_AUDIO_DIAG_INTERVAL_MS':'250','SB_AUDIO_DIAG_HISTORY_SECONDS':'60'}
 port=26500+os.getpid()%1000;base=f'http://127.0.0.1:{port}'
 child=subprocess.Popen([a.collector,'--port',str(port),'--web-root',str(ROOT/'native/sbwebserver/web'),'--config-dir',str(config)],env=env,stdout=subprocess.DEVNULL,stderr=subprocess.DEVNULL)
 try:
  for _ in range(100):
   try:socket.create_connection(('127.0.0.1',port),.1).close();break
   except OSError:time.sleep(.05)
  cookie=m.pair(base,config);rss=[];start=time.monotonic()
  for i in range(a.seconds):
   time.sleep(1)
   pages=int(pathlib.Path(f'/proc/{child.pid}/statm').read_text().split()[1]);rss.append(pages*os.sysconf('SC_PAGE_SIZE'))
   if i%5==0:assert m.request(base,'/api/audio-diagnostics',cookie)[0]==200
  status,body,_=m.request(base,'/api/audio-diagnostics/report',cookie);assert status==200
  report=json.loads(body);history=report['history'];assert 230<=len(history)<=240,len(history)
  assert history[-1][0]-history[0][0]<=60500
  output={'scope':'Host idle collector, no native playback or browser rendering; not hardware qualification','seconds':time.monotonic()-start,'interval_ms':250,'retention_seconds':60,'retained_samples':len(history),'retained_span_ms':history[-1][0]-history[0][0],'rss_samples_bytes':rss,'first_rss_bytes':rss[0],'final_rss_bytes':rss[-1],'peak_observed_rss_bytes':max(rss),'report_bytes':len(body),'ring_wrap_observed':True}
  a.output.parent.mkdir(parents=True,exist_ok=True);a.output.write_text(json.dumps(output,indent=2)+'\n');print(json.dumps({k:v for k,v in output.items() if k!='rss_samples_bytes'},indent=2))
 finally:child.terminate();child.wait(timeout=5)
