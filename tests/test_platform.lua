local root=arg[1]
local P=dofile(root.."/applet/Platform.lua")
assert(P.detect("Hardware : Logitech Fab4 Board\nCPU architecture: 6TEJ\n").name=="fab4")
for _,b in ipairs({"Baby","Logitech MX25 Baby Board","Logitech Baby Board"}) do
 assert(P.detect("Hardware : "..b.."\n").name=="baby")
end
assert(P.detect("Processor : ARMv6\nHardware : Other\n").name=="unknown")
assert(not P.detect("Hardware : Logitech Fab4 Board\n").extended_storage)
print("Platform identity tests passed")

local function fixture(path)
 if path=="/proc/net/tcp" then return " 0: 00000000:2328 00000000:0000 0A\n 1: 00000000:0D9B 00000000:0000 01\n" end
 if path=="/proc/net/udp6" then return " 0: 00000000000000000000000000000000:0D9B 00000000000000000000000000000000:0000 07\n" end
 return ""
end
local conflicts=P.portConflicts(fixture)
assert(#conflicts==2 and conflicts[1]=="tcp:9000" and conflicts[2]=="udp6:3483")
assert(#P.portConflicts(function() return "" end)==0)

-- rg35xxh is a first-class platform: explicit Jive machine identity wins,
-- other machine values never override cpuinfo (baby/fab4 unchanged).
assert(P.detect("Processor : AArch64\n", "rg35xxh").name=="rg35xxh")
assert(P.detect("Hardware : Logitech Fab4 Board\n", "rg35xxh").name=="rg35xxh")
assert(P.detect("Hardware : Logitech Fab4 Board\n", "fab4").name=="fab4")
assert(P.detect("Hardware : Baby\n", "baby").name=="baby")
assert(P.detect("Hardware : Baby\n", "weird").name=="baby")
assert(P.detect("garbage", "baby").name=="unknown")
assert(P.detect("Processor : ARMv6\nHardware : Other\n", nil).name=="unknown")
-- Observed device-tree backstop (plain-shell contexts only; Jive machine wins).
assert(P.detect("CPU architecture: 8\nCPU part : 0xd03\n", nil, "sun50iw9").name=="rg35xxh")
assert(P.detect("CPU architecture: 8\n", "squeezeplay", "sun50iw9").name=="rg35xxh")
assert(P.detect("CPU architecture: 8\n", nil, "bcm2711").name=="unknown")
assert(P.detect("Hardware : Other\n", nil, "sun50iw9").name=="unknown")
local rg=P.detect("", "rg35xxh")
assert(rg.arch=="aarch64" and rg.display_width==640 and rg.display_height==480)
assert(rg.extended_storage==false and rg.has_sd==true and rg.has_sysv_ipc==false)
assert(rg.has_tinysc==false and rg.port_preflight=="always" and rg.removable_storage==true)
assert(rg.firmware_pinned==false and rg.has_battery==true and rg.has_touch==false)
local baby=P.detect("Hardware : Baby\n")
assert(baby.arch=="armv5te" and baby.port_preflight=="never" and baby.extended_storage==true)
assert(baby.has_sysv_ipc==true and baby.firmware_pinned==true)
local fab4=P.detect("Hardware : Logitech Fab4 Board\n")
assert(fab4.arch=="armv6" and fab4.port_preflight=="tinysc" and fab4.has_touch==true)
assert(fab4.has_tinysc==true and fab4.removable_storage==true)
local caps=P.capabilities("rg35xxh")
assert(caps.has_audio and caps.has_display and caps.has_wifi and caps.os=="linux")
assert(P.capabilities("baby").firmware_pinned==true and P.capabilities("fab4").has_tinysc==true)
assert(P.capabilities("unknown").has_audio==false and P.capabilities("bogus").name==nil)
local bp=P.paths("baby")
assert(bp.root=="/usr/share/jive/applets/StandaloneBase")
assert(bp.config=="/mnt/storage/standalonebase/config.json")
assert(bp.settings_dir=="/etc/squeezeplay/userpath/settings")
-- rg35xxh paths resolve under JIVE_HOME_DIR when the launcher exports it.
local home=os.getenv("JIVE_HOME_DIR")
local rp=P.paths("rg35xxh")
if home and home~="" then
 assert(rp.root==home.."/userpath/applets/StandaloneBase")
 assert(rp.config==home.."/standalonebase/config.json")
 assert(rp.settings_dir==home.."/userpath/settings")
 print("rg35xxh JIVE_HOME_DIR path resolution passed")
else
 assert(rp.root=="/usr/share/jive/applets/StandaloneBase")
 print("rg35xxh fallback path resolution passed")
end
-- Run directory: RAM-backed on rg35xxh (SD endurance), classic elsewhere.
local runOverride=os.getenv("SB_RUN_DIR")
local function expectRun(platform,default)
 if runOverride and runOverride~="" then assert(P.paths(platform).run==runOverride,platform)
 else assert(P.paths(platform).run==default,platform) end
end
expectRun("baby","/tmp/standalonebase")
expectRun("fab4","/tmp/standalonebase")
expectRun("rg35xxh","/dev/shm/standalonebase")
expectRun("unknown","/tmp/standalonebase")
print("rg35xxh platform identity tests passed")

-- Init-time orphan reaping: Jive can exit via os.exit() without applet
-- teardown, leaving daemons behind; the next boot must find exactly this
-- package's daemons (no prefix over-match, no foreign roots).
assert(P.detect("", "rg35xxh").reap_orphans_at_init==true)
assert(P.detect("Hardware : Baby\n").reap_orphans_at_init==false)
assert(P.detect("Hardware : Logitech Fab4 Board\n").reap_orphans_at_init==false)
assert(P.detect("garbage", nil).reap_orphans_at_init==false)
assert(P.capabilities("rg35xxh").reap_orphans_at_init==true)
assert(P.capabilities("baby").reap_orphans_at_init==false)
assert(P.capabilities("fab4").reap_orphans_at_init==false)
local reapExes={"sbproxy","sbbase","sbbase-network","sbwebserver","sbwebserver-network","sbvpn","sbupnp"}
local reapRoot="/opt/squeezebox-go/config/jive-home/userpath/applets/StandaloneBase"
local reapProcs={
 {pid=26217,cmdline=reapRoot.."/sbproxy --listen 127.0.0.1:8765"},
 {pid=26227,cmdline=reapRoot.."/sbbase-network\0--music-network"},
 {pid=26227,cmdline=reapRoot.."/sbbase-network --music-network"},
 {pid=99,cmdline="/usr/share/jive/applets/StandaloneBase/sbproxy --listen 127.0.0.1:8765"},
 {pid=100,cmdline="/bin/sh "..reapRoot.."/storage-setup.sh"},
 {pid=101,cmdline=reapRoot.."/sb-storage-helper --probe"},
 {pid=102,cmdline=reapRoot.."/sbproxy-evil"},
 {pid=103,cmdline=""},
 {pid=104},
 {pid="notapid",cmdline=reapRoot.."/sbvpn --config x"},
}
local victims=P.ownDaemonPids(reapRoot,reapExes,reapProcs)
assert(#victims==2 and victims[1]==26217 and victims[2]==26227)
assert(#P.ownDaemonPids(reapRoot,reapExes,{})==0)
assert(#P.ownDaemonPids(reapRoot,{},reapProcs)==0)
print("orphan reap candidate tests passed")

-- SqueezeboxGo bundle artwork-patch targets (explicit-path patching).
-- SlimServer only: the viewer sandbox has no guardable names.
local aptDefault=P.artworkPatchTargets(nil)
assert(#aptDefault==1)
assert(aptDefault[1]=="/opt/squeezebox-go/jive/share/jive/jive/slim/SlimServer.lua")
local aptCustom=P.artworkPatchTargets("/mnt/pogo")
assert(#aptCustom==2 and aptCustom[1]=="/mnt/pogo/jive/share/jive/jive/slim/SlimServer.lua")
assert(aptCustom[2]==aptDefault[1])
assert(#P.artworkPatchTargets("/opt/squeezebox-go")==1)
assert(#P.artworkPatchTargets("")==1)
print("artwork patch target tests passed")
