#!/usr/bin/env python3
"""Offline exact embedded-library AAC A/B; no network or device operations."""
import argparse,hashlib,json,pathlib,subprocess

def digest(path):
 h=hashlib.sha256()
 with path.open('rb') as f:
  for b in iter(lambda:f.read(1024*1024),b''):h.update(b)
 return h.hexdigest()
def main():
 p=argparse.ArgumentParser(description=__doc__)
 for name in ['captures','proxy-replay','decoder','icy-filter','sysroot','device-lib','output']:p.add_argument('--'+name,type=pathlib.Path,required=True)
 a=p.parse_args();a.output.mkdir(parents=True,exist_ok=True)
 command=['qemu-arm','-cpu','arm926','-L',str(a.sysroot),'-E','LD_LIBRARY_PATH='+':'.join(map(str,[a.device_lib,a.sysroot/'usr/lib',a.sysroot/'lib']))]
 capture=json.loads((a.captures/'metadata-1/capture.json').read_text());raw=a.captures/'metadata-1/body.bin';clean=a.captures/'metadata-1/audio.aac';filter_results=[]
 for proxy,interval in [('deployed',0),('corrected',capture['icy_metaint'])]:
  source=a.proxy_replay/proxy/'1/plain/body.bin';assert source.read_bytes()==raw.read_bytes()
  for block in [127,4096]:
   for offset in [0,3145721]:
    path=a.output/f'{proxy}-ingress-{block}-{offset}.aac';data=json.loads(subprocess.check_output(command+[str(a.icy_filter),str(source),str(path),str(block),str(offset),str(interval)],text=True));expected=clean if interval else raw
    assert path.read_bytes()==expected.read_bytes(),(proxy,block,offset)
    filter_results.append({'proxy':proxy,'input_block_bytes':block,'fifo_initial_offset':offset,'icy_metaint':interval,'input_sha256':digest(source),'output_sha256':digest(path),'expected_audio_match':bool(interval),'native_result':data})
 inputs={'direct_upstream_raw':raw,'independently_stripped':clean,'metadata_absent':a.captures/'metadata-absent/body.bin','metadata_zero':a.captures/'metadata-0/body.bin','deployed_proxy_decoder_ingress':a.output/'deployed-ingress-4096-0.aac','corrected_proxy_decoder_ingress':a.output/'corrected-ingress-4096-0.aac','corrected_proxy_without_required_strip':a.proxy_replay/'corrected/1/plain/body.bin'}
 profiles=[(4096,0,0),(127,0,0),(17,0,0),(4096,3145728,3145721),(4096,8191,8187)];results=[]
 for label,source in inputs.items():
  for block,ring,start in profiles if label in ['direct_upstream_raw','independently_stripped'] else profiles[:1]:
   name=f'{label}-{block}-{ring}-{start}';pcm=a.output/(name+'.pcm');events=a.output/(name+'.events.jsonl')
   result=json.loads(subprocess.check_output(command+[str(a.decoder),str(source),str(pcm),str(events),str(block),str(ring),str(start),'unchanged-native-callback'],text=True))
   result.update(case=label,input_sha256=digest(source),pcm_sha256=digest(pcm),pcm_bytes=pcm.stat().st_size,events_file=events.name,pcm_file=pcm.name,fifo_initial_offset=start)
   assert result['sample_rate']==48000 and result['frames']*8==result['pcm_bytes']
   if label in ['independently_stripped','metadata_absent','metadata_zero','corrected_proxy_decoder_ingress']:assert result['sync_errors']==result['corrupt_warnings']==0,result
   else:assert result['sync_errors']>0 and result['corrupt_warnings']>0,result
   results.append(result);print(json.dumps(result),flush=True)
 baseline=next(r for r in results if r['case']=='direct_upstream_raw' and r['block_bytes']==4096 and not r['ring_bytes']);fixed=next(r for r in results if r['case']=='independently_stripped' and r['block_bytes']==4096 and not r['ring_bytes'])
 for r in results:
  if r['case'] in ['deployed_proxy_decoder_ingress','corrected_proxy_without_required_strip']:assert all(r[k]==baseline[k] for k in ['input_sha256','pcm_sha256','frames','sync_errors','corrupt_warnings'])
  if r['case']=='corrected_proxy_decoder_ingress':assert all(r[k]==fixed[k] for k in ['input_sha256','pcm_sha256','frames','sync_errors','corrupt_warnings'])
 for r in results:
  if r['case']=='independently_stripped':
   left=(a.output/r['pcm_file']).read_bytes();right=(a.output/fixed['pcm_file']).read_bytes();assert left[:min(len(left),len(right))]==right[:min(len(left),len(right))];r['clean_pcm_common_prefix_identical_across_block_profiles']=True
 report={'scope':'Actual saved device FDK library under ARM926 QEMU and unchanged native decode_aac.c callback with a test PCM sink. Native FIFO ICY filter compiled from matching baseline. No physical decoder-ingress capture, ALSA, wall-clock scheduling or audibility qualification.','provenance':{'decoder_sha256':digest(a.decoder),'icy_filter_sha256':digest(a.icy_filter),'device_library_sha256':digest(a.device_lib/'libfdk-aac.so.2'),'capture_body_sha256':digest(raw)},'filter_cases':filter_results,'decoder_cases':results}
 (a.output/'results.json').write_text(json.dumps(report,indent=2)+'\n')
if __name__=='__main__':main()
