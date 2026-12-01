#!/usr/bin/env python3
"""Stage a flat firmware-overlay payload into the existing applet package."""
import argparse,hashlib,json,pathlib,shutil
p=argparse.ArgumentParser();p.add_argument('root',type=pathlib.Path);p.add_argument('platform',choices=['baby','fab4']);p.add_argument('stage',type=pathlib.Path);a=p.parse_args()
def sha(path):return hashlib.sha256(path.read_bytes()).hexdigest()
art=a.root/'artifacts/audio-diagnostics'/a.platform
manifest=json.loads((art/'build-manifest.json').read_text())
rejections=a.root/'packaging/audio-diagnostics/rejected-builds.json'
if rejections.exists():
 for rejected in json.loads(rejections.read_text()):
  if rejected['platform']==a.platform and (rejected.get('native_flow_deployment_blocked') or rejected['jive_sha256']==manifest['binaries']['jive']['payload']['sha256']):
   raise SystemExit('Refusing known rejected native payload: '+rejected['reason'])
assert manifest['platform']==a.platform
for name,digest in manifest['instrumentation_sources'].items():assert sha(a.root/'scripts'/name)==digest,'Native instrumentation generator is stale'
assert manifest['flow_header_sha256']==sha(a.root/'native/common/audio_flow.h'),'Native flow build is stale'
assert manifest['capture_header_sha256']==sha(a.root/'native/common/audio_capture.h'),'Native capture build is stale'
assert manifest['redaction_header_sha256']==sha(a.root/'native/common/audio_diag_redact.h'),'Native redaction build is stale'
assert manifest['native_header_sha256']==sha(a.root/'native/common/audio_diag.h'),'Native build is stale'
version=(a.root/'VERSION').read_text().strip()
runtime={k:manifest[k] for k in ['schema','platform','instrumentation_sources','flow_header_sha256','capture_header_sha256','reported_firmware_version','instrumentation','source_revision','firmware_profile','hardware_qualified','exact_installed_firmware_match','native_header_sha256','redaction_header_sha256','recipes']}
runtime['dynamic_dependencies']={exe:manifest['binaries'][exe]['payload']['needed'] for exe in ['jive','jive_alsa']}
runtime.update(base_version=version,supported_firmware='9.0.2',fresh_audio_source_revision='766b6a8b3c3c7722d586125b068b47facf9d4a77',binaries={})
for exe in ['jive','jive_alsa']:
 source=art/'instrumented'/('audio-'+exe)
 assert sha(source)==manifest['binaries'][exe]['payload']['sha256'],f'Stale {exe}'
 shutil.copyfile(source,a.stage/source.name);runtime['binaries'][exe]=sha(source)
for name in ['sbbase','sbwebserver','sbproxy']:
 runtime['binaries'][name]=sha(a.stage/name)
shutil.copyfile(art/'instrumented/SlimProto.lua',a.stage/'audio-SlimProto.lua')
slim_original=(art/'baseline/SlimProto.lua').read_bytes()
slim_legacy=slim_original.decode().replace('function _handleDisconnect(self, reason)','function _handleDisconnect(self, reason)\n\tif reason == "timeout" then\n\t\tlocal diag = require("squeezeplay.decode").diagnosticTimeout\n\t\tif diag then diag() end\n\tend').encode()
(a.stage/'audio-slimproto-original.md5').write_text(hashlib.md5(slim_original).hexdigest()+'\n'+hashlib.md5(slim_legacy).hexdigest()+'\n')
for name in ['audio-install.sh','audio-probe.lua','SQUEEZEPLAY-LICENSE','SPEEX-LICENSE','AUDIO-NATIVE-SOURCE-NOTICES']:
 shutil.copyfile(a.root/'packaging/audio-diagnostics'/name,a.stage/name)
radio=a.root/'artifacts/audio-diagnostics/radio'
rm=json.loads((radio/'radio-manifest.json').read_text())
assert sha(radio/'StreamPlayer.lua')==rm['instrumented_sha256']
shutil.copyfile(radio/'StreamPlayer.lua',a.stage/'audio-StreamPlayer.lua')
runtime['radio_hook']=rm
(a.stage/'audio-firmware-manifest.json').write_text(json.dumps(runtime,sort_keys=True,separators=(',',':'))+'\n')
assert (a.stage/'audio-firmware-manifest.json').stat().st_size<4096
(a.stage/'audio-native-firmware-version').write_text(manifest['reported_firmware_version']+'\n')
payload=['audio-native-firmware-version','audio-SlimProto.lua','audio-jive','audio-jive_alsa','audio-StreamPlayer.lua','audio-probe.lua','audio-firmware-manifest.json']
(a.stage/'audio-payload.md5').write_text(''.join(hashlib.md5((a.stage/name).read_bytes()).hexdigest()+'  '+name+'\n' for name in payload))
(a.stage/'audio-platform').write_text(a.platform+'\n')
(a.stage/'audio-native-firmware-version').write_text(manifest['reported_firmware_version']+'\n')
# On-device MD5 validates copying; offline SHA-256 identifies/authenticates artifacts.
(a.stage/'audio-radio-original.md5').write_text(rm['original_md5']+'\n'+rm['normalized_original_md5']+'\n')
print(f'Staged native {a.platform} 9.0.2 overlay; device qualification is pending')
