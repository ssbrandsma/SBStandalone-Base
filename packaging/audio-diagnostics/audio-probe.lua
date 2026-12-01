-- Eager native binding/ABI check only. Does not initialize Framework or audio.
assert(_VERSION == 'Lua 5.1', 'Lua ABI mismatch')
local decode=require('squeezeplay.decode')
assert(type(decode.diagnosticStream)=='function', 'Native telemetry binding missing')
local system=require('os')
local platform=system.getenv('SB_AUDIO_PLATFORM')
if platform=='baby' or platform=='fab4' then
 local name=platform..'_bsp'
 local binding,message=package.loadlib('/usr/lib/lua/5.1/'..name..'.so','luaopen_'..name)
 assert(type(binding)=='function', message or 'BSP ABI mismatch')
 print('PASS device BSP dynamic binding; BSP initialization was not called')
else
 print('UNAVAILABLE device BSP check: no hardware platform selected')
end
print('PASS native Lua/telemetry dynamic binding; no UI/audio initialized')
