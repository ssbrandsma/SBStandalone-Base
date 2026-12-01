#!/usr/bin/env python3
"""Host idle collector smoke benchmark, not playback/device qualification."""
import importlib.util,json,os,pathlib,socket,subprocess,sys,tempfile,time
ROOT=pathlib.Path(__file__).resolve().parents[2]
spec=importlib.util.spec_from_file_location('monitor',ROOT/'tests/monitor/test_monitor_http.py');monitor=importlib.util.module_from_spec(spec);spec.loader.exec_module(monitor)
def usage(pid):
    line=pathlib.Path(f'/proc/{pid}/stat').read_text();fields=line[line.rfind(')')+2:].split();ticks=int(fields[11])+int(fields[12])
    rss=int(fields[21])*os.sysconf('SC_PAGE_SIZE');return ticks,rss
records=[]
for index,mode in enumerate(['disabled','enabled','enabled_api_polling']):
    with tempfile.TemporaryDirectory() as temp:
        root=pathlib.Path(temp);config=root/'config';config.mkdir();diag=root/'diag';diag.mkdir(mode=0o700)
        port=24500+os.getpid()%1000+index;base=f'http://127.0.0.1:{port}';env=os.environ|{'SB_AUDIO_DIAG_DIR':str(diag)}
        if mode=='disabled':env['SB_AUDIO_DIAG_DISABLED']='1'
        p=subprocess.Popen([sys.argv[1],'--port',str(port),'--web-root',str(ROOT/'native/sbwebserver/web'),'--config-dir',str(config)],env=env,stdout=subprocess.DEVNULL,stderr=subprocess.DEVNULL)
        try:
            for _ in range(100):
                try:socket.create_connection(('127.0.0.1',port),.1).close();break
                except OSError:time.sleep(.05)
            cookie=monitor.pair(base,config);start_ticks,rss=usage(p.pid);start=time.monotonic();peak=rss;calls=0
            for _ in range(8):
                if mode=='enabled_api_polling':
                    assert monitor.request(base,'/api/audio-diagnostics',cookie)[0]==200;calls+=1
                time.sleep(1);peak=max(peak,usage(p.pid)[1])
            ticks,end_rss=usage(p.pid);elapsed=time.monotonic()-start
            records.append(dict(mode=mode,seconds=round(elapsed,3),cpu_percent_one_core=round((ticks-start_ticks)/os.sysconf('SC_CLK_TCK')/elapsed*100,3),rss_bytes=end_rss,peak_observed_rss_bytes=peak,api_calls=calls))
        finally:p.terminate();p.wait(timeout=5)
print(json.dumps({'scope':'Host idle webserver; no audio playback or browser chart execution. Eight-second observations have coarse CPU resolution.','measurements':records},indent=2))
