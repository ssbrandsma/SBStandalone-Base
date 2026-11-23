#!/usr/bin/env python3
"""Host-only production transport measurements; requires private mount namespace."""
import argparse
import json
import os
from pathlib import Path
import statistics
import threading
import time
from test_terminal import Fixture, WS

p=argparse.ArgumentParser()
for name in ('web','helper','assets','output'):p.add_argument('--'+name,type=Path,required=True)
p.add_argument('--vi',type=Path);p.add_argument('--music',type=Path)
a=p.parse_args();f=Fixture(a);result={'scope':'Linux x86_64 host synthetic OS; not device measurements'}

def sample():
    status=Path(f'/proc/{f.web.pid}/status').read_text().splitlines()
    values={k:int(next(x.split()[1] for x in status if x.startswith(k+':'))) for k in ('VmRSS','Threads')}
    values['fds']=len(list(Path(f'/proc/{f.web.pid}/fd').iterdir()))
    stat=Path(f'/proc/{f.web.pid}/stat').read_text().rsplit(')',1)[1].split()
    values['cpu_ticks']=int(stat[11])+int(stat[12])
    pending=[f.web.pid];seen=set();tree_rss=0
    while pending:
        pid=pending.pop()
        if pid in seen:continue
        seen.add(pid)
        try:
            lines=Path(f'/proc/{pid}/status').read_text().splitlines()
            tree_rss+=int(next(x.split()[1] for x in lines if x.startswith('VmRSS:')))
            for t in Path(f'/proc/{pid}/task').iterdir():pending.extend(map(int,t.joinpath('children').read_text().split()))
        except (FileNotFoundError,StopIteration):pass
    values['tree_rss_kib']=tree_rss;values['tree_processes']=len(seen)
    return values

def latency(n=15):
    times=[]
    for _ in range(n):
        start=time.monotonic();assert f.call('/api/terminal/config')[0]==200
        times.append((time.monotonic()-start)*1000)
    return {'median_ms':round(statistics.median(times),3),'max_ms':round(max(times),3)}

try:
    time.sleep(.3);result['disabled']=sample();result['disabled_latency']=latency()
    f.enabled();w=WS(f);assert w.login('tester',f.password)=='connected'
    result['active']=sample();before=sample();start=time.monotonic();time.sleep(2)
    result['idle_cpu_percent']=round((sample()['cpu_ticks']-before['cpu_ticks'])/os.sysconf('SC_CLK_TCK')/(time.monotonic()-start)*100,3)
    rates=[]
    for kib in (1,10,50):
        w.output=b'';w.send(f"printf '\\nBEGIN_RATE\\n'; i=0; while [ $i -lt 4 ]; do printf '%{kib*512}s' x; i=$((i+1)); sleep 0.5; done; printf '\\nEND_RATE\\n'\r".encode())
        w.expect(b'BEGIN_RATE\r\n');before=sample();start=time.monotonic();done=threading.Event();data=[]
        def read():
            try:data.append(w.expect(b'END_RATE\r\n'))
            finally:done.set()
        thread=threading.Thread(target=read);thread.start();lat=latency()
        thread.join(65);assert done.is_set(),'output stalled'
        seconds=time.monotonic()-start
        rates.append({'target_kib_s':kib,'bytes_received':len(data[0]),'seconds':round(seconds,3),
                      'web_cpu_percent':round((sample()['cpu_ticks']-before['cpu_ticks'])/os.sysconf('SC_CLK_TCK')/seconds*100,3),'request_latency':lat,'resources':sample()})
    result['output']=rates;w.close();f.idle()
    # A browser that never drains output must not grow the native process indefinitely.
    w=WS(f);assert w.login('tester',f.password)=='connected';before=sample()
    w.send(b"while :; do printf '%4096s' x; done\r");time.sleep(5);after=sample()
    assert after['VmRSS']-before['VmRSS']<4096,('unbounded slow-reader RSS',before,after)
    result['slow_reader']={'before':before,'after_5s':after,'request_latency':latency()}
    w.close();f.idle()
    # Input against an intentionally unread PTY must close or backpressure, not expand queues.
    w=WS(f);assert w.login('tester',f.password)=='connected';w.send(b'stty raw -echo; sleep 30\r');time.sleep(.1)
    before=sample();sent=0;w.s.settimeout(.25)
    try:
        for _ in range(1024):w.send(b'a'*4096);sent+=4096
    except (OSError,EOFError):pass
    after=sample();assert after['VmRSS']-before['VmRSS']<4096
    result['stalled_input']={'bytes_attempted':sent,'before':before,'after':after}
    time.sleep(6)
    assert not json.loads(f.call('/api/terminal/config')[1])['busy'],'stalled input deadline did not release session'
    result['stalled_input']['deadline_released_session']=True
    w.close();f.idle();time.sleep(.3);result['after_cleanup']=sample()
    # Webserver death: the guardian must clean its own session without a listener.
    w=WS(f);assert w.login('tester',f.password)=='connected'
    descendants=[]
    for t in Path(f'/proc/{f.web.pid}/task').iterdir():descendants+=t.joinpath('children').read_text().split()
    f.web.kill();f.web.wait(timeout=5);w.close();time.sleep(1)
    assert not any(Path('/proc/'+pid).exists() for pid in descendants),'guardian survived webserver crash'
    result['webserver_crash_cleanup']=True
finally:f.close()
a.output.parent.mkdir(parents=True,exist_ok=True);a.output.write_text(json.dumps(result,indent=2)+'\n')
print(json.dumps(result,indent=2))
