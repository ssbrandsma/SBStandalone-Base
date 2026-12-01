#!/usr/bin/env python3
"""Fail-closed ELF checks against an independently built same-profile baseline.
Passing does not establish compatibility with unknown installed firmware."""
import argparse, hashlib, json, pathlib, re, subprocess

def digest(p):return hashlib.sha256(p.read_bytes()).hexdigest()
def describe(path,readelf):
    def run(*args):return subprocess.check_output([readelf,*args,str(path)],text=True)
    header=run('-h');attributes=run('-A');dynamic=run('-d');versions=run('-V');program=run('-l')
    symbols=run('-s','-D','-W');exports=[]
    for line in symbols.splitlines():
        fields=line.split()
        if len(fields)>=8 and fields[4] in ('GLOBAL','WEAK') and fields[6]!='UND':exports.append(fields[7])
    return dict(sha256=digest(path),size_bytes=path.stat().st_size,
        needed=sorted(re.findall(r'Shared library: \[(.*?)\]',dynamic)),
        symbol_versions=sorted(set(re.findall(r'Name: ([A-Za-z0-9_.]+)',versions))),
        interpreter=re.findall(r'interpreter: (.*?)\]',program),
        cpu_arch=re.findall(r'Tag_CPU_arch: (.*)',attributes),
        flags=re.findall(r'Flags:\s*(.*)',header),exports=sorted(set(exports)),
        rpath=re.findall(r'\((?:RPATH|RUNPATH)\).*',dynamic))

def main():
    p=argparse.ArgumentParser();p.add_argument('--platform',choices=['baby','fab4'],required=True);p.add_argument('--artifacts',type=pathlib.Path,required=True);p.add_argument('--source',type=pathlib.Path,required=True);p.add_argument('--recipes',type=pathlib.Path,required=True);p.add_argument('--readelf',default='readelf');p.add_argument('--reference-root',type=pathlib.Path);a=p.parse_args()
    report=dict(schema=2,platform=a.platform,instrumentation='audio-diag-3',source_revision=subprocess.check_output(['git','-C',str(a.source),'rev-parse','HEAD'],text=True).strip(),
        reported_firmware_version=(a.artifacts/'reported-firmware-version').read_text().strip(),firmware_profile='9.0.2 public-source reconstruction',exact_installed_firmware_match=False,hardware_qualified=False,
        deployment_status='targets Baby/Fab4 firmware 9.0.2 only; requires device ABI/library preflight and hardware qualification',
        flow_header_sha256=digest(a.artifacts/'instrumented/audio_flow.h'),capture_header_sha256=digest(a.artifacts/'instrumented/audio_capture.h'),redaction_header_sha256=digest(a.artifacts/'instrumented/audio_diag_redact.h'),native_header_sha256=digest(a.artifacts/'instrumented/sb_audio_diag.h'),recipes={f.name:digest(f) for f in sorted(a.recipes.glob('*.patch'))},binaries={})
    report['instrumentation_sources']={pathlib.Path(line.split(None,1)[1]).name:line.split()[0] for line in (a.artifacts/'instrumentation-sources.sha256').read_text().splitlines()}
    if (a.artifacts/'baseline/config.h').read_bytes()!=(a.artifacts/'instrumented/config.h').read_bytes():raise SystemExit('Instrumentation changed configure feature selection')
    for exe in ['jive','jive_alsa']:
        base=describe(a.artifacts/'baseline'/exe,a.readelf);native=describe(a.artifacts/'instrumented'/exe,a.readelf)
        for key in ['needed','symbol_versions','interpreter','cpu_arch','flags']:
            if base[key]!=native[key]:raise SystemExit(f'{exe}: changed {key}: {base[key]} -> {native[key]}')
        missing=set(base['exports'])-set(native['exports'])
        if missing:raise SystemExit(f'{exe}: lost exports: {sorted(missing)}')
        if native['rpath']!=base['rpath'] or any('/usr/lib' not in item for item in native['rpath']):raise SystemExit(f'{exe}: changed or non-system RPATH')
        expected_arch='v5TE' if a.platform=='baby' else 'v6'
        if native['cpu_arch']!=[expected_arch]:raise SystemExit(f'{exe}: wrong CPU architecture: {native["cpu_arch"]}')
        if native['interpreter']!=['/lib/ld-linux.so.3']:raise SystemExit(f'{exe}: wrong loader')
        if any('atomic' in n or 'slimserver' in n for n in native['needed']):raise SystemExit('Unexpected runtime dependency')
        payload=describe(a.artifacts/'instrumented'/('audio-'+exe),a.readelf)
        for key in ['needed','symbol_versions','interpreter','cpu_arch','flags','exports','rpath']:
            if payload[key]!=native[key]:raise SystemExit(f'{exe}: stripping changed {key}')
        report['binaries'][exe]=dict(baseline=base,instrumented=native,payload=payload,matching_profile_abi=True)
        if a.reference_root:
            original=describe(a.reference_root/exe,a.readelf)
            checks=dict(loader=original['interpreter']==native['interpreter'],no_new_needed=set(native['needed'])<=set(original['needed']),no_new_symbol_versions=set(native['symbol_versions'])<=set(original['symbol_versions']),no_lost_exports=set(original['exports'])<=set(native['exports']))
            report['binaries'][exe]['saved_device_reference']=dict(sha256=original['sha256'],checks=checks)
            if not all(checks.values()):raise SystemExit(f'{exe}: saved device ABI check failed: {checks}')
    (a.artifacts/'build-manifest.json').write_text(json.dumps(report,indent=2)+'\n')
    print('PASS same-profile ELF ABI/dependencies; device qualification remains gated')
if __name__=='__main__':main()
