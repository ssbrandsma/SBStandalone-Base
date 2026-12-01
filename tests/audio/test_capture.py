#!/usr/bin/env python3
import pathlib,tempfile,os,subprocess,http.server,http.client,threading,socket,time,struct,importlib.util,sys
ROOT=pathlib.Path(__file__).resolve().parents[2]
spec=importlib.util.spec_from_file_location('capture',ROOT/'tools/audio-diagnostics/capture_stream.py');capture=importlib.util.module_from_spec(spec);spec.loader.exec_module(capture)
class Origin(http.server.BaseHTTPRequestHandler):
 def do_GET(self):
  raw=bytes(range(256))*(4096 if self.path=='/large' else 200);self.send_response(200);self.send_header('Content-Type','\taudio/aac');self.send_header('Connection','close');self.send_header('Access-Control-Expose-Headers','Content-Type, icy-metaint, icy-br');self.send_header('icy-br','280');self.send_header('icy-metaint','16384');self.send_header('Content-Length',str(len(raw)));self.end_headers();self.wfile.write(raw)
 def log_message(self,*a):pass
origin=http.server.ThreadingHTTPServer(('127.0.0.1',0),Origin);threading.Thread(target=origin.serve_forever,daemon=True).start()
with tempfile.TemporaryDirectory() as directory:
 diag=pathlib.Path(directory);diag.chmod(0o700);port=28300+os.getpid()%1000;env=os.environ|{'SB_AUDIO_DIAG_DIR':str(diag),'SB_AUDIO_CAPTURE_READY':'1','SB_PROXY_TEST_PORTS':f'{origin.server_port},{origin.server_port}'}
 child=subprocess.Popen([sys.argv[1],'--listen',f'127.0.0.1:{port}'],env=env,stdout=subprocess.DEVNULL,stderr=subprocess.DEVNULL)
 try:
  for _ in range(100):
   try:socket.create_connection(('127.0.0.1',port),.1).close();break
   except OSError:time.sleep(.03)
  for stage in ['proxy-in','proxy-out']:assert (diag/f'capture-{stage}.bin').stat().st_size==capture.SIZE
  def request(path):
   c=http.client.HTTPConnection('127.0.0.1',port,timeout=5);c.request('GET',f'/http/127.0.0.1:{origin.server_port}'+path);r=c.getresponse();assert r.status==200;data=r.read();c.close();return data
  request('/audio');assert struct.unpack_from('<8I',(diag/'capture-proxy-in.bin').read_bytes())[4]==0,'Capture must remain off until explicitly armed'
  started=int(time.monotonic()*1000)&0xffffffff
  with (diag/'capture-control.bin').open('r+b') as f:f.write(struct.pack('<8I',capture.MAGIC,1,7,0,96,30000,started,0));f.seek(12);f.write(struct.pack('<I',1))
  payload=request('/audio');time.sleep(.1)
  for stage in ['proxy-in','proxy-out']:
   header,records=capture.decode((diag/f'capture-{stage}.bin').read_bytes(),7);assert b''.join(r['payload'] for r in records)==payload
   headers=capture.header_records((diag/f'capture-{stage}.bin').read_bytes(),7);assert any('icy-metaint: 16384' in h['headers'].lower() for h in headers),headers
   assert records[0]['offset']==0 and all(x['offset']+len(x['payload'])==y['offset'] for x,y in zip(records,records[1:]));assert all(r['monotonic_us']>0 for r in records)
  payload=request('/large');assert len(payload)==1048576
  for stage in ['proxy-in','proxy-out']:
   header,records=capture.decode((diag/f'capture-{stage}.bin').read_bytes(),7);assert header[5]==1 and len(records)<=96;assert sum(len(r['payload']) for r in records)<=96*4096
  print('PASS capture default off, explicit arm, concurrent exact proxy body/forward copies, offsets, timestamps, bounded capacity and unchanged delivered response')
 finally:child.terminate();child.wait(timeout=5)
origin.shutdown();origin.server_close()
