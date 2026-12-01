#!/usr/bin/env python3
"""Tests use a real native telemetry producer. Injected counters are test fixtures,
not measurements advertised by the production diagnostics API."""
import importlib.util, json, os, pathlib, socket, subprocess, sys, tempfile, time
ROOT=pathlib.Path(__file__).resolve().parents[2]
spec=importlib.util.spec_from_file_location('monitor',ROOT/'tests/monitor/test_monitor_http.py');monitor=importlib.util.module_from_spec(spec);spec.loader.exec_module(monitor)

def main():
    web,producer,output,aac=sys.argv[1:5]
    with tempfile.TemporaryDirectory() as temp:
        root=pathlib.Path(temp);config=root/'config';config.mkdir();diag=root/'diag';diag.mkdir(mode=0o700)
        env=os.environ|{'SB_AUDIO_DIAG_DIR':str(diag),'SB_AUDIO_DIAG_INTERVAL_MS':'250','SB_AUDIO_DIAG_HISTORY_SECONDS':'60'}
        subprocess.run([producer,'selftest'],env=env,check=True)
        subprocess.run([producer,'selftest'],env=env|{'SB_AUDIO_DIAG_DISABLED':'1'},check=True)
        children=[]
        def spawn(exe):
            p=subprocess.Popen([exe],env=env,stdin=subprocess.PIPE,stdout=subprocess.PIPE,text=True);meta=json.loads(p.stdout.readline());children.append(p);return p,meta
        stream,meta=spawn(producer);pcm,pmeta=spawn(output);decoder,ameta=spawn(aac)
        def cmd(p,op,key,value):p.stdin.write(f'{op} {key} {value}\n');p.stdin.flush();assert p.stdout.readline().strip()=='ok'
        cmd(stream,'set',meta['session'],1);cmd(stream,'set',meta['input'],4294967290)
        port=22500+os.getpid()%1000;base=f'http://127.0.0.1:{port}'
        server=subprocess.Popen([web,'--port',str(port),'--web-root',str(ROOT/'native/sbwebserver/web'),'--config-dir',str(config)],env=env,stdout=subprocess.DEVNULL,stderr=subprocess.DEVNULL)
        def get(path='/api/audio-diagnostics',cookie=None):
            status,body,headers=monitor.request(base,path,cookie);return status,json.loads(body),headers
        try:
            for _ in range(100):
                try:socket.create_connection(('127.0.0.1',port),.1).close();break
                except OSError:time.sleep(.05)
            assert get()[0]==401
            cookie=monitor.pair(base,config)
            def snap():return get(cookie=cookie)[1]
            first=snap();assert first['enabled'] and first['capacity']==240
            assert first['sources']['stream']['available']
            assert not first['sources']['mp3']['available']
            assert first['sources']['mp3']['cumulative']['input_bytes'] is None
            assert first['sources']['stream']['cumulative']['work_us'] is None
            cmd(stream,'add',meta['input'],20);cmd(stream,'occupancy',4095,1000)
            cmd(pcm,'occupancy',8191,4800);cmd(pcm,'set',pmeta['frame_bytes'],8);cmd(pcm,'set',pmeta['rate'],48000)
            cmd(pcm,'add',pmeta['underruns'],1);cmd(pcm,'add',pmeta['missing'],32);cmd(decoder,'add',ameta['sync'],1)
            time.sleep(.65);second=snap()
            assert second['sources']['stream']['cumulative']['input_bytes']==4294967310
            assert second['sources']['stream']['cumulative']['min_used_bytes']==1000
            assert second['history'][-1][5:9]==[1000,4800,600,12]
            assert any(r[9]==1 and r[12]==1 and r[13]==32 for r in second['history'])
            assert second['sources']['aac']['session_counters']['sync_errors']==1
            last=second['history'][-1][0];assert all(r[0]>last for r in get('/api/audio-diagnostics?since_ms='+str(last),cookie)[1]['history'])
            cmd(stream,'add',meta['session'],1);time.sleep(.4);third=snap()
            assert third['session_id']!=second['session_id'];assert third['sources']['aac']['session_counters']['sync_errors']==0
            status,report,headers=get('/api/audio-diagnostics/report',cookie);assert status==200 and 'system' in report and 'messages_tail' in report
            assert headers['Cache-Control']=='no-store' and 'attachment' in headers['Content-Disposition']
            assert monitor.request(base,'/api/audio-diagnostics',cookie,method='POST',body={})[0]==405
            assert monitor.request(base,'/api/audio-diagnostics/mark',None,method='POST',body={})[0]==401
            assert monitor.request(base,'/api/audio-diagnostics/mark',cookie,method='POST',body={},headers={'Origin':'https://evil.invalid'})[0]==403
            status,mark,_=monitor.request(base,'/api/audio-diagnostics/mark',cookie,method='POST',body={});assert status==201
            marked=get('/api/audio-diagnostics/report',cookie)[1];assert marked['user_events'][-1]['type']=='audible_stutter' and marked['user_events'][-1]['time_us']>0

            assert len(third['history'])<=third['capacity']
            print('PASS native counter rollover, occupancy units, error overlays, sessions, authentication, incremental history and bounded report')
        finally:
            server.terminate();server.wait(timeout=5)
            for p in children:p.stdin.close();p.wait(timeout=3)
        disabled=subprocess.Popen([web,'--port',str(port),'--web-root',str(ROOT/'native/sbwebserver/web'),'--config-dir',str(config)],env=env|{'SB_AUDIO_DIAG_DISABLED':'1'},stdout=subprocess.DEVNULL,stderr=subprocess.DEVNULL)
        try:
            for _ in range(100):
                try:socket.create_connection(('127.0.0.1',port),.1).close();break
                except OSError:time.sleep(.05)
            cookie=monitor.pair(base,config);data=get(cookie=cookie)[1]
            assert not data['enabled'] and data['capacity']==0 and data['history']==[]
        finally:disabled.terminate();disabled.wait(timeout=5)
if __name__=='__main__':main()
