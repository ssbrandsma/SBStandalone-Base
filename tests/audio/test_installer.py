#!/usr/bin/env python3
"""Firmware installer sandbox tests. No actual device or firmware is touched."""
import hashlib,os,pathlib,shutil,subprocess,tempfile
ROOT=pathlib.Path(__file__).resolve().parents[2]
def md5(path):return hashlib.md5(path.read_bytes()).hexdigest()
with tempfile.TemporaryDirectory() as directory:
 base=pathlib.Path(directory);device=base/'root';stage=base/'stage';stage.mkdir()
 for name in ['usr/bin','etc/init.d','etc/default','proc','usr/share/jive/jive/net','usr/share/jive/applets/StandaloneRadio']:(device/name).mkdir(parents=True,exist_ok=True)
 originals={'usr/bin/jive':b'original native jive','usr/bin/jive_alsa':b'original alsa','usr/share/jive/jive/net/SlimProto.lua':b'original slim','usr/share/jive/applets/StandaloneRadio/StreamPlayer.lua':b'original radio','etc/init.d/squeezeplay':b'#!/bin/sh\ncase "$1" in\n start)\n echo start;;\n stopwdog) echo stop;;\nesac\n'}
 for name,data in originals.items():(device/name).write_bytes(data)
 (device/'etc/squeezeos.version').write_text('9.0.2 r17146\n');(device/'proc/cpuinfo').write_text('Hardware: Logitech Fab4 Board\n')
 shutil.copyfile(ROOT/'packaging/audio-diagnostics/audio-install.sh',stage/'audio-install.sh')
 for name in ['audio-jive','audio-jive_alsa','audio-SlimProto.lua','audio-StreamPlayer.lua']:(stage/name).write_text('new '+name)
 (stage/'audio-payload.md5').write_text(''.join(md5(stage/name)+'  '+name+'\n' for name in ['audio-jive','audio-jive_alsa','audio-SlimProto.lua','audio-StreamPlayer.lua']))
 (stage/'audio-native-firmware-version').write_text('9.0.2 r17146\n');(stage/'audio-platform').write_text('fab4\n');(stage/'audio-radio-original.md5').write_text(md5(device/'usr/share/jive/applets/StandaloneRadio/StreamPlayer.lua')+'\n');(stage/'audio-slimproto-original.md5').write_text(md5(device/'usr/share/jive/jive/net/SlimProto.lua')+'\n')
 def run(action,*args,ok=True):
  r=subprocess.run(['sh',str(stage/'audio-install.sh'),action,*map(str,args)],env=os.environ|{'SB_AUDIO_ROOT':str(device)},capture_output=True,text=True)
  assert (r.returncode==0)==ok,(r.returncode,r.stdout,r.stderr)
 run('preflight')
 (device/'etc/squeezeos.version').write_text('7.7.3 r16676\n');run('preflight',ok=False)
 (device/'etc/squeezeos.version').write_text('9.0.2 r17146\n')
 backup=base/'backup';run('install',backup)
 assert (device/'usr/bin/jive').read_text()=='new audio-jive'
 assert 'SB_AUDIO_DIAG_ENV_V2' in (device/'etc/init.d/squeezeplay').read_text()
 assert 'INTERVAL_MS=1000' in (device/'etc/default/sb-audio-diagnostics').read_text()
 # Exact previously patched Lua is accepted, unrelated revisions are not.
 config=device/'etc/default/sb-audio-diagnostics';config.write_text('export SB_AUDIO_DIAG_INTERVAL_MS=250\nexport SB_AUDIO_DIAG_HISTORY_SECONDS=60\n')
 second=base/'upgrade-backup';run('preflight');run('install',second)
 assert (device/'etc/init.d/squeezeplay').read_text().count('SB_AUDIO_DIAG_ENV_V2')==1
 assert 'INTERVAL_MS=250' in config.read_text()
 run('rollback',second)
 run('rollback',backup)
 for name,data in originals.items():assert (device/name).read_bytes()==data,name
 assert not (device/'etc/default/sb-audio-diagnostics').exists()
 # A changed Radio source is rejected without mutation.
 (device/'usr/share/jive/applets/StandaloneRadio/StreamPlayer.lua').write_text('different revision')
 run('preflight',ok=False)
 print('PASS firmware/platform/source/hash gates, installation journal and byte-exact rollback in fixture root')
