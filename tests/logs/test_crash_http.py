"""Archive/download integration through the real authenticated webserver."""
import os,sys,pathlib,tempfile,subprocess,socket,urllib.parse
from test_logs_http import request,start_server,pair

def main():
 executable,web,helper=sys.argv[1:4]
 with tempfile.TemporaryDirectory() as d:
  root=pathlib.Path(d);source=root/'root';source.mkdir();archive=root/'archive'
  payload=b'watchdog report\n'+b'full report data\n'*40000
  (source/'crashlog.Sample').write_bytes(payload)
  environment=os.environ|{'SB_CRASH_SOURCE_DIR':str(source),'SB_CRASH_ARCHIVE_DIR':str(archive)}
  result=subprocess.run([helper,'archive-crashlogs'],env=environment,capture_output=True)
  assert result.returncode==0,result.stderr
  report=next(archive.iterdir());assert report.read_bytes()==payload
  secret=root/'private';secret.write_text('do not serve')
  (archive/'crashlog.link.txt').symlink_to(secret)
  os.link(secret,archive/'crashlog.hard.txt')
  (archive/'crashlog.directory').mkdir()
  messages=root/'messages';messages.write_text('test\n');dmesg=root/'dmesg';dmesg.write_text('test\n');boot=root/'boot';boot.write_text('fixture')
  sock=socket.socket();sock.bind(('127.0.0.1',0));port=sock.getsockname()[1];sock.close()
  os.environ['SB_CRASH_ARCHIVE_DIR']=str(archive)
  process=start_server(executable,web,root,messages,dmesg,boot,port);base=f'http://127.0.0.1:{port}'
  try:
   assert request(base,'/api/logs/crashlogs')[0]==401
   query='/api/logs/crashlogs/download?'+urllib.parse.urlencode({'file':report.name})
   assert request(base,query)[0]==401
   cookie=pair(base,root/'config')
   import json
   status,data,_=request(base,'/api/logs/crashlogs',cookie)
   files=json.loads(data)['files'];assert status==200 and len(files)==1,files
   assert files[0]['name']==report.name and files[0]['size']==len(payload)
   status,data,headers=request(base,query,cookie);assert status==200 and data==payload
   assert 'attachment' in headers['Content-Disposition'] and report.name in headers['Content-Disposition']
   assert headers['Cache-Control']=='no-store'
   status,data,_=request(base,query,cookie,headers={'Range':'bytes=7-20'});assert status==206 and data==payload[7:21]
   for name in ['../private','/etc/passwd','crashlog.Sample\x00ignored']:
    assert request(base,'/api/logs/crashlogs/download?'+urllib.parse.urlencode({'file':name}),cookie)[0]==400
   for name in ['crashlog.link.txt','crashlog.hard.txt','crashlog.directory']:
    assert request(base,'/api/logs/crashlogs/download?'+urllib.parse.urlencode({'file':name}),cookie)[0]==404
   assert secret.read_text()=='do not serve' and report.read_bytes()==payload
   print('Authenticated archive listing, exact streaming/Range download, traversal/link refusal passed')
  finally:
   process.terminate();process.wait(timeout=5)
if __name__=='__main__':main()
