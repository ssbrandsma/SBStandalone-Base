#!/usr/bin/env python3
"""Read-only hardware qualification observer. Runs only for an explicit target.
It never installs firmware, changes stream/CPU settings, or restarts services.
Use the documented phase setup; optional Playwright owns an isolated browser.
"""
import argparse,json,os,pathlib,re,ssl,time,urllib.parse,urllib.request
REMOTE=r'''printf 'UPTIME ';cat /proc/uptime
printf 'CPU ';head -n 1 /proc/stat
printf 'MEM\n';cat /proc/meminfo
for s in /proc/[0-9]*/stat;do
 read pid comm rest < "$s" || continue
 case "$comm" in '(jive)'|'(jive_alsa)'|'(sbproxy)'|'(sbbase'*|'(sbwebserver'*)
 printf 'PROC ';cat "$s"
 grep -E '^(VmRSS|VmHWM|VmLck):' "/proc/$pid/status" 2>/dev/null || :
 tr '\000' '\n' < "/proc/$pid/environ" | grep '^SB_AUDIO_DIAG_' | sed 's/^/CONFIG /' || :
 esac
done'''
def parse(text):
 result={'processes':[]};current=None
 for line in text.splitlines():
  if line.startswith('UPTIME '):result['uptime_seconds']=float(line.split()[1])
  elif line.startswith('CPU '):result['cpu_ticks']=list(map(int,line.split()[2:10]))
  elif line.startswith('MemAvailable:'):result['available_kib']=int(line.split()[1])
  elif line.startswith('MemFree:'):result['free_kib']=int(line.split()[1])
  elif line.split(':',1)[0] in ['Buffers','Cached','SReclaimable','Shmem','MemTotal']:result[line.split(':',1)[0]]=int(line.split()[1])
  elif current and line.startswith('CONFIG '):
   key,_,value=line[7:].partition('=');current.setdefault('diagnostics_env',{})[key]=value
  elif line.startswith('PROC '):
   stat=line[5:];fields=stat[stat.rfind(')')+2:].split();current=dict(pid=int(stat.split()[0]),name=stat[stat.find('(')+1:stat.rfind(')')],user_ticks=int(fields[11]),system_ticks=int(fields[12]),start_ticks=int(fields[19]));result['processes'].append(current)
  elif current and line.startswith(('VmRSS:','VmHWM:','VmLck:')):current[line.split(':')[0].lower()+'_kib']=int(line.split()[1])
 result.setdefault('available_kib',None);result['reclaimable_estimate_kib']=max(result.get('free_kib',0),min(result.get('MemTotal',1<<60),result.get('free_kib',0)+result.get('Buffers',0)+result.get('Cached',0)+result.get('SReclaimable',0)-result.get('Shmem',0)));return result

def main():
 p=argparse.ArgumentParser(description=__doc__);p.add_argument('--host',required=True);p.add_argument('--user',default='root');p.add_argument('--ssh-port',type=int,default=22);p.add_argument('--ssh-key');p.add_argument('--base-url',required=True);p.add_argument('--cookie-file',type=pathlib.Path,required=True);p.add_argument('--ca-file');p.add_argument('--mode',choices=['disabled','enabled-disconnected','enabled-other-page','enabled-audio-page','export-during-playback'],required=True);p.add_argument('--seconds',type=int,default=60);p.add_argument('--browser',action='store_true');p.add_argument('--browser-channel',choices=['chrome','msedge','chromium']);p.add_argument('--output',type=pathlib.Path,required=True);a=p.parse_args()
 if not 1<=a.seconds<=86400:p.error('seconds must be 1..86400')
 u=urllib.parse.urlsplit(a.base_url)
 if u.username or u.password or u.query or u.fragment:p.error('base URL must not contain credentials/query/fragment')
 if a.mode in ['enabled-other-page','enabled-audio-page','export-during-playback'] and not a.browser:p.error('Use --browser so page state is observed, rather than assumed')
 import paramiko
 ssh=paramiko.SSHClient();ssh.load_system_host_keys();ssh.set_missing_host_key_policy(paramiko.RejectPolicy());ssh.connect(a.host,port=a.ssh_port,username=a.user,key_filename=a.ssh_key,password=os.getenv('SB_SSH_PASSWORD'),timeout=10)
 cookie=a.cookie_file.read_text().strip();context=ssl.create_default_context(cafile=a.ca_file);a.output.mkdir(parents=True,exist_ok=True)
 def get(path):
  with urllib.request.urlopen(urllib.request.Request(a.base_url.rstrip('/')+path,headers={'Cookie':cookie}),context=context,timeout=20) as response:return json.load(response)
 before=get('/api/audio-diagnostics/report');monitor=get('/api/monitor/snapshot');hz=monitor['clock_ticks_per_second']
 if before['enabled']!=(a.mode!='disabled'):raise SystemExit('Configure diagnostics in all processes and restart before measuring this mode')
 browser=manager=page=None
 if a.browser:
  from playwright.sync_api import sync_playwright
  manager=sync_playwright().start();browser=manager.chromium.launch(channel=a.browser_channel);ctx=browser.new_context()
  ctx.add_cookies([{'name':v.split('=',1)[0].strip(),'value':v.split('=',1)[1].strip(),'url':a.base_url} for v in cookie.split(';') if '=' in v]);page=ctx.new_page();page.goto(a.base_url);page.wait_for_load_state('networkidle');page.locator('#app .card').first.wait_for()
  if a.mode in ['enabled-audio-page','export-during-playback']:page.locator('[data-page="audio-diagnostics"]').click();page.locator('#audio-status').wait_for()
  else:page.locator('[data-page="overview"]').click()
 previous=None;count=0;max_rss={};max_hwm={};cpu_sum={};cpu_counts={};export_time=None;cpu_intervals=0;system_cpu=[];free_memory=[];estimates=[]
 try:
  with (a.output/'samples.jsonl').open('w') as output:
   start=time.monotonic()
   while time.monotonic()-start<a.seconds:
    _,stdout,stderr=ssh.exec_command(REMOTE,timeout=10);raw=stdout.read(65537);error=stderr.read(4096)
    if len(raw)>65536:raise RuntimeError('Remote observation exceeded its bound')
    sample=parse(raw.decode(errors='replace'));
    for row in sample['processes']:
     disabled='SB_AUDIO_DIAG_DISABLED' in row.get('diagnostics_env',{});assert disabled==(a.mode=='disabled'),f'Producer/collector mode mismatch: {row["name"]}'
    free_memory.append(sample.get('free_kib'));estimates.append(sample.get('reclaimable_estimate_kib'));sample['observer_monotonic_seconds']=time.monotonic()-start
    if error:sample['observation_error']=error.decode(errors='replace')
    if previous:
     ticks=sample['cpu_ticks'];last_ticks=previous['cpu_ticks'];total=sum(ticks)-sum(last_ticks);idle=ticks[3]+ticks[4]-last_ticks[3]-last_ticks[4];
     if total>0:sample['system_cpu_percent']=100*(total-idle)/total;system_cpu.append(sample['system_cpu_percent'])
     delta=sample['uptime_seconds']-previous['uptime_seconds'];old={r['pid']:r for r in previous['processes']}
     for row in sample['processes']:
      last=old.get(row['pid']);row['cpu_percent_one_core']=None
      if last and last['start_ticks']==row['start_ticks'] and delta>0:
       ticks=row['user_ticks']+row['system_ticks']-last['user_ticks']-last['system_ticks'];row['cpu_percent_one_core']=ticks*100/hz/delta
       cpu_sum[row['name']]=cpu_sum.get(row['name'],0)+row['cpu_percent_one_core'];cpu_counts[row['name']]=cpu_counts.get(row['name'],0)+1
     cpu_intervals+=1
    for row in sample['processes']:
     max_rss[row['name']]=max(max_rss.get(row['name'],0),row.get('vmrss_kib',0));max_hwm[row['name']]=max(max_hwm.get(row['name'],0),row.get('vmhwm_kib',0))
    output.write(json.dumps(sample)+'\n');output.flush();previous=sample;count+=1
    if a.mode=='export-during-playback' and export_time is None and time.monotonic()-start>a.seconds/2:
     then=time.monotonic();report=get('/api/audio-diagnostics/report');export_time=time.monotonic()-then;(a.output/'during-playback-report.json').write_text(json.dumps(report,indent=2)+'\n')
    if page:page.wait_for_timeout(1000)
    else:time.sleep(1)
  after=get('/api/audio-diagnostics/report');(a.output/'before-report.json').write_text(json.dumps(before,indent=2)+'\n');(a.output/'after-report.json').write_text(json.dumps(after,indent=2)+'\n')
  summary=dict(system_cpu_mean_percent=sum(system_cpu)/len(system_cpu) if system_cpu else None,system_cpu_peak_percent=max(system_cpu) if system_cpu else None,minimum_observed_free_kib=min(v for v in free_memory if v is not None),minimum_observed_reclaimable_estimate_kib=min(v for v in estimates if v is not None),process_lifetime_hwm_kib_by_comm=max_hwm,executed=True,scope='Actual target observations; 1 Hz SSH observer is present in every phase',mode=a.mode,seconds=time.monotonic()-start,samples=count,clock_ticks_per_second=hz,peak_observed_single_process_rss_kib_by_comm=max_rss,mean_observed_cpu_percent_one_core={k:v/max(cpu_counts.get(k,0),1) for k,v in cpu_sum.items()},export_elapsed_seconds=export_time,hardware_playback_stability_requires_listening=True,available_memory_note='MemAvailable is null on old kernels; MemFree is a separate actual reading',underrun_note='Enabled native deltas are in reports; disabled native counters are unavailable, not zero. Inspect existing native logs for the disabled baseline.')
  old=before['sources']['output'];new=after['sources']['output'];same=old['available'] and new['available'] and old['pid']==new['pid'] and old['incarnation_ms']==new['incarnation_ms'];summary['measured_output_underrun_delta']=new['cumulative']['underruns']-old['cumulative']['underruns'] if same else None;summary['external_browser_activity_controlled']=False;summary['scope']+='; unrelated user browser activity was not forcibly disabled; short observations are not full hardware qualification'
  (a.output/'summary.json').write_text(json.dumps(summary,indent=2)+'\n')
 finally:
  if browser:browser.close()
  if manager:manager.stop()
  ssh.close()
if __name__=='__main__':main()
