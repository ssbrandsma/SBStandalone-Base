#!/usr/bin/env python3
"""Observe real pipeline telemetry; optional existing preset selection.
Never requests framebuffer images, changes presets, restarts services or reboots.
Use a private file containing an existing authenticated Cookie header value.
"""
import argparse,json,pathlib,time,urllib.request,urllib.parse

def main():
 p=argparse.ArgumentParser(description=__doc__);p.add_argument('--base-url',required=True);p.add_argument('--cookie-file',type=pathlib.Path,required=True);p.add_argument('--preset',type=int,choices=range(1,7));p.add_argument('--expected-name');p.add_argument('--seconds',type=int,default=30);p.add_argument('--output',type=pathlib.Path,required=True);a=p.parse_args()
 if not 5<=a.seconds<=86400:p.error('seconds must be 5..86400')
 url=urllib.parse.urlsplit(a.base_url)
 if url.username or url.password or url.query or url.fragment:p.error('base URL cannot contain credentials, query or fragment')
 cookie=a.cookie_file.read_text().strip();calls=[]
 def request(path,body=None):
  calls.append(path.split('?',1)[0]);data=json.dumps(body).encode() if body is not None else None
  req=urllib.request.Request(a.base_url.rstrip('/')+path,data=data,headers={'Cookie':cookie,'Content-Type':'application/json'})
  with urllib.request.urlopen(req,timeout=40) as response:return json.load(response)
 if a.preset:
  request('/api/remote/session',{'client':'audio-pipeline-observer','source':'fb0'})
  request('/api/remote/input',{'client':'audio-pipeline-observer','control':'preset_'+str(a.preset),'phase':'short','sequence':int(time.monotonic()*1000)%4000000000+1})
  time.sleep(8)
 a.output.mkdir(parents=True,exist_ok=True);start=time.monotonic();cursor=0;snapshots=[]
 with (a.output/'samples.jsonl').open('w',encoding='utf-8') as file:
  while time.monotonic()-start<a.seconds:
   sample=request('/api/audio-diagnostics?since_ms='+str(cursor));cursor=max(cursor,sample['monotonic_ms'])
   if a.expected_name and a.expected_name.casefold() not in sample.get('playback_control',{}).get('station','').casefold():raise RuntimeError('Preset did not select the expected station; no further control action was sent')
   snapshots.append(sample);file.write(json.dumps(sample)+'\n');file.flush();time.sleep(2)
 report=request('/api/audio-diagnostics/report');(a.output/'report.json').write_text(json.dumps(report,indent=2)+'\n',encoding='utf-8')
 first,last=snapshots[0],snapshots[-1];summary={'executed':True,'scope':'Actual device telemetry; no listening/audibility or extended stability qualification','preset':a.preset,'seconds':time.monotonic()-start,'snapshots':len(snapshots),'screenshots_requested':False,'service_restarts':False,'http_endpoints':sorted(set(calls)),'rates_from_cumulative_counters':{}}
 f=first.get('pipeline_flow',{}).get('sources',{}).get('output',{});l=last.get('pipeline_flow',{}).get('sources',{}).get('output',{})
 if f.get('available') and l.get('available') and f['pid']==l['pid'] and l['observed_ms']>f['observed_ms']:
  elapsed=(l['observed_ms']-f['observed_ms'])/1000
  for field in ['consumed_frames','alsa_submitted_frames','alsa_accepted_frames','callbacks','planned_silence_frames','missing_silence_frames','discarded_frames']:
   before=f['metrics'][field];after=l['metrics'][field]
   summary['rates_from_cumulative_counters'][field]=(after['value']-before['value'])/elapsed if before['state']=='valid' and after['state']=='valid' and after['value']>=before['value'] else None
  summary['configured_sample_rate']=l['metrics']['sample_rate']
  summary['accounting_residual_samples']=[v.get('pipeline_flow',{}).get('sources',{}).get('output',{}).get('accounting_residual_frames') for v in snapshots]
 (a.output/'summary.json').write_text(json.dumps(summary,indent=2)+'\n',encoding='utf-8');print(json.dumps(summary,indent=2))
if __name__=='__main__':main()
