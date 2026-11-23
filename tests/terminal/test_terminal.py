#!/usr/bin/env python3
"""Real paired HTTPS/WSS + synthetic chroot Linux accounts; no system accounts changed.
Run as root INSIDE a private mount namespace (see runner in the WP2/WP3 report).
"""
import argparse
import array
import base64
import crypt
import hashlib
import http.client
import json
import os
from pathlib import Path
import secrets
import shutil
import signal
import socket
import ssl
import struct
import subprocess
import tempfile
import time
import unittest


def port():
    with socket.socket() as s:
        s.bind(('127.0.0.1',0))
        return s.getsockname()[1]


def copy_elf(source,root,destination=None):
    source=Path(source);target=root/(destination or str(source)).lstrip('/')
    target.parent.mkdir(parents=True,exist_ok=True);shutil.copyfile(source,target);target.chmod(0o755)
    listing=subprocess.check_output(['ldd',str(source)],text=True)
    for line in listing.splitlines():
        for word in line.split():
            if word.startswith('/'):
                dest=root/word.lstrip('/');dest.parent.mkdir(parents=True,exist_ok=True)
                if not dest.exists():shutil.copyfile(word,dest);dest.chmod(0o755)


class Fixture:
    def __init__(self,args):
        self.args=args;self.base=Path(tempfile.mkdtemp(prefix='sb-terminal-wp2-'));self.root=self.base/'os';self.root.mkdir()
        self.mounts=[];self.web=None;self.hp,self.tp=port(),port();self.cookie='';self.peer=None;self.resource_fd=None
        self.diagnostics=tempfile.TemporaryFile();self.secret_sentinels=[]
        self.config=self.base/'config';self.config.mkdir(mode=0o700)
        self.password=secrets.token_urlsafe(24)
        for name in ['etc','bin','usr/bin','home/root','home/tester','dev/pts','proc','tmp']:(self.root/name).mkdir(parents=True,exist_ok=True)
        os.chown(self.root/'home/tester',65534,65534);(self.root/'tmp').chmod(0o1777)
        copy_elf('/bin/dash',self.root,'/bin/busybox')
        for name in ['sh','ash','login']:(self.root/'bin'/name).symlink_to('busybox')
        for binary in ['/usr/bin/id','/usr/bin/stty','/usr/bin/sleep','/usr/bin/top','/usr/bin/tail','/usr/bin/ls','/usr/bin/cat']:
            copy_elf(binary,self.root)
        if args.vi:copy_elf(args.vi,self.root,'/usr/bin/vi')
        for file in ['/lib/terminfo/x/xterm','/usr/share/terminfo/x/xterm']:
            if Path(file).exists():
                dest=self.root/file.lstrip('/');dest.parent.mkdir(parents=True,exist_ok=True);shutil.copyfile(file,dest)
        os.mknod(self.root/'dev/null',0o20666,os.makedev(1,3))
        (self.root/'dev/ptmx').symlink_to('pts/ptmx')
        for source,target in [('/dev/pts','dev/pts'),('/proc','proc')]:
            subprocess.run(['mount','--bind',source,str(self.root/target)],check=True)
            self.mounts.append(self.root/target)
        (self.root/'etc/squeezeos.version').write_text('9.0.2 fixture\n')
        (self.root/'etc/nsswitch.conf').write_text('passwd: files\ngroup: files\nshadow: files\n')
        (self.root/'etc/group').write_text('root:x:0:\nnogroup:x:65534:\nextra:x:12345:tester\n')
        (self.root/'etc/shells').write_text('/bin/sh\n/bin/ash\n')
        self.accounts()
        self.start()

    def accounts(self):
        today=int(time.time()//86400)
        names=['root','tester','empty','locked','expired','pwexpired','change','unknownhash']
        lines=[];shadow=[]
        hashed=crypt.crypt(self.password,'$6$rounds=5000$fixture$')
        self.secret_sentinels.append(hashed)
        for name in names:
            uid=0 if name=='root' else 65534;home='/home/root' if uid==0 else '/home/tester'
            lines.append(f'{name}:x:{uid}:{uid}:fixture:{home}:/bin/sh')
            value='' if name=='empty' else '!'+hashed if name=='locked' else '$y$unsupported' if name=='unknownhash' else hashed
            day=0 if name=='change' else today-20 if name=='pwexpired' else today-1
            maximum=1 if name=='pwexpired' else 99999
            expire=today-1 if name=='expired' else ''
            shadow.append(f'{name}:{value}:{day}:0:{maximum}:7::{expire}:')
        (self.root/'etc/passwd').write_text('\n'.join(lines)+'\n')
        (self.root/'etc/shadow').write_text('\n'.join(shadow)+'\n');(self.root/'etc/shadow').chmod(0o600)

    def call(self,path,method='GET',body=None,tls=True,cookie=None,headers=None):
        c=(http.client.HTTPSConnection('127.0.0.1',self.tp,context=ssl._create_unverified_context(),timeout=5) if tls else http.client.HTTPConnection('127.0.0.1',self.hp,timeout=5))
        h={'Origin':f'{"https" if tls else "http"}://127.0.0.1:{self.tp if tls else self.hp}','Content-Type':'application/json','Cookie':self.cookie if cookie is None else cookie}
        h.update(headers or {})
        c.request(method,path,json.dumps(body) if body is not None else None,h);r=c.getresponse();data=r.read();out=r.status,data,dict(r.getheaders());c.close();return out

    def start(self,transition=False,ttl=None):
        env=os.environ|{'SB_TERMINAL_TEST_ROOT':str(self.root),'SB_TERMINAL_TEST_HELPER':str(self.args.helper),'SB_CATALOG_SYNC_DISABLED':'1'}
        if transition:env['SB_TERMINAL_TEST_TRANSITION_FAIL']='1'
        if ttl:env['SB_TERMINAL_TEST_SESSION_LIFE']=str(ttl)
        command=[str(self.args.music or self.args.web),'--port',str(self.hp),'--https-port',str(self.tp),'--config-dir',str(self.config),'--web-root',str(self.args.assets)]
        inherited=()
        if self.args.music:
            self.peer,child=socket.socketpair(socket.AF_UNIX,socket.SOCK_SEQPACKET);self.peer.settimeout(5)
            command+=['--test-music-ipc',str(child.fileno())];inherited=(child.fileno(),)
        self.web=subprocess.Popen(command,pass_fds=inherited,env=env,stdout=subprocess.DEVNULL,stderr=self.diagnostics)
        if self.args.music:child.close()
        for _ in range(150):
            try:
                if self.call('/api/secure-portal',tls=False)[0]==200:break
            except OSError:time.sleep(.03)
        else:raise AssertionError('Webserver did not start')
        self.pair()

    def pair(self):
        cap=(self.config/'remote.capability').read_text().strip()
        code,data,_=self.call('/api/internal/web-access/secure-start','POST',{},tls=False,headers={'X-Remote-Capability':cap})
        assert code==200,('pairing start failed',code)
        code,data,h=self.call('/api/auth/pair','POST',{'pin':json.loads(data)['pin']},cookie='')
        assert code==200,('pairing failed',code)
        self.cookie=h['Set-Cookie'].split(';')[0]

    def stop(self):
        if self.web and self.web.poll() is None:self.web.terminate();self.web.wait(timeout=10)
        if self.peer:self.peer.close();self.peer=None
        if self.resource_fd is not None:os.close(self.resource_fd);self.resource_fd=None

    def close(self):
        self.stop()
        self.diagnostics.close()
        for mount in reversed(self.mounts):subprocess.run(['umount',str(mount)],check=True)
        # Never recurse through an unmounted-check failure into a bound /proc or /dev.
        if not any(os.path.ismount(p) for p in self.mounts):shutil.rmtree(self.base)

    def enabled(self,root=False):
        code,data,_=self.call('/api/terminal/config','PUT',{'enabled':True,'allow_root':root})
        assert code==200,('enable failed',code,data)

    def idle(self):
        for _ in range(200):
            c,d,_=self.call('/api/terminal/config')
            if c==200 and not json.loads(d)['busy']:return
            time.sleep(.02)
        raise AssertionError('Terminal remained busy')


class WS:
    def __init__(self,f,nonce=None,headers=None,tls=True,cookie=None):
        self.f=f;self.output=b'';self.events=[];self.buffer=b''
        if nonce is None:
            code,data,_=f.call('/api/terminal/attach','POST');assert code==200,('attach failed',code)
            nonce=json.loads(data)['nonce']
        raw=socket.create_connection(('127.0.0.1',f.tp if tls else f.hp),timeout=5)
        self.s=ssl._create_unverified_context().wrap_socket(raw,server_hostname='localhost') if tls else raw
        self.s.settimeout(5)
        h={'Host':f'127.0.0.1:{f.tp if tls else f.hp}','Origin':f'https://127.0.0.1:{f.tp}',
           'Upgrade':'websocket','Connection':'Upgrade','Sec-WebSocket-Key':base64.b64encode(secrets.token_bytes(16)).decode(),
           'Sec-WebSocket-Version':'13','Sec-WebSocket-Protocol':'sb-terminal-v1, nonce.'+nonce,'Cookie':f.cookie if cookie is None else cookie}
        for k,v in (headers or {}).items():
            if v is None:h.pop(k,None)
            else:h[k]=v
        self.s.sendall(('GET /api/terminal/ws HTTP/1.1\r\n'+''.join(k+': '+v+'\r\n' for k,v in h.items())+'\r\n').encode())
        answer=b''
        while b'\r\n\r\n' not in answer:answer+=self.s.recv(4096)
        head,_,self.buffer=answer.partition(b'\r\n\r\n');self.code=int(head.split(b' ')[1]);self.nonce=nonce

    def send(self,data,op=2,masked=True,declared=None,final=True):
        if isinstance(data,str):data=data.encode()
        n=len(data) if declared is None else declared
        frame=bytes([(128 if final else 0)|op,(128 if masked else 0)|(n if n<126 else 126 if n<65536 else 127)])
        if n>=65536:frame+=struct.pack('!Q',n)
        elif n>=126:frame+=struct.pack('!H',n)
        if masked:
            mask=secrets.token_bytes(4);frame+=mask+bytes(b^mask[i%4] for i,b in enumerate(data))
        else:frame+=data
        self.s.sendall(frame)

    def exact(self,n):
        while len(self.buffer)<n:
            data=self.s.recv(65536)
            if not data:raise EOFError('Terminal closed')
            self.buffer+=data
        result,self.buffer=self.buffer[:n],self.buffer[n:];return result

    def receive(self):
        header=self.exact(2);op=header[0]&15;n=header[1]&127
        if n==126:n=struct.unpack('!H',self.exact(2))[0]
        elif n==127:n=struct.unpack('!Q',self.exact(8))[0]
        data=self.exact(n)
        if op==9:self.send(data,10);return b''
        if op==8:raise EOFError('Terminal closed')
        if op==1:self.events.append(json.loads(data));return b''
        return data

    def login(self,user,password):
        self.send(json.dumps({'type':'auth','username':user,'password':password}),1)
        while not self.events or self.events[-1].get('state') not in ('connected','error'):
            self.output+=self.receive()
        return self.events[-1]['state']

    def expect(self,marker):
        if isinstance(marker,str):marker=marker.encode()
        while marker not in self.output:self.output+=self.receive()
        index=self.output.index(marker)+len(marker);out,self.output=self.output[:index],self.output[index:];return out

    def close(self):self.s.close()


class Tests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):cls.f=Fixture(ARGS)
    @classmethod
    def tearDownClass(cls):cls.f.close()
    def tearDown(self):self.f.idle()

    def test_01_gates_and_default(self):
        f=self.f;code,data,_=f.call('/api/terminal/config');self.assertEqual(code,200)
        self.assertFalse(json.loads(data)['enabled'])
        self.assertEqual(f.call('/api/terminal/config',tls=False)[0],426)
        self.assertEqual(f.call('/terminal',tls=False)[0],426)
        self.assertEqual(f.call('/terminal%2ehtml',tls=False)[0],426)
        self.assertEqual(f.call('/api/terminal/config',cookie='')[0],401)
        self.assertEqual(f.call('/api/terminal/attach','POST')[0],403)
        self.assertEqual(f.call('/api/terminal/config','PUT',{'enabled':True},headers={'Origin':'null'})[0],403)
        f.enabled()

    def test_02_nonroot_session(self):
        f=self.f;w=WS(f);self.assertEqual(w.code,101)
        self.assertEqual(w.login('tester',f.password),'connected')
        w.send(b'id -u; id -G; pwd; echo WP2_DONE\r');w.expect('65534\r\n');w.expect('12345');w.expect('/home/tester');w.expect('WP2_DONE\r\n')
        w.send('R037111',1);w.send(b'stty size\r');w.expect('37 111\r\n')
        w.close()

    def test_03_root_requires_permission(self):
        f=self.f;w=WS(f);self.assertEqual(w.login('root',f.password),'error');w.close();f.idle()
        f.enabled(root=True);w=WS(f);self.assertEqual(w.login('root',f.password),'connected')
        w.send(b'id -u; pwd; echo WP2_ROOT_DONE\r');w.expect('0\r\n');w.expect('/home/root');w.expect('WP2_ROOT_DONE\r\n');w.close()

    def test_04_native_account_policy(self):
        f=self.f
        for user,password in [('absent',f.password),('tester','wrong'),('empty',f.password),('locked',f.password),
                              ('expired',f.password),('pwexpired',f.password),('change',f.password),('unknownhash',f.password)]:
            a,b=socket.socketpair(socket.AF_UNIX,socket.SOCK_SEQPACKET)
            env={'PATH':'/usr/bin:/bin','SB_TERMINAL_TEST_ROOT':str(f.root)}
            pid=os.posix_spawn(str(ARGS.helper),[str(ARGS.helper),'--ipc-fd','3'],env,
                file_actions=[(os.POSIX_SPAWN_DUP2,b.fileno(),3)])
            b.close();body=b'\x01'+user.encode()+b'\0'+password.encode()+b'\0'
            a.send(b'SBT2\x07\0'+struct.pack('!H',len(body))+body);a.settimeout(4)
            packet=a.recv(1024);self.assertEqual(packet[:6],b'SBT2\x08\0');a.close()
            _,status=os.waitpid(pid,0);self.assertNotEqual(os.waitstatus_to_exitcode(status),0)

    def test_05_upgrade_and_replay(self):
        f=self.f;code,data,_=f.call('/api/terminal/attach','POST');self.assertEqual(code,200);nonce=json.loads(data)['nonce']
        self.assertEqual(f.call('/api/terminal/attach','POST')[0],409)
        for headers in [{'Origin':None},{'Origin':'null'},{'Origin':'https://evil.example'},
            {'Origin':f'https://127.0.0.1:{f.tp}\r\nOrigin: null'},{'Sec-WebSocket-Version':'12'},
            {'Sec-WebSocket-Key':'bad'},{'Sec-WebSocket-Extensions':'unknown'},{'Content-Length':'64'}]:
            w=WS(f,nonce,headers);self.assertNotEqual(w.code,101);w.close()
        w=WS(f,nonce,cookie='');self.assertEqual(w.code,401);w.close()
        w=WS(f,nonce,tls=False);self.assertEqual(w.code,426);w.close()
        w=WS(f,nonce);self.assertEqual(w.code,101)
        second=WS(f,nonce);self.assertEqual(second.code,409);second.close();w.close();f.idle()
        replay=WS(f,nonce);self.assertEqual(replay.code,403);replay.close()

    def test_06_disable_and_logout(self):
        f=self.f
        for revoke in ['disable','/api/auth/logout','/api/auth/revoke-all']:
            f.enabled(root=True);w=WS(f);self.assertEqual(w.login('tester',f.password),'connected')
            if revoke=='disable':self.assertEqual(f.call('/api/terminal/config','PUT',{'enabled':False})[0],200)
            else:self.assertEqual(f.call(revoke,'POST',{})[0],200)
            with self.assertRaises((EOFError,ConnectionResetError)):
                while True:w.receive()
            w.close()
            if revoke!='disable':f.pair()
            f.idle()
        f.enabled()

    def test_07_frames_and_pre_auth_cancellation(self):
        f=self.f
        for payload,options in [(b'input-before-auth',{}),(b'x',{'masked':False}),
            (b'x',{'final':False}),(b'',{'declared':8193}), (b'',{'declared':2**32})]:
            w=WS(f);self.assertEqual(w.code,101);w.send(payload,**options)
            with self.assertRaises((EOFError,ConnectionResetError)):
                while True:w.receive()
            w.close();f.idle()
        w=WS(f);w.close();f.idle()

    def test_08_exit_and_interactive_signals(self):
        f=self.f;w=WS(f);self.assertEqual(w.login('tester',f.password),'connected')
        w.send(b'sleep 30\r');time.sleep(.15);w.send(b'\x03');w.send(b'echo WP2_SIGNAL\r');w.expect('WP2_SIGNAL\r\n')
        w.send(b'top -d 0.2 -n 1\r');w.expect('Tasks:');time.sleep(.3)
        if ARGS.vi:
            w.send(b'vi -u NONE -N edit.txt\r');w.expect(b'\x1b[?1049h');w.send(b'iWP2_EDITED\x1b:wq\r');time.sleep(.15)
            self.assertEqual((f.root/'home/tester/edit.txt').read_text(),'WP2_EDITED\n')
        w.send(b'exit 7\r')
        with self.assertRaises((EOFError,ConnectionResetError)):
            while True:w.receive()
        self.assertTrue(any(e.get('exit_status')==7 for e in w.events));w.close()

    def test_09_repeated_sessions_and_no_worker_when_idle(self):
        f=self.f;time.sleep(.3);before=len(list(Path(f'/proc/{f.web.pid}/fd').iterdir()))
        for _ in range(5):
            w=WS(f);self.assertEqual(w.login('tester',f.password),'connected');w.close();f.idle()
        time.sleep(.3);self.assertLessEqual(len(list(Path(f'/proc/{f.web.pid}/fd').iterdir())),before)
        self.assertEqual(Path(f'/proc/{f.web.pid}/task/{f.web.pid}/children').read_text().strip(),'')

    def test_10_failed_login_rate_limit(self):
        f=self.f;f.stop();f.start()
        for _ in range(5):
            w=WS(f);self.assertEqual(w.login('tester','wrong'),'error');w.close();f.idle()
        self.assertEqual(f.call('/api/terminal/attach','POST')[0],429)
        f.stop();f.start()

    def test_11_transition_failure(self):
        f=self.f;f.stop();f.start(transition=True);f.enabled(root=True)
        w=WS(f);w.send(json.dumps({'type':'auth','username':'root','password':f.password}),1)
        with self.assertRaises((EOFError,ConnectionResetError)):
            while True:w.output+=w.receive()
        self.assertFalse(any(e.get('state')=='connected' for e in w.events));w.close();f.idle()
        f.stop();f.start();f.enabled()

    def test_12_timeout_and_maintenance(self):
        f=self.f;w=WS(f)
        start=time.monotonic()
        with self.assertRaises((EOFError,ConnectionResetError)):
            while True:
                try:w.receive()
                except socket.timeout:
                    if time.monotonic()-start>20:raise AssertionError('Authentication timeout failed')
        w.close();f.idle()
        # Persisted read-only mode must close active sessions and deny admission.
        w=WS(f);self.assertEqual(w.login('tester',f.password),'connected')
        self.assertEqual(f.call('/webserver-settings','PUT',{'readonly':True})[0],200)
        with self.assertRaises((EOFError,ConnectionResetError)):
            while True:w.receive()
        w.close();f.idle();self.assertEqual(f.call('/api/terminal/attach','POST')[0],423)
        f.stop();settings=f.config/'settings.conf';settings.write_text(settings.read_text().replace('readonly=1','readonly=0'));f.start()

    def test_13_expired_pairing(self):
        f=self.f;f.stop();f.start(ttl=2);f.enabled()
        w=WS(f);self.assertEqual(w.login('tester',f.password),'connected')
        with self.assertRaises((EOFError,ConnectionResetError)):
            while True:w.receive()
        w.close();self.assertEqual(f.call('/api/terminal/config')[0],401)
        f.stop();f.start();f.enabled()

    def test_14_worker_crash_and_recovery(self):
        f=self.f;w=WS(f);self.assertEqual(w.login('tester',f.password),'connected')
        # Launcher-thread child -> guardian -> worker; never kill unrelated workers.
        children=[]
        for thread in Path(f'/proc/{f.web.pid}/task').iterdir():children+=thread.joinpath('children').read_text().split()
        guardian=int(children[0]);worker=int(Path(f'/proc/{guardian}/task/{guardian}/children').read_text().split()[0])
        w.send(b'sleep 30 & sleep 30\r');time.sleep(.15);os.kill(worker,signal.SIGKILL)
        with self.assertRaises((EOFError,ConnectionResetError)):
            while True:w.receive()
        w.close();f.idle();self.assertFalse(Path(f'/proc/{worker}').exists());self.assertFalse(Path(f'/proc/{guardian}').exists())

    def test_15_music_stream_survives_revocation(self):
        f=self.f
        if not ARGS.music:self.skipTest('Run again with --music for concurrent stream verification')
        payload=bytes(range(256))*16384;path=f.base/'stream.mp3';path.write_bytes(payload);fd=os.open(path,os.O_RDONLY);f.resource_fd=fd;st=os.fstat(fd)
        wire=struct.Struct('!4sBBBBQ32s16s'+'Q'*9);token=secrets.token_bytes(32)
        raw=wire.pack(b'SBM4',2,1,ord('m'),3,1,token,b'\1'+bytes(15),1,2,3,int(time.monotonic()*1000)+60000,len(payload),st.st_dev,st.st_ino,st.st_mtime_ns//1000000000,st.st_mtime_ns%1000000000)
        f.peer.sendmsg([raw],[(socket.SOL_SOCKET,socket.SCM_RIGHTS,array.array('i',[fd]))]);ack=wire.unpack(f.peer.recv(wire.size));self.assertEqual(ack[2],4)
        w=WS(f);self.assertEqual(w.login('tester',f.password),'connected')
        stream=http.client.HTTPConnection('127.0.0.1',f.hp,timeout=5);stream.request('GET','/music/stream/'+token.hex());response=stream.getresponse();self.assertEqual(response.status,200);prefix=response.read(1024)
        self.assertEqual(f.call('/api/auth/revoke-all','POST',{})[0],200)
        with self.assertRaises((EOFError,ConnectionResetError)):
            while True:w.receive()
        self.assertEqual(prefix+response.read(),payload);stream.close();w.close();f.pair()

    def test_16_utf8_binary_and_eof(self):
        f=self.f;w=WS(f);self.assertEqual(w.login('tester',f.password),'connected')
        w.send("printf '\\303\\251\\342\\202\\254\\n'\r".encode())
        w.expect('é€'.encode());w.send(b'\x04')
        with self.assertRaises((EOFError,ConnectionResetError)):
            while True:w.receive()
        w.close();f.idle()

    def test_17_shutdown_active_session(self):
        f=self.f;w=WS(f);self.assertEqual(w.login('tester',f.password),'connected')
        children=[]
        for thread in Path(f'/proc/{f.web.pid}/task').iterdir():children+=thread.joinpath('children').read_text().split()
        f.stop();w.close()
        self.assertFalse(any(Path('/proc/'+pid).exists() for pid in children))
        f.start()

    def test_18_writable_policy_or_shell_parent_denied(self):
        f=self.f;f.enabled()
        for name in ('bin','etc'):
            directory=f.root/name;directory.chmod(0o777)
            try:
                w=WS(f);self.assertEqual(w.login('tester',f.password),'error');w.close();f.idle()
            finally:directory.chmod(0o755)

    def baby_profile(self):
        f=self.f
        (f.root/'etc/squeezeos.version').write_text('9.0.2 r17160\n')
        (f.root/'etc/shells').unlink(missing_ok=True)
        hashed=crypt.crypt(f.password,'$1$fixture$');f.secret_sentinels.append(hashed)
        lines=(f.root/'etc/shadow').read_text().splitlines()
        lines[0]='root:'+hashed+':13826:0:99999:7:::'
        (f.root/'etc/shadow').write_text('\n'.join(lines)+'\n');(f.root/'etc/shadow').chmod(0o644)
        (f.root/'root').mkdir(exist_ok=True)
        passwd=(f.root/'etc/passwd').read_text().replace('root:x:0:0:fixture:/home/root:','root:x:0:0:fixture:/root:')
        (f.root/'etc/passwd').write_text(passwd);f.enabled(root=True)

    def test_19_baby_factory_md5_root(self):
        f=self.f;f.stop();f.start();self.baby_profile();w=WS(f)
        self.assertEqual(w.login('root',f.password),'connected')
        w.send(b'printf "BABY_UID="; id -u; pwd\r');w.expect(b'BABY_UID=0\r\n');w.expect(b'/root\r\n')
        w.send(b'printf PRIVATE_TERMINAL_INPUT_SENTINEL\r');w.expect(b'PRIVATE_TERMINAL_INPUT_SENTINEL')
        w.close();f.idle()

    def test_20_factory_trust_is_not_general_relaxation(self):
        f=self.f;self.baby_profile()
        for mode,version in ((0o666,'9.0.2 r17160'),(0o644,'unsupported firmware')):
            (f.root/'etc/shadow').chmod(mode);(f.root/'etc/squeezeos.version').write_text(version+'\n')
            w=WS(f);self.assertEqual(w.login('root',f.password),'error');w.close();f.idle()
        self.baby_profile()

    def test_21_wrong_md5_password(self):
        f=self.f;w=WS(f);self.assertEqual(w.login('root','WRONG_PASSWORD_SENTINEL'),'error');w.close();f.idle()

    def test_22_pty_failure_is_setup_failure(self):
        f=self.f;path=f.root/'dev/ptmx';path.unlink()
        try:
            w=WS(f);self.assertEqual(w.login('root',f.password),'error')
            self.assertIn('session setup failed',w.events[-1]['message']);w.close();f.idle()
        finally:path.symlink_to('pts/ptmx')

    def test_23_exec_failure_is_setup_failure(self):
        f=self.f;path=f.root/'bin/busybox';original=path.read_bytes();path.write_bytes(b'invalid executable fixture\n')
        try:
            w=WS(f);self.assertEqual(w.login('root',f.password),'error')
            self.assertIn('session setup failed',w.events[-1]['message']);w.close();f.idle()
        finally:path.write_bytes(original)

    def test_24_home_failure_is_setup_failure(self):
        f=self.f;path=f.root/'etc/passwd';original=path.read_text();path.write_text(original.replace(':/root:',':/missing-home:'))
        try:
            w=WS(f);self.assertEqual(w.login('root',f.password),'error')
            self.assertIn('session setup failed',w.events[-1]['message']);w.close();f.idle()
        finally:path.write_text(original)

    def test_25_canonical_busybox_integrity(self):
        f=self.f;path=f.root/'bin/busybox';path.chmod(0o777)
        try:
            w=WS(f);self.assertEqual(w.login('root',f.password),'error');w.close();f.idle()
        finally:path.chmod(0o755)

    def test_26_structured_diagnostics_redacted(self):
        f=self.f;f.diagnostics.flush();f.diagnostics.seek(0);raw=f.diagnostics.read().decode()
        for secret in [f.password,'WRONG_PASSWORD_SENTINEL','PRIVATE_TERMINAL_INPUT_SENTINEL',*f.secret_sentinels]:
            self.assertFalse(secret in raw,'Sensitive fixture data found in diagnostic stream; content withheld')
        records=[json.loads(line) for line in raw.splitlines() if line.startswith('{"event":"terminal_failure"')]
        reasons={r['reason'] for r in records}
        for reason in ('HASH_MISMATCH','POLICY_SHADOW_TRUST','PTY_OPEN','SHELL_EXEC','IDENTITY_HOME','POLICY_SHELL','IDENTITY_UID'):self.assertIn(reason,reasons)
        for r in records:self.assertEqual(set(r),{'event','stage','reason','errno'})
        # Restore conventional fixture policy for teardown/reuse.
        f.accounts();(f.root/'etc/shells').write_text('/bin/sh\n/bin/ash\n')


if __name__=='__main__':
    p=argparse.ArgumentParser();p.add_argument('--web',type=Path,required=True);p.add_argument('--helper',type=Path,required=True)
    p.add_argument('--assets',type=Path,required=True);p.add_argument('--vi',type=Path)
    p.add_argument('--music',type=Path)
    ARGS,rest=p.parse_known_args();unittest.main(argv=[__file__]+rest,verbosity=2)
