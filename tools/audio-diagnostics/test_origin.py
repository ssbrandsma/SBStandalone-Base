#!/usr/bin/env python3
"""Controlled local origin: known tone, network gaps, optional ICY title.
This is a test origin, never a source of production diagnostic measurements."""
import argparse,http.server,json,pathlib,threading,time,urllib.parse
p=argparse.ArgumentParser();p.add_argument('--fixtures',type=pathlib.Path,required=True);p.add_argument('--bind',default='0.0.0.0');p.add_argument('--port',type=int,default=18765);a=p.parse_args()
manifest=json.loads((a.fixtures/'fixtures.json').read_text())
class Handler(http.server.BaseHTTPRequestHandler):
 def do_GET(self):
  parsed=urllib.parse.urlsplit(self.path);query=urllib.parse.parse_qs(parsed.query);name=parsed.path.lstrip('/')
  if name not in ('tone.aac','tone.mp3','corrupt.aac','corrupt.mp3'):self.send_error(404);return
  data=(a.fixtures/name).read_bytes();duration=float(manifest['tone.'+name.rsplit('.',1)[1]]['ffprobe']['format']['duration']);rate=len(data)/duration
  gap_at=max(0,min(float(query.get('pause_at',[30])[0]),86400));gap_for=max(0,min(float(query.get('pause_for',[0])[0]),60));title=query.get('title',[''])[0][:240]
  icy=bool(title and self.headers.get('Icy-MetaData')=='1');self.send_response(200);self.send_header('Content-Type','audio/aac' if name.endswith('.aac') else 'audio/mpeg');self.send_header('Connection','close')
  if icy:self.send_header('icy-metaint','4096')
  self.end_headers();start=time.monotonic();sent=0;gap_done=False;offset=0;icy_left=4096
  try:
   while True:
    elapsed=time.monotonic()-start
    if not gap_done and gap_for and elapsed>=gap_at:time.sleep(gap_for);start+=gap_for;gap_done=True
    size=min(1024,len(data)-offset,icy_left if icy else 1024);chunk=data[offset:offset+size];self.wfile.write(chunk);self.wfile.flush();sent+=size;offset=(offset+size)%len(data)
    if icy:
     icy_left-=size
     if not icy_left:
      metadata=("StreamTitle='"+title.replace("'",'')+"';").encode()[:4080];blocks=(len(metadata)+15)//16;self.wfile.write(bytes([blocks])+metadata.ljust(blocks*16,b'\0'));icy_left=4096
    delay=sent/rate-(time.monotonic()-start)
    if delay>0:time.sleep(min(delay,1))
  except (BrokenPipeError,ConnectionResetError):pass
 def log_message(self,format,*args):print('test-origin:',format%args)
print(f'Test origin http://{a.bind}:{a.port}/tone.aac ; append ?pause_at=30&pause_for=5 for an intentional gap')
http.server.ThreadingHTTPServer((a.bind,a.port),Handler).serve_forever()
