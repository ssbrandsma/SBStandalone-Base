#!/usr/bin/env python3
"""Exact static ARM/musl adapter under QEMU, disposable accounts only.
Run as root inside a private mount namespace. No shell or PTY is launched.
Credentials travel through inherited socket FD 3, never argv/env/output.
"""
import argparse,crypt,json,os,secrets,shutil,socket,struct,subprocess,tempfile
from contextlib import contextmanager
from pathlib import Path
p=argparse.ArgumentParser();p.add_argument('--probe',type=Path,required=True);p.add_argument('--busybox',type=Path,required=True);p.add_argument('--output',type=Path,required=True);p.add_argument('--cpu',default='arm926');a=p.parse_args()
assert os.geteuid()==0
@contextmanager
def safe_root():
 root=Path(tempfile.mkdtemp(prefix='sb-terminal-arm-account-'));proc=root/'proc';proc.mkdir()
 subprocess.run(['mount','--bind','/proc',str(proc)],check=True)
 try:yield root
 finally:
  subprocess.run(['umount',str(proc)],check=True)
  if os.path.ismount(proc):raise RuntimeError('refusing recursive cleanup through mounted proc')
  shutil.rmtree(root)
result={'cpu':a.cpu,'scope':'QEMU user-mode exact ARM/musl account adapter; no device modifications','cases':[]}
with safe_root() as directory:
 root=Path(directory);root.chmod(0o755)
 for name in ('etc','bin','root'):(root/name).mkdir(mode=0o755)
 (root/'SB_TERMINAL_SYNTHETIC_ACCOUNT_FIXTURE').write_text('disposable\n')
 shutil.copyfile(a.busybox,root/'bin/busybox');(root/'bin/busybox').chmod(0o755)
 for name in ('sh','login'):(root/'bin'/name).symlink_to('busybox')
 (root/'etc/passwd').write_text('root:x:0:0:fixture:/root:/bin/sh\n')
 (root/'etc/group').write_text('root:x:0:\n')
 (root/'etc/nsswitch.conf').write_text('passwd: files\ngroup: files\nshadow: files\n')
 (root/'etc/squeezeos.version').write_text('9.0.2 r17160\n')
 password=secrets.token_urlsafe(24)
 hashed=crypt.crypt(password,'$1$fixture$')
 (root/'etc/shadow').write_text('root:'+hashed+':13826:0:99999:7:::\n');(root/'etc/shadow').chmod(0o644)
 def check(name,expected,credential=password,allow_root=True):
  parent,child=socket.socketpair(socket.AF_UNIX,socket.SOCK_SEQPACKET)
  actions=[(os.POSIX_SPAWN_DUP2,child.fileno(),3)]
  # Pipe stdout is metadata only. Keep socket descriptors distinct from stdout.
  read,write=os.pipe();actions.extend([(os.POSIX_SPAWN_DUP2,write,1)])
  argv=['qemu-arm','-cpu',a.cpu,str(a.probe),str(root)]
  pid=os.posix_spawnp(argv[0],argv,{'PATH':os.environ['PATH']},file_actions=actions)
  child.close();os.close(write)
  body=bytes([int(allow_root)])+b'root\0'+credential.encode()+b'\0'
  parent.sendall(b'SBT2\x07\0'+struct.pack('!H',len(body))+body)
  with os.fdopen(read) as stream:raw=stream.read()
  parent.close();_,status=os.waitpid(pid,0);assert os.waitstatus_to_exitcode(status)==0,(name,status)
  assert password not in raw and hashed not in raw,'sensitive fixture data in probe output'
  record=json.loads(raw);assert record['reason']==expected,(name,record)
  if expected=='OK':assert record['ok'] and record['uid']==record['gid']==0
  else:assert not record['ok']
  result['cases'].append({'name':name,**record})
 check('factory_MD5_correct','OK')
 check('factory_MD5_wrong','HASH_MISMATCH','invalid-synthetic-password')
 check('root_permission_required','POLICY_ROOT',allow_root=False)
 (root/'etc/shadow').chmod(0o666);check('writable_shadow_denied','POLICY_SHADOW_TRUST')
 (root/'etc/shadow').chmod(0o644);(root/'etc/squeezeos.version').write_text('unverified profile\n');check('other_profile_0644_denied','POLICY_SHADOW_TRUST')
 (root/'etc/shadow').chmod(0o600);check('other_profile_private_shadow','OK')
 (root/'etc/squeezeos.version').write_text('9.0.2 r17160\n');(root/'etc/shadow').chmod(0o644)
 (root/'bin/busybox').chmod(0o777);check('writable_BusyBox_denied','POLICY_SHELL');(root/'bin/busybox').chmod(0o755)
 os.chown(root/'etc/shadow',65534,0);check('nonroot_shadow_denied','POLICY_SHADOW_TRUST');os.chown(root/'etc/shadow',0,0)
 (root/'etc/shadow').write_text('root:!'+hashed+':13826:0:99999:7:::\n');check('locked_account','POLICY_LOCKED')
 (root/'etc/shadow').write_text('root:'+hashed+':0:0:99999:7:::\n');check('must_change','POLICY_MUST_CHANGE')
 (root/'etc/shadow').write_text('root:'+hashed+':13826:0:99999:7::1:\n');check('expired_account','POLICY_ACCOUNT_EXPIRED')
a.output.parent.mkdir(parents=True,exist_ok=True);a.output.write_text(json.dumps(result,indent=2)+'\n');print(json.dumps(result,indent=2))
