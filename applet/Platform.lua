-- Board identity, never instruction-set inference. No writes or subprocesses.
-- Central capability and path registry for baby, fab4 and rg35xxh. Shared
-- services must branch on these capabilities, not on machine-name checks.
local M = {}
local function read(path)
    local f=io.open(path,"r"); if not f then return "" end
    local s=f:read("*a"); f:close(); return s
end
-- Explicit Jive machine identity wins for the RG35XX H, whose AArch64
-- cpuinfo carries no "Hardware" line (System:getMachine() == "rg35xxh").
-- Baby/Fab4 stay cpuinfo-authoritative: any other machine value is ignored
-- so existing detection is bit-identical.
function M.detect(cpu, machine, model)
    cpu=cpu or read("/proc/cpuinfo")
    local board=cpu:match("Hardware%s*:%s*([^\n\r]+)")
    local name="unknown"
    if machine=="rg35xxh" then name="rg35xxh"
    elseif board=="Baby" or board=="Logitech MX25 Baby Board" or board=="Logitech Baby Board" then name="baby"
    elseif board=="Logitech Fab4 Board" then name="fab4"
    else
        -- Observed on device: AArch64 cpuinfo has no Hardware/model-name
        -- lines (CPU part 0xd03); the H616/H700 device tree reports model
        -- "sun50iw9" with no board string, so Jive machine identity stays
        -- authoritative and this is a backstop for plain-shell contexts.
        model=model or read("/proc/device-tree/model")
        if not board and model:find("sun50iw9",1,true) then name="rg35xxh" end
    end
    local caps=M.capabilities(name)
    return {name=name, cpu_arch=cpu:match("CPU architecture%s*:%s*([^\n\r]+)"),
        arch=caps.arch, memory_total=tonumber(read("/proc/meminfo"):match("MemTotal:%s*(%d+)")),
        has_usb=caps.has_usb, has_sd=caps.has_sd,
        has_battery=caps.has_battery, has_touch=caps.has_touch,
        has_sysv_ipc=caps.has_sysv_ipc, has_tinysc=caps.has_tinysc,
        port_preflight=caps.port_preflight, removable_storage=caps.removable_storage,
        firmware_pinned=caps.firmware_pinned,
        reap_orphans_at_init=caps.reap_orphans_at_init,
        display_width=caps.display_width, display_height=caps.display_height,
        display_bpp=tonumber(read("/sys/class/graphics/fb0/bits_per_pixel")),
        storage_root=M.paths(name).config_dir, extended_storage=caps.extended_storage}
end
-- Safe Jive machine probe: nil outside SqueezePlay (plain lua, fixtures).
function M.jiveMachine()
    local ok,machine=pcall(function() return System:getMachine() end)
    if ok and type(machine)=="string" then return machine end
    return nil
end
function M.detectJive() return M.detect(nil, M.jiveMachine()) end
local CAPABILITIES={
    baby={arch="armv5te",os="linux",has_wifi=true,has_audio=true,has_display=true,
        has_battery=false,has_usb=false,has_sd=false,has_touch=false,
        has_sysv_ipc=true,has_tinysc=false,port_preflight="never",
        extended_storage=true,removable_storage=false,firmware_pinned=true,
        reap_orphans_at_init=false,
        display_width=320,display_height=240},
    fab4={arch="armv6",os="linux",has_wifi=true,has_audio=true,has_display=true,
        has_battery=false,has_usb=true,has_sd=true,has_touch=true,
        has_sysv_ipc=true,has_tinysc=true,port_preflight="tinysc",
        extended_storage=false,removable_storage=true,firmware_pinned=true,
        reap_orphans_at_init=false,
        display_width=480,display_height=272},
    -- RG35XX H (Allwinner H700, Cortex-A53, 640x480, StockOS Ubuntu 22.04).
    -- has_usb stays false until the USB data path is verified on hardware.
    rg35xxh={arch="aarch64",os="linux",has_wifi=true,has_audio=true,has_display=true,
        has_battery=true,has_usb=false,has_sd=true,has_touch=false,
        has_sysv_ipc=false,has_tinysc=false,port_preflight="always",
        extended_storage=false,removable_storage=true,firmware_pinned=false,
        -- Jive can exit via os.exit() without applet teardown; the next
        -- boot reaps verified-own daemons before the port preflight.
        reap_orphans_at_init=true,
        display_width=640,display_height=480},
    unknown={arch="unknown",os="unknown",has_wifi=false,has_audio=false,has_display=false,
        has_battery=false,has_usb=false,has_sd=false,has_touch=false,
        has_sysv_ipc=false,has_tinysc=false,port_preflight="never",
        extended_storage=false,removable_storage=false,firmware_pinned=false,
        reap_orphans_at_init=false,
        display_width=320,display_height=240},
}
function M.capabilities(name)
    local caps=CAPABILITIES[name] or CAPABILITIES.unknown
    local copy={} for k,v in pairs(caps) do copy[k]=v end
    return copy
end
-- Filesystem layout. Environment overrides win (tests, StockOS launcher);
-- otherwise SqueezeOS paths for baby/fab4 and JIVE_HOME_DIR-derived paths
-- for rg35xxh. JIVE_HOME_DIR is exported by the SqueezeboxGo launcher.
function M.paths(name)
    local home=os.getenv("JIVE_HOME_DIR") or ""
    local function override(var) local v=os.getenv(var); if v and v~="" then return v end end
    local function pick(var,suffix,classic)
        local v=override(var); if v then return v end
        if name=="rg35xxh" and suffix and home~="" then return home..suffix end
        return classic
    end
    local root=pick("SB_APPLET_DIR","/userpath/applets/StandaloneBase","/usr/share/jive/applets/StandaloneBase")
    -- SD endurance: all daemon pidfiles, logs, sockets and transient state
    -- live RAM-backed on rg35xxh (native code resolves the same SB_RUN_DIR).
    local run=override("SB_RUN_DIR") or (name=="rg35xxh" and "/dev/shm/standalonebase" or "/tmp/standalonebase")
    local config_dir=pick("SB_CONFIG_DIR","/standalonebase","/mnt/storage/standalonebase")
    local settings_dir=pick("SB_SETTINGS_DIR","/userpath/settings","/etc/squeezeplay/userpath/settings")
    return {root=root,run=run,config_dir=config_dir,config=config_dir.."/config.json",settings_dir=settings_dir}
end
-- /proc sockets avoids depending on firmware-specific netstat switches.
function M.packageMatches(name, root)
    root=root or M.paths(name).root
    local target=read(root.."/build-target"):match("(%S+)")
    return not target or target==name
end
function M.portConflicts(reader)
    reader=reader or read
    local conflicts={}
    for _,proto in ipairs({"tcp","tcp6","udp","udp6"}) do
        for line in reader("/proc/net/"..proto):gmatch("[^\n]+") do
            local port,state=line:match("^%s*%d+:%s+%x+:(%x+)%s+%S+%s+(%x+)")
            if port and (proto:sub(1,3)=="udp" or state=="0A") then
                local n=tonumber(port,16)
                if n==9000 or n==3483 then conflicts[#conflicts+1]=proto..":"..n end
            end
        end
    end
    return conflicts
end
-- Init-time orphan reaping support. Returns the sorted unique pids from
-- procs ({pid=...,cmdline=...}) whose argv[0] is exactly root.."/"..exe for
-- a known daemon exe. Accepts raw (NUL-separated) or space-joined
-- cmdlines. Pure matching only; the caller enumerates and kills.
function M.ownDaemonPids(root, exes, procs)
    local out,seen={}, {}
    for _,p in ipairs(procs) do
        local pid=tonumber(p.pid)
        local argv0=p.cmdline and p.cmdline:match("^([^%s%z]+)") or nil
        if pid and argv0 then
            for _,exe in ipairs(exes) do
                if argv0==root.."/"..exe and not seen[pid] then
                    seen[pid]=true; out[#out+1]=pid; break
                end
            end
        end
    end
    table.sort(out)
    return out
end
-- SqueezeboxGo bundle SlimServer carrying the stock artwork path. The
-- caller probes existence; SqueezeOS trees simply match nothing.
-- ImageViewer is intentionally excluded: its sandbox has neither pcall
-- nor os, so no uninstall-safe guard can be expressed there.
function M.artworkPatchTargets(goRoot)
    local roots, seen, targets = {}, {}, {}
    local function add(r)
        if r and r ~= "" and not seen[r] then seen[r] = true; roots[#roots + 1] = r end
    end
    add(goRoot); add("/opt/squeezebox-go")
    for _, root in ipairs(roots) do
        targets[#targets + 1] = root .. "/jive/share/jive/jive/slim/SlimServer.lua"
    end
    return targets
end
return M
