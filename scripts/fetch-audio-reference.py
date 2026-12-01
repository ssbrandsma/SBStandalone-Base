#!/usr/bin/env python3
"""Fetch official 9.0.2 reference images for offline ABI/container verification.
Never contacts or installs anything on a Squeezebox."""
import argparse,hashlib,io,json,pathlib,time,urllib.request,zipfile
p=argparse.ArgumentParser();p.add_argument('--revision',type=int,default=17160);p.add_argument('--output',type=pathlib.Path,required=True);a=p.parse_args();a.output.mkdir(parents=True,exist_ok=True)
for platform in ['baby','fab4']:
 name=f'{platform}_9.0.2_r{a.revision}.zip';path=a.output/name
 urls=[f'https://downloads.sourceforge.net/project/lmsclients/squeezeos/{name}',f'https://netix.dl.sourceforge.net/project/lmsclients/squeezeos/{name}']
 if not path.exists():
  failures=[]
  for url in urls:
   try:
    request=urllib.request.Request(url,headers={'User-Agent':'StandaloneBase-AudioDiagnostics/2'})
    with urllib.request.urlopen(request,timeout=10) as r:
     chunks=[];total=0;deadline=time.monotonic()+120
     while True:
      if time.monotonic()>deadline:raise TimeoutError('Download exceeded 120 seconds')
      block=r.read1(65536)
      if not block:break
      total+=len(block)
      if total>32*1024*1024:raise ValueError('Archive exceeds limit')
      chunks.append(block)
     data=b''.join(chunks)
    if len(data)>32*1024*1024:raise ValueError('Archive exceeds limit')
    with zipfile.ZipFile(io.BytesIO(data)) as z:assert z.testzip() is None
    path.write_bytes(data);break
   except Exception as error:failures.append(str(error))
  else:raise SystemExit(f'{name}: {failures}')
 data=path.read_bytes();outer=zipfile.ZipFile(io.BytesIO(data));image_name=f'{platform}_9.0.2_r{a.revision}.bin'
 assert len(outer.infolist())<=8 and image_name in outer.namelist()
 image=outer.read(image_name);inner=zipfile.ZipFile(io.BytesIO(image))
 names=inner.namelist();assert names[:3]==['jive.version','board.version','upgrade.md5'] and names[-1]=='root.cramfs' and len(names)==5,names
 assert inner.testzip() is None
 target=a.output/platform;target.mkdir(exist_ok=True)
 hashes={}
 for member in names:
  assert '/' not in member and inner.getinfo(member).file_size<40*1024*1024
  blob=inner.read(member);(target/member).write_bytes(blob);hashes[member]=hashlib.sha256(blob).hexdigest()
 (target/image_name).write_bytes(image)
 ledger=dict(platform=platform,canonical_source=urls[0],outer_sha256=hashlib.sha256(data).hexdigest(),image_sha256=hashlib.sha256(image).hexdigest(),members=hashes,firmware_version=inner.read('jive.version').decode(),scope='Official HTTPS reference; hashes record downloaded bytes, not independent publisher signatures')
 (target/'reference-manifest.json').write_text(json.dumps(ledger,indent=2)+'\n');print(platform,ledger['outer_sha256'],inner.read('root.cramfs')[:4].hex())
