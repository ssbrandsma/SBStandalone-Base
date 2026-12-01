"""Bounded host-only HTTP body captures with exact headers and ICY byte maps.
No device access. Payloads are private local fixtures (radio programme content).
"""
import argparse, concurrent.futures, hashlib, http.client, json, pathlib, ssl, time, urllib.parse

def strip_icy(body, interval):
    audio=bytearray(); blocks=[]; mapping=[]; at=0
    if not interval:return body,[],[{'body_offset':0,'audio_offset':0,'bytes':len(body)}]
    while at<len(body):
        n=min(interval,len(body)-at);mapping.append({'body_offset':at,'audio_offset':len(audio),'bytes':n});audio.extend(body[at:at+n]);at+=n
        if n<interval or at==len(body):break
        length=body[at]*16;end=at+1+length
        blocks.append({'body_offset':at,'audio_offset':len(audio),'length_byte':body[at],'metadata_bytes':length,'complete':end<=len(body),'metadata_hex':body[at+1:min(end,len(body))].hex()})
        at=end
    return bytes(audio),blocks,mapping

class WireFile:
    def __init__(self,f,out):self.f=f;self.out=out
    def read(self,*args):
        b=self.f.read(*args);self.out.write(b);return b
    def readline(self,*args):
        b=self.f.readline(*args);self.out.write(b);return b
    def close(self):self.f.close()
    def __getattr__(self,name):return getattr(self.f,name)
class WireSocket:
    def __init__(self,sock,out):self.sock=sock;self.out=out
    def makefile(self,*args,**kw):return WireFile(self.sock.makefile(*args,**kw),self.out)
    def __getattr__(self,name):return getattr(self.sock,name)

def capture(url,mode,directory,limit):
    directory.mkdir(parents=True,exist_ok=True);hops=[];started=time.monotonic()
    for hop in range(9):
        parts=urllib.parse.urlsplit(url)
        if parts.scheme not in ('http','https') or parts.username or parts.password or parts.query:raise ValueError('Only credential-free fixture URLs are supported')
        conn=(http.client.HTTPSConnection(parts.hostname,parts.port,timeout=20,context=ssl.create_default_context()) if parts.scheme=='https' else http.client.HTTPConnection(parts.hostname,parts.port,timeout=20))
        conn.connect();wire=(directory/f'hop-{hop}.wire').open('wb');conn.sock=WireSocket(conn.sock,wire)
        headers={'User-Agent':'SqueezePlay StandaloneRadio','Accept':'audio/aac','Connection':'close'}
        if mode!='absent':headers['Icy-MetaData']=mode
        conn.request('GET',parts.path or '/',headers=headers);response=conn.getresponse();values=response.getheaders()
        record={'url':url,'request_headers':headers,'status':response.status,'response_headers':values,'http_version':response.version,'http_client_dechunks':response.chunked}
        hops.append(record)
        if response.status in (301,302,303,307,308):
            target=response.getheader('Location');response.close();conn.close();wire.close();url=urllib.parse.urljoin(url,target);continue
        if response.status!=200:raise RuntimeError(record)
        body=bytearray();reads=[]
        while len(body)<limit:
            data=response.read(min(4096,limit-len(body)))
            if not data:break
            reads.append({'end_offset':len(body)+len(data),'elapsed_ms':round((time.monotonic()-started)*1000,3)});body.extend(data)
        response.close();conn.close();wire.close();body=bytes(body)
        (directory/'body.bin').write_bytes(body)
        interval=int(dict((k.lower(),v) for k,v in values).get('icy-metaint','0'));audio,blocks,mapping=strip_icy(body,interval)
        (directory/'audio.aac').write_bytes(audio)
        result={'scope':'Host capture; HTTP transfer framing removed by Python http.client, ICY stripping explicit; not a device decoder-ingress capture','mode':mode,'hops':hops,'body_bytes':len(body),'audio_bytes':len(audio),'body_sha256':hashlib.sha256(body).hexdigest(),'audio_sha256':hashlib.sha256(audio).hexdigest(),'icy_metaint':interval,'metadata_blocks':blocks,'audio_mapping':mapping,'reads':reads,'elapsed_seconds':time.monotonic()-started}
        (directory/'capture.json').write_text(json.dumps(result,indent=2)+'\n');return {k:result[k] for k in ('mode','body_bytes','audio_bytes','icy_metaint','elapsed_seconds')}
    raise RuntimeError('redirect limit')

def main():
    p=argparse.ArgumentParser(description=__doc__);p.add_argument('--url',default='https://edge1.sr.se/p3-aac-320');p.add_argument('--output',type=pathlib.Path,required=True);p.add_argument('--bytes',type=int,default=1048576);a=p.parse_args()
    if not 16384<=a.bytes<=8*1024*1024:p.error('bytes must be 16KiB..8MiB')
    with concurrent.futures.ThreadPoolExecutor(max_workers=3) as pool:
        futures=[pool.submit(capture,a.url,mode,a.output/('metadata-'+mode),a.bytes) for mode in ('absent','0','1')]
        for f in futures:print(json.dumps(f.result()),flush=True)
if __name__=='__main__':main()
