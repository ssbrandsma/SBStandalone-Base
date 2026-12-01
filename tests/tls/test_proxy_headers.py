#!/usr/bin/env python3
"""Lightweight proxy header/ICY regression; synthetic local HTTP, no audio runtime."""
import http.client,http.server,os,pathlib,socket,ssl,subprocess,sys,tempfile,threading,time
BODY=bytes(range(256))*257
seen=[]
class Origin(http.server.BaseHTTPRequestHandler):
 def do_GET(self):
  mode=self.path.rsplit('/',1)[-1];seen.append((self.path,self.headers.get('Icy-MetaData'),self.headers.get('X-Request-Hop'),self.headers.get('X-Request-Hop-2'),self.headers.get('X-Request-Keep')))
  if '/redirect/' in self.path:
   self.send_response(302);self.send_header('Location',self.path.replace('/redirect/','/'));self.send_header('icy-metaint','7');self.send_header('Content-Length','0');self.end_headers();return
  chunked='/chunked/' in self.path;nominate='/nominate/' in self.path
  self.send_response(200)
  self.send_header('Connection',' close , X-Hop-A  ,\tX-Hop-B \t')
  self.send_header('Access-Control-Expose-Headers','Content-Type, icy-metaint, icy-br, X-End-To-End')
  self.send_header('cOnNeCtIoN','x-HOP-c'+(', ICY-METAINT' if nominate else ''))
  self.send_header('Content-Type','audio/aac');self.send_header('icy-br','320')
  if mode=='1':self.send_header('icy-metaint','16384')
  for name in ['X-Hop-A','X-Hop-B','X-Hop-C','X-End-To-End']:self.send_header(name,'preserved-body')
  if chunked:self.send_header('Transfer-Encoding','chunked');self.send_header('Trailer','X-End-Trailer')
  else:self.send_header('Content-Length',str(len(BODY)))
  self.end_headers()
  if chunked:
   at=0;i=0
   while at<len(BODY):
    n=min([17,127,4096][i%3],len(BODY)-at);self.wfile.write((hex(n)[2:]+';x=1\r\n').encode()+BODY[at:at+n]+b'\r\n');at+=n;i+=1
   self.wfile.write(b'0\r\nX-End-Trailer: yes\r\n\r\n')
  else:self.wfile.write(BODY)
 def log_message(self,*args):pass
temporary=tempfile.TemporaryDirectory(prefix='sb-proxy-headers-');folder=pathlib.Path(temporary.name)
subprocess.run(['openssl','req','-x509','-newkey','rsa:2048','-nodes','-days','1','-subj','/CN=localhost','-keyout',str(folder/'key.pem'),'-out',str(folder/'cert.pem')],check=True,stdout=subprocess.DEVNULL,stderr=subprocess.DEVNULL)
server=http.server.ThreadingHTTPServer(('127.0.0.1',0),Origin);tls=ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER);tls.load_cert_chain(folder/'cert.pem',folder/'key.pem');server.socket=tls.wrap_socket(server.socket,server_side=True);threading.Thread(target=server.serve_forever,daemon=True).start()
with socket.socket() as s:s.bind(('127.0.0.1',0));port=s.getsockname()[1]
child=subprocess.Popen([sys.argv[1],'--listen','127.0.0.1:'+str(port)],env=os.environ|{'SB_PROXY_TEST_PORTS':f'{server.server_port},{server.server_port}'},stdout=subprocess.DEVNULL,stderr=subprocess.DEVNULL)
try:
 for _ in range(100):
  if child.poll() is not None:raise RuntimeError('proxy exited')
  try:socket.create_connection(('127.0.0.1',port),.1).close();break
  except OSError:time.sleep(.03)
 count=0
 for mode in ['absent','0','1']:
  for route in ['plain','chunked','redirect/plain','redirect/chunked','nominate']:
   start=len(seen);s=socket.create_connection(('127.0.0.1',port),5)
   # Raw request retains duplicate fields and optional whitespace.
   request=f'GET /https/127.0.0.1:{server.server_port}/{route}/{mode} HTTP/1.1\r\nHost: localhost\r\nConnection: close, X-Request-Hop \t\r\nAccess-Control-Expose-Headers: x, Icy-MetaData\r\ncOnNeCtIoN: x-request-hop-2\r\nX-Request-Hop: remove\r\nX-Request-Hop-2: remove\r\nX-Request-Keep: retain\r\n'
   if mode!='absent':request+='Icy-MetaData: '+mode+'\r\n'
   s.sendall((request+'\r\n').encode());r=http.client.HTTPResponse(s);r.begin();data=r.read();headers={k.lower():v for k,v in r.getheaders()};assert r.status==200 and data==BODY,(route,mode,r.status,len(data))
   assert headers.get('icy-br')=='320' and headers.get('x-end-to-end')=='preserved-body'
   assert headers.get('icy-metaint')==('16384' if mode=='1' and route!='nominate' else None),(route,mode,headers)
   assert all(k not in headers for k in ['x-hop-a','x-hop-b','x-hop-c','transfer-encoding','trailer','x-end-trailer'])
   assert seen[start:] and all(x[1:]==(None if mode=='absent' else mode,None,None,'retain') for x in seen[start:]),seen[start:]
   r.close();s.close();count+=1
 print(f'PASS {count} local proxy cases: CRLF, commas/OWS/case, repeated Connection request/response fields, CORS/ICY, legitimate hop nominations, redirect, chunk extensions/trailer, unchanged body, metadata absent/0/1')
finally:child.terminate();child.wait(timeout=5);server.shutdown();server.server_close();temporary.cleanup()
