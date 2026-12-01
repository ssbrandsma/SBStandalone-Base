import argparse,json,subprocess,pathlib,hashlib
p=argparse.ArgumentParser();p.add_argument('--decoder',required=True);p.add_argument('--input',action='append',type=pathlib.Path,required=True);p.add_argument('--output',type=pathlib.Path,required=True);a=p.parse_args();results=[]
for source in a.input:
 for block,ring,start in [(4096,0,0),(127,0,0),(8192,0,0),(4096,3145728,3145721),(4096,8191,8187),(17,8191,8187)]:
  result=json.loads(subprocess.check_output([a.decoder,str(source),str(block),str(ring),str(start)],text=True));result.update(file=source.name,sha256=hashlib.sha256(source.read_bytes()).hexdigest());results.append(result)
a.output.parent.mkdir(parents=True,exist_ok=True);a.output.write_text(json.dumps({'scope':'Desktop FDK-AAC 2.0.3 source; exact ADTS/Fill/Decode/conceal order, varied extraction sizes and contiguous ring-boundary reads; no hardware scheduling','results':results},indent=2)+'\n');print(json.dumps(results,indent=2))
