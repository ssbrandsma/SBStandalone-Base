import pathlib,tempfile,os,subprocess,json,time,socket,struct,importlib.util,sys
ROOT=pathlib.Path(__file__).resolve().parents[2];spec=importlib.util.spec_from_file_location('monitor',ROOT/'tests/monitor/test_monitor_http.py');m=importlib.util.module_from_spec(spec);spec.loader.exec_module(m)
with tempfile.TemporaryDirectory() as directory:
 root=pathlib.Path(directory);diag=root/'diag';diag.mkdir(mode=0o700);config=root/'config';config.mkdir();env=os.environ|{'SB_AUDIO_DIAG_DIR':str(diag),'SB_AUDIO_DIAG_INTERVAL_MS':'250'}
 producer=subprocess.Popen([sys.argv[2]],env=env,stdin=subprocess.PIPE,stdout=subprocess.PIPE,text=True);meta=json.loads(producer.stdout.readline())
 def command(op,key,value):producer.stdin.write(f'{op} {key} {value}\n');producer.stdin.flush();assert producer.stdout.readline().strip()=='ok'
 command('occupancy',8191,4800);command('set',meta['frame_bytes'],8);command('set',meta['rate'],48000)
 source=diag/'output.bin';raw=source.read_bytes();stride=(len(raw)-24)//8;legacy=bytearray(raw[:24]);struct.pack_into('<I',legacy,0,2)
 for i in range(8):
  slot=raw[24+i*stride:24+(i+1)*stride];legacy.extend(slot[:48]+slot[56:])
 source.write_bytes(legacy);port=29200+os.getpid()%1000;base=f'http://127.0.0.1:{port}';web=subprocess.Popen([sys.argv[1],'--port',str(port),'--config-dir',str(config)],env=env,stdout=subprocess.DEVNULL,stderr=subprocess.DEVNULL)
 try:
  for _ in range(100):
   try:socket.create_connection(('127.0.0.1',port),.1).close();break
   except OSError:time.sleep(.03)
  cookie=m.pair(base,config);time.sleep(.3);status,body,_=m.request(base,'/api/audio-diagnostics',cookie);assert status==200;r=json.loads(body)
  assert r['sources']['output']['available'] and r['sources']['output']['producer_version']==2,r['sources']['output']
  assert r['sources']['output']['cumulative']['used_bytes']==4800 and r['history'][-1][6:9]==[4800,600,12]
  print('PASS ABI2 live producer ownership, layout, occupancy, frame and millisecond conversion without native restart')
 finally:web.terminate();web.wait(timeout=5);producer.stdin.close();producer.wait(timeout=5)
