#!/usr/bin/env python3
"""Real proxy byte accounting and native-independent controller session integration."""
import http.server,threading,subprocess,tempfile,pathlib,os,socket,time,json,sys,importlib.util,http.client
ROOT=pathlib.Path(__file__).resolve().parents[2]
spec=importlib.util.spec_from_file_location('monitor',ROOT/'tests/monitor/test_monitor_http.py');m=importlib.util.module_from_spec(spec);spec.loader.exec_module(m)
state={'api_version':1,'active':False,'generation':0,'state':'stopped','source':'radio','track':{'audio':{'codec':'mp3'}},'station':{'name':'Sveriges R\u00e4dio','stream_url':'https://example.invalid/audio?token=SECRET'}}
class Control(http.server.BaseHTTPRequestHandler):
 def do_GET(self):
  raw=json.dumps(state).encode();self.send_response(200);self.send_header('Content-Length',str(len(raw)));self.end_headers();self.wfile.write(raw)
 def log_message(self,*args):pass
class Origin(http.server.BaseHTTPRequestHandler):
 def do_GET(self):
  audio=self.path=='/audio';raw=b'x'*(12000 if audio else 8000);self.send_response(200);self.send_header('Content-Type','audio/mpeg' if audio else 'image/png');self.send_header('Content-Length',str(len(raw)));self.end_headers();self.wfile.write(raw)
 def log_message(self,*args):pass
control=http.server.ThreadingHTTPServer(('127.0.0.1',9000),Control);origin=http.server.ThreadingHTTPServer(('127.0.0.1',0),Origin)
for server in [control,origin]:threading.Thread(target=server.serve_forever,daemon=True).start()
with tempfile.TemporaryDirectory() as directory:
 root=pathlib.Path(directory);diag=root/'diag';diag.mkdir(mode=0o700);config=root/'config';config.mkdir();port=27600+os.getpid()%1000;proxy_port=port+1;base=f'http://127.0.0.1:{port}';env=os.environ|{'SB_AUDIO_DIAG_DIR':str(diag),'SB_AUDIO_DIAG_INTERVAL_MS':'250','SB_PROXY_TEST_PORTS':f'{origin.server_port},{origin.server_port}'}
 proxy=subprocess.Popen([sys.argv[2],'--listen',f'127.0.0.1:{proxy_port}'],env=env,stdout=subprocess.DEVNULL,stderr=subprocess.DEVNULL)
 web=subprocess.Popen([sys.argv[1],'--port',str(port),'--web-root',str(ROOT/'native/sbwebserver/web'),'--config-dir',str(config)],env=env,stdout=subprocess.DEVNULL,stderr=subprocess.DEVNULL)
 try:
  for _ in range(100):
   try:socket.create_connection(('127.0.0.1',port),.1).close();socket.create_connection(('127.0.0.1',proxy_port),.1).close();break
   except OSError:time.sleep(.05)
  cookie=m.pair(base,config)
  def get():
   status,body,headers=m.request(base,'/api/audio-diagnostics',cookie);assert status==200;return json.loads(body)
  initial=get();assert not initial['sources']['stream']['available']
  state.update(active=True,generation=1,state='playing');time.sleep(.4);first=get();assert first['session']>0 and first['playback_control']['available'];assert first['sessions'][-1]['station']=='Sveriges R\u00e4dio'
  old=first['session_id'];state['track']['audio']['codec']='aac';time.sleep(.4);changed=get();assert changed['session_id']!=old and changed['sessions'][-2]['stopped_ms']>0
  session=changed['session_id'];state['track']['audio']['codec']='AAC';state['generation']+=1;time.sleep(.4);assert get()['session_id']==session,'Codec case/generation acknowledgement must not duplicate a station session'
  state.update(active=True,state='stopped');time.sleep(.4);stopped=get();assert stopped['sessions'][-1]['stopped_ms']>0
  before=stopped['sources']['proxy']['cumulative']
  for path,size in [('/audio',12000),('/image',8000)]:
   conn=http.client.HTTPConnection('127.0.0.1',proxy_port,timeout=5);conn.request('GET',f'/http/127.0.0.1:{origin.server_port}'+path);res=conn.getresponse();payload=res.read();assert res.status==200 and len(payload)==size,(res.status,len(payload),payload[:160]);conn.close()
  time.sleep(.4);result=get();after=result['sources']['proxy']['cumulative']
  assert after['input_bytes']-before['input_bytes']==20000,(before,after)
  assert after['output_bytes']-before['output_bytes']==20000,(before,after)
  assert after['audio_input_bytes']-before['audio_input_bytes']==12000,(before,after)
  assert after['audio_output_bytes']-before['audio_output_bytes']==12000,(before,after)
  assert len(result['columns'])==len(result['history'][-1])==62
  assert result['history'][-1][31]>=result['history'][-1][21]
  print('PASS native-independent sessions/codec/stop/UTF-8; actual proxy audio and non-audio receive/forward counters; history units/shape and labelled memory fallback')
 finally:
  for child in [web,proxy]:child.terminate();child.wait(timeout=5)
for server in [control,origin]:server.shutdown();server.server_close()
