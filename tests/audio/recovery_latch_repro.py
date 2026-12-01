#!/usr/bin/env python3
"""Extract the unchanged recovery function for a deterministic control-flow
counterexample. Uses synthetic status inputs, never audio measurements.
Run the generated module with the matching SqueezePlay Lua interpreter.
"""
import argparse,hashlib,json,pathlib
p=argparse.ArgumentParser(description=__doc__);p.add_argument('--source',type=pathlib.Path,required=True);p.add_argument('--output',type=pathlib.Path,required=True);a=p.parse_args()
source=a.source.read_text();start=source.index('function StreamPlayer:_audioRecoveryTick()');end=source.index('\nfunction StreamPlayer:_watchdogTick()',start);function=source[start:end].strip()
prefix='''local DECODE_UNDERRUN=2
local status={audioState=2,decodeState=1,decodeFull=4000,outputFull=10000}
local resumes=0
local decode={status=function() return status end,resumeAudio=function() resumes=resumes+1 end}
local StreamPlayer={}
'''
suffix='''
local instance=setmetatable({playbackActive=true,intentionalStop=false,paused=false,
 ownership={canStart=function() return true end},desiredStation={},
 hookedPlayback={sentOutputUnderrunEvent=true,decodeThreshold=2048},
 audioUnderrunRecovered=false,log={warn=function() end},
 _standbyFence=function() return false end,
 _resetAudioRecovery=function(self) self.audioUnderrunRecovered=false end},{__index=StreamPlayer})
instance:_audioRecoveryTick()
assert(resumes==1)
-- A healthy/autostart interval and a second underrun happen between timer polls.
-- Stock Playback can auto-pause again; the timer next sees UNDERRUN once more.
status={audioState=2,decodeState=1,decodeFull=200000,outputFull=3497984}
instance:_audioRecoveryTick()
assert(resumes==1, "Counterexample no longer reproduces; review the recovery implementation")
print('{"scope":"synthetic status control-flow counterexample using unchanged deployed function, not hardware/audio metrics","first_underrun_resumes":1,"after_second_underrun_resumes":1,"recovery_suppressed":true}')
'''
a.output.mkdir(parents=True,exist_ok=True);(a.output/'recovery-latch-repro.lua').write_text(prefix+function+suffix,newline='\n');(a.output/'function-provenance.json').write_text(json.dumps({'source_sha256':hashlib.sha256(a.source.read_bytes()).hexdigest(),'function_sha256':hashlib.sha256(function.encode()).hexdigest(),'unchanged_function':True,'scope':'Code-path reproduction with synthetic statuses; no production metric values are generated'},indent=2)+'\n')
