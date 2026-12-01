#!/usr/bin/env python3
"""Offline exact-body TLS origin -> actual proxy A/B. Never contacts a device."""
import argparse,hashlib,http.client,http.server,json,os,pathlib,socket,ssl,subprocess,tempfile,threading,time
ROOT=pathlib.Path(__file__).resolve().parents[2]
def sha(b):return hashlib.sha256(b).hexdigest()
def main():
 p=argparse.ArgumentParser(description=__doc__);p.add_argument('--captures',type=pathlib.Path,required=True);p.add_argument('--deployed-proxy',type=pathlib.Path,required=True);p.add_argument('--corrected-proxy',type=pathlib.Path,required=True);p.add_argument('--output',type=pathlib.Path,required=True);a=p.parse_args();a.output.mkdir(parents=True,exist_ok=True)
 captures={m:json.loads((a.captures/('metadata-'+m)/'capture.json').read_text()) for m in ['1','0','absent']};bodies={m:(a.captures/('metadata-'+m)/'body.bin').read_bytes() for m in captures};observed=[];results=[]
 class Origin(http.server.BaseHTTPRequestHandler):
  def do_GET(self):
   observed.append({'path':self.path,'icy_request':self.headers.get('Icy-MetaData')});parts=self.path.split('/');mode=parts[-1];chunked='chunked' in parts;redirect='redirect' in parts
   if redirect:
    self.wfile.write(('HTTP/1.1 302 Found\r\nLocation: https://127.0.0.1:'+str(self.server.server_port)+'/'+('chunked' if chunked else 'plain')+'/'+mode+'\r\nicy-metaint: 7\r\nContent-Length: 0\r\nConnection: close\r\n\r\n').encode());return
   self.wfile.write(b'HTTP/1.1 200 OK\r\n')
   for k,v in captures[mode]['hops'][-1]['response_headers']:
    if k.lower() not in ('content-length','transfer-encoding'):self.wfile.write((k+': '+v+'\r\n').encode('iso-8859-1'))
   body=bodies[mode]
   if chunked:self.wfile.write(b'Transfer-Encoding: chunked\r\nTrailer: X-Fixture-End\r\n\r\n')
   else:self.wfile.write(('Content-Length: '+str(len(body))+'\r\n\r\n').encode())
   if not chunked:self.wfile.write(body)
   else:
    at=0;i=0
    while at<len(body):
     n=min([17,4096,127,8192][i%4],len(body)-at);self.wfile.write((hex(n)[2:]+';fixture=1\r\n').encode()+body[at:at+n]+b'\r\n');at+=n;i+=1
    self.wfile.write(b'0\r\nX-Fixture-End: yes\r\n\r\n')
   self.close_connection=True
  def log_message(self,*args):pass
 with tempfile.TemporaryDirectory() as tmp:
  tmp=pathlib.Path(tmp);subprocess.run(['openssl','req','-x509','-newkey','rsa:2048','-nodes','-days','1','-subj','/CN=localhost','-keyout',str(tmp/'key.pem'),'-out',str(tmp/'cert.pem')],check=True,stdout=subprocess.DEVNULL,stderr=subprocess.DEVNULL)
  server=http.server.ThreadingHTTPServer(('127.0.0.1',0),Origin);ctx=ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER);ctx.load_cert_chain(tmp/'cert.pem',tmp/'key.pem');server.socket=ctx.wrap_socket(server.socket,server_side=True);threading.Thread(target=server.serve_forever,daemon=True).start()
  try:
   for label,binary in [('deployed',a.deployed_proxy),('corrected',a.corrected_proxy)]:
    with socket.socket() as sock:sock.bind(('127.0.0.1',0));port=sock.getsockname()[1]
    command=['qemu-arm','-cpu','arm926',str(binary)] if binary.read_bytes()[18:20]==b'\x28\x00' else [str(binary)]
    env=os.environ|{'SB_AUDIO_DIAG_DISABLED':'1'}
    with (a.output/(label+'.stderr')).open('wb') as log:
     child=subprocess.Popen(command+['--listen','127.0.0.1:'+str(port)],env=env,stdout=log,stderr=log)
     try:
      for _ in range(100):
       if child.poll() is not None:raise RuntimeError('proxy exited')
       try:socket.create_connection(('127.0.0.1',port),.1).close();break
       except OSError:time.sleep(.03)
      for mode in ['1','absent','0']:
       for route in ['plain','chunked','redirect/plain','redirect/chunked']:
        start=len(observed);c=http.client.HTTPConnection('127.0.0.1',port,timeout=30);headers={'User-Agent':'SqueezePlay StandaloneRadio','Accept':'audio/aac'}
        if mode!='absent':headers['Icy-MetaData']=mode
        c.request('GET',f'/https/127.0.0.1:{server.server_port}/{route}/{mode}',headers=headers);r=c.getresponse();body=r.read();response_headers=r.getheaders();status=r.status;c.close();h=dict((k.lower(),v) for k,v in response_headers)
        assert status==200 and body==bodies[mode],(label,mode,route,status,len(body));assert 'transfer-encoding' not in h and 'trailer' not in h
        assert all(x['icy_request']==(None if mode=='absent' else mode) for x in observed[start:])
        expected=16384 if label=='corrected' and mode=='1' else 0;assert int(h.get('icy-metaint','0'))==expected,(label,mode,route,h)
        directory=a.output/label/mode/route.replace('/','-');directory.mkdir(parents=True,exist_ok=True);(directory/'body.bin').write_bytes(body)
        record={'proxy':label,'mode':mode,'route':route,'status':status,'response_headers':response_headers,'upstream_requests':observed[start:],'body_bytes':len(body),'body_sha256':sha(body),'body_equal_upstream':True,'decoder_filter_metaint':expected,'transfer_framing_removed':True};(directory/'result.json').write_text(json.dumps(record,indent=2)+'\n');results.append(record)
     finally:child.terminate();child.wait(timeout=10)
  finally:server.shutdown();server.server_close()
 result={'scope':'Offline TLS fixture replays exact captured SR headers/body through saved deployed ARM executable and corrected proxy. Redirect/chunking are explicit transport fixtures, not observed live SR framing. No device contacted.','proxies':{label:{'file':str(binary),'sha256':sha(binary.read_bytes())} for label,binary in [('deployed',a.deployed_proxy),('corrected',a.corrected_proxy)]},'cases':results};(a.output/'results.json').write_text(json.dumps(result,indent=2)+'\n');print(json.dumps({'cases_passed':len(results),'deployed_icy_header_lost':True,'corrected_icy_header_preserved':True,'body_identical_all_routes':True}))
if __name__=='__main__':main()
