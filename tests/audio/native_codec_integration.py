#!/usr/bin/env python3
"""Actual ARM codec -> shared telemetry -> collector -> authenticated report.
The PCM sink is a test sink; these results never qualify hardware playback."""
import struct,argparse,importlib.util,json,os,pathlib,shutil,socket,subprocess,tempfile,time
ROOT=pathlib.Path(__file__).resolve().parents[2]
spec=importlib.util.spec_from_file_location('monitor',ROOT/'tests/monitor/test_monitor_http.py');m=importlib.util.module_from_spec(spec);spec.loader.exec_module(m)
p=argparse.ArgumentParser();p.add_argument('--sysroot',type=pathlib.Path,required=True);p.add_argument('--binary',type=pathlib.Path,required=True);p.add_argument('--baseline-binary',type=pathlib.Path);p.add_argument('--collector',type=pathlib.Path,required=True);p.add_argument('--fixtures',type=pathlib.Path,required=True);p.add_argument('--output',type=pathlib.Path,required=True);a=p.parse_args();a.output.mkdir(parents=True,exist_ok=True)
records=[]
with tempfile.TemporaryDirectory() as temp:
 root=pathlib.Path(temp);diag=root/'diag';diag.mkdir(mode=0o700);config=root/'config';config.mkdir();fixtures=root/'fixtures';shutil.copytree(a.fixtures,fixtures)
 env=os.environ|{'SB_AUDIO_DIAG_DIR':str(diag),'SB_AUDIO_DIAG_INTERVAL_MS':'250','SB_AUDIO_DIAG_HISTORY_SECONDS':'60'}
 port=26500+os.getpid()%1000;base=f'http://127.0.0.1:{port}'
 server=subprocess.Popen([str(a.collector),'--port',str(port),'--web-root',str(ROOT/'native/sbwebserver/web'),'--config-dir',str(config)],env=env,stdout=subprocess.DEVNULL,stderr=subprocess.DEVNULL)
 try:
  for _ in range(100):
   try:socket.create_connection(('127.0.0.1',port),.1).close();break
   except OSError:time.sleep(.05)
  cookie=m.pair(base,config)
  for name,codec in [('tone.aac','aac'),('tone.mp3','mp3'),('corrupt.aac','aac'),('corrupt.mp3','mp3')]:
   native=subprocess.Popen(['qemu-arm','-L',str(a.sysroot),'-E','LD_LIBRARY_PATH='+str(a.sysroot/'usr/lib')+':'+str(a.sysroot/'lib'),'-E','SB_CODEC_HOLD=1',str(a.binary),codec,str(fixtures/name)],env=env,stdin=subprocess.PIPE,stdout=subprocess.PIPE,stderr=subprocess.PIPE,text=True)
   try:
    line=native.stdout.readline();assert line,(name,native.stderr.read());data=json.loads(line)
    # QEMU synthesizes /proc/self/stat (including /proc/<self PID>/stat) with a
    # start time differing from the host's by a few ticks. Preserve the strict
    # production PID-reuse guard; adapt only this emulation fixture to the
    # actual measured host kernel identity. No audio/counter values are changed.
    stat=pathlib.Path(f'/proc/{native.pid}/stat').read_text();start_ticks=int(stat[stat.rfind(')')+2:].split()[19])
    for region_file in diag.glob('*.bin'):
     with region_file.open('r+b') as region:
      header=struct.unpack('<6I',region.read(24))
      if header[1]==native.pid:region.seek(16);region.write(struct.pack('<II',start_ticks&0xffffffff,start_ticks>>32))
    data['qemu_identity_adapter_applied']=True
    assert data['decoded_frames']>0 and data['sample_rate']==48000 and data['native_counter_source_available']
    time.sleep(.4);status,body,_=m.request(base,'/api/audio-diagnostics/report',cookie);assert status==200;report=json.loads(body)
    source=report['sources'][codec]
    assert source['available'],source
    assert source['cumulative']['input_bytes']>=data['native_input_bytes']
    if name=='tone.mp3':assert data['native_errors']==0
    if name=='tone.aac':assert data['native_sync_errors']==data['native_corrupt_frames']==data['native_errors']==0
    if name=='corrupt.aac':assert data['native_corrupt_frames']>0 and any(e['source']=='aac' and e['type']==5 for e in report['events'])
    if a.baseline_binary:
     baseline_env=env|{'SB_AUDIO_DIAG_DIR':str(root/'baseline-diag')}
     (root/'baseline-diag').mkdir(mode=0o700,exist_ok=True)
     baseline=json.loads(subprocess.check_output(['qemu-arm','-L',str(a.sysroot),'-E','LD_LIBRARY_PATH='+str(a.sysroot/'usr/lib')+':'+str(a.sysroot/'lib'),str(a.baseline_binary),codec,str(fixtures/name)],env=baseline_env,text=True,stderr=subprocess.DEVNULL))
     assert baseline['decoded_frames']==data['decoded_frames'] and baseline['decoder_state']==data['decoder_state']
     data['matching_baseline_decoded_frames']=baseline['decoded_frames']
    data['fixture']=name;data['collector_native_events']=len([e for e in report['events'] if e['source']==codec]);data['finite_eof_tail_drain_asserted']=False;records.append(data)
    report['validation_scope']='ARM emulation with test PCM sink; host process-start identity adapter, no audio/counter substitution'
    (a.output/(name+'.report.json')).write_text(json.dumps(report,indent=2)+'\n')
   finally:
    if native.poll() is None:native.stdin.write('\n');native.stdin.flush()
    out,err=native.communicate(timeout=10);(a.output/(name+'.native.log')).write_text(err)
   assert native.returncode==0
  (a.output/'results.json').write_text(json.dumps({'scope':'ARM emulation, actual native codecs and measured telemetry; test PCM sink, no ALSA/hardware qualification; finite EOF tail drain is not asserted','cases':records},indent=2)+'\n')
  print(json.dumps(records,indent=2))
 finally:server.terminate();server.wait(timeout=5)
