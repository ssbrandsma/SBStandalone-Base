local oo = require("loop.simple")
local Applet = require("jive.Applet")
local Framework = require("jive.ui.Framework")
local SimpleMenu = require("jive.ui.SimpleMenu")
local Textarea = require("jive.ui.Textarea")
local Window = require("jive.ui.Window")
local Timer = require("jive.ui.Timer")
local SlimServer = require("jive.slim.SlimServer")
local Player = require("jive.slim.Player")
local migrationLog = require("jive.utils.log").logger("StandaloneBase")
local Platform = require("applets.StandaloneBase.Platform")
local platform = Platform.detectJive()
local paths = Platform.paths(platform.name)
local StorageManager = require("applets.StandaloneBase.StorageManager")
local ExtendedStorageState = require("applets.StandaloneBase.ExtendedStorageState")
local TimeSync = require("applets.StandaloneBase.TimeSync")
local RemoteBridge = require("applets.StandaloneBase.RemoteBridge")
local ServerMigration = require("applets.StandaloneBase.ServerMigration")
local NetworkAddress = require("applets.StandaloneBase.NetworkAddress")
local ImageRender = require("applets.StandaloneBase.ImageRender")
local Artwork = require("applets.StandaloneBase.Artwork")
local InstallerCompat = require("applets.StandaloneBase.InstallerCompat")
local HttpTrace = require("applets.StandaloneBase.HttpTrace")
local FirmwareUpdates = require("applets.StandaloneBase.FirmwareUpdates")
local AlarmPlayback = require("applets.StandaloneBase.AlarmPlayback")
local LifecycleHeartbeat = require("applets.StandaloneBase.LifecycleHeartbeat")
local lfs = require("lfs")
local io, os, tonumber, tostring = io, os, tonumber, tostring
local ipairs, pairs, math, pcall, string = ipairs, pairs, math, pcall, string
local require, type, table = require, type, table
local appletManager = appletManager
local jnt = jnt
-- module() rebinds the chunk environment without a _G fallback, so every
-- global used below must be captured here (require/type/table included).
local require = require
module(..., Framework.constants)
oo.class(_M, Applet)

local ROOT = paths.root
local RUN = paths.run
local CONFIG = paths.config
-- rg35xxh keeps the artwork cache RAM-backed; baby/fab4 keep sbdata.
local imageCacheEnv=platform.name=="rg35xxh" and "SB_IMAGE_CACHE_ROOT="..RUN.."/image-cache" or nil
local function defaultServices()
 local services={
    { name="HTTPS Proxy", exe="sbproxy", args="--listen 127.0.0.1:8765" },
    { name="Bootstrap service", exe="sbbase", args="--config "..CONFIG },
    { name="Webserver", exe="sbwebserver", args="--web-root "..ROOT.." --config-dir "..paths.config_dir, env=imageCacheEnv },
 }
 local vpn=io.open(ROOT.."/sbvpn","rb")
 if vpn then vpn:close();services[#services+1]={name="VPN Manager",exe="sbvpn",
    args="--config "..paths.config_dir.."/vpn --runtime "..RUN.."/vpn"} end
 return services
end
local SERVICES=defaultServices()
local started = false
local checkedInitialPlayerSelection = false

function getStandaloneImageURL(self, url, width, height, mime)
    return ImageRender.artworkUrl(url, width, height, mime)
end

function getStandaloneArtworkURL(self, url, width, height)
    return Artwork.route(url, width, height)
end

local storage = StorageManager:new(ROOT)
local SETTINGS_DIR = paths.settings_dir
local SERVER_SETTINGS = {
    "ChooseMusicSource.lua",
    "Playback.lua",
    "SlimDiscovery.lua",
}
local ARTWORK_PATCH = ROOT.."/patch-squeezeplay-artwork.sh"

local function patchArtworkRouting()
    -- On an Applet Installer reboot this prepares the active firmware file for
    -- the next SqueezePlay process. Package deployment runs the same helper
    -- before restarting SqueezePlay, so the change takes effect immediately.
    os.execute("chmod 755 "..ARTWORK_PATCH.." >/dev/null 2>&1")
    local log=" >>"..RUN.."/artwork-patch.log 2>&1"
    local ok=os.execute(ARTWORK_PATCH..log)==0
    -- SqueezeboxGo carries the same stock artwork path at bundle locations;
    -- existence-gated so SqueezeOS behavior is unchanged.
    for _,target in ipairs(Platform.artworkPatchTargets(os.getenv("SQUEEZEBOX_GO_ROOT"))) do
        local probe=io.open(target,"r")
        if probe then
            probe:close()
            os.execute(ARTWORK_PATCH.." "..string.format("%q",target).." "..string.format("%q",ROOT)..log)
        end
    end
    return ok
end

-- mysqueezebox.com has been retired, but older SqueezePlay builds can retain
-- its SlimServer object and continuously retry its Comet connection.  Besides
-- wasting resources, those retries make the Radio show a misleading
-- "Connecting to Standalone Base" overlay while the loopback server is fine.
-- Disconnect only the retired cloud object; never touch the local LMS object.
local function suppressRetiredCloudServer()
    for _,server in SlimServer:iterate() do
        local ok,name=pcall(function() return server:getName() end)
        if ok and name == "mysqueezebox.com" then
            -- UI code can call connect() again after a normal disconnect.
            -- Shadow the instance methods so the retired service stays inert.
            if not server._standaloneBaseCloudBlocked then
                server._standaloneBaseCloudBlocked=true
                server.connect=function() return nil end
                server.reconnect=function() return nil end
            end
            pcall(function() server:disconnect() end)
        end
    end
end

local function redirectBootstrapServer()
    for _,name in ipairs(SERVER_SETTINGS) do
        local path=SETTINGS_DIR.."/"..name
        local f=io.open(path,"r")
        if f then
            local original=f:read("*a"); f:close()
            local updated,changed=ServerMigration.migrateSettingsText(name,original)
            if changed then
                local backup=path..".pre-standalonebase"
                local b=io.open(backup,"r")
                if b then b:close() else
                    b=io.open(backup,"w")
                    if b then b:write(original); b:close() end
                end
                local tmp=path..".standalonebase.tmp"
                local out=io.open(tmp,"w")
                if out then
                    out:write(updated); out:close()
                    os.rename(tmp,path)
                end
            end
        end
    end
end

local function redirectLiveBootstrapServer()
    local ok,choose=pcall(function() return appletManager:loadApplet("ChooseMusicSource") end)
    local chooseSettings=ok and choose and choose:getSettings() or nil
    local okDiscovery,discovery=pcall(function() return appletManager:loadApplet("SlimDiscovery") end)
    local discoverySettings=okDiscovery and discovery and discovery:getSettings() or nil
    local changedChoose,changedDiscovery=ServerMigration.migrateLiveSettings(chooseSettings,discoverySettings)
    if changedChoose then
        pcall(function()
            appletManager:callService("setPollList",chooseSettings.poll)
            choose:storeSettings()
        end)
    end
    if changedDiscovery then pcall(function() discovery:storeSettings() end) end
    return changedChoose or changedDiscovery
end

local function connectToLocalServer()
    local localServer
    for _,server in SlimServer:iterate() do
        if server.id == ServerMigration.LOCAL_UUID then localServer=server; break end
    end
    if not localServer then return false end
    pcall(function() localServer:connect() end)
    local ok,player=pcall(function() return appletManager:callService("getCurrentPlayer") end)
    if not ok or not player then return false end
    if not checkedInitialPlayerSelection then
        local localPlayer = Player:getLocalPlayer()
        if localPlayer and localPlayer:getSlimServer() then
            checkedInitialPlayerSelection = true
            local discovery = appletManager:loadApplet("SlimDiscovery")
            local replacement = ServerMigration.localPlayerForOrphanSelection(
                discovery and discovery:getSettings(), player, localPlayer)
            if replacement then
                migrationLog:info("StandaloneBase: recovering stale local player selection ",
                    player:getId(), " -> ", replacement:getId())
                Player:setCurrentPlayer(replacement)
                player = replacement
            end
        end
    end
    local current=player:getSlimServer()
    if current ~= localServer and current
        and (current.id == ServerMigration.BOOTSTRAP_UUID or current:getName() == ServerMigration.BOOTSTRAP_NAME) then
        return pcall(function() player:connectToServer(localServer) end)
    end
    return current == localServer
end

local function pidPath(s) return RUN.."/"..s.exe..".pid" end
local function matchesProcess(s,pid)
    if type(pid)~="string" or not pid:match("^[1-9]%d*$") then return false end
    local f=io.open("/proc/"..pid.."/cmdline","rb");if not f then return false end
    local raw=f:read(4096);f:close()
    local expected=ROOT.."/"..s.exe..((s.args or "")~="" and (" "..s.args) or "")
    return raw and raw:gsub("%z"," "):gsub("%s+$","")==expected
end
local function alive(s)
    local f=io.open(pidPath(s),"r")
    local pid=f and f:read("*l");if f then f:close() end
    if matchesProcess(s,pid) then return true,pid end
    -- Read /proc directly: forking grep from a large Jive VM can fail even
    -- while the much smaller native service is healthy. Recover bookkeeping
    -- after missing/stale PID files without starting another listener.
    local found
    for candidate in lfs.dir("/proc") do
        if matchesProcess(s,candidate) then
            if found then
                migrationLog:error("Duplicate service processes require review: ",s.exe)
                return false,nil,true
            end
            found=candidate
        end
    end
    if not found then return false end
    local pending=pidPath(s)..".new"
    f=io.open(pending,"w")
    if f then
        local written=f:write(found,"\n");local closed=f:close()
        if not (written and closed and matchesProcess(s,found) and os.rename(pending,pidPath(s))) then os.remove(pending) end
    end
    return matchesProcess(s,found),found
end
local function launch(s)
    local running,_,ambiguous=alive(s)
    if running then return true end
    if ambiguous then return false end
    os.remove(pidPath(s))
    os.execute("chmod 755 "..ROOT.."/"..s.exe.." >/dev/null 2>&1")
    local env="SB_RUN_DIR="..RUN.." "..(s.env and (s.env.." ") or "")
    local cmd="( "..env..ROOT.."/"..s.exe.." "..s.args.." >>"..RUN.."/"..s.exe..".log 2>&1 & pid=$!; "..
        (s.once and ("echo $pid >"..pidPath(s).." )") or
        ("sleep 1; if kill -0 $pid >/dev/null 2>&1; then echo $pid >"..pidPath(s).."; else rm -f "..pidPath(s).."; fi )"))
    os.execute(cmd)
    return s.once or alive(s)
end
local function stop(s)
    local running,pid=alive(s)
    if running then os.execute("kill "..pid.." >/dev/null 2>&1") end
    os.remove(pidPath(s))
end
-- Every daemon this package can leave behind, including variants absent
-- from SERVICES at init time (the network swap and UPnP append later).
local REAP_EXES={"sbproxy","sbbase","sbbase-network","sbwebserver","sbwebserver-network","sbvpn","sbupnp"}
-- Platforms where Jive is an app that can exit via os.exit() without applet
-- teardown (no free(), no JIVE_EVENT_QUIT): daemons from the previous
-- session survive as orphans and would trip the port preflight. Reap only
-- processes whose argv[0] is exactly one of our daemon paths, then drop
-- stale pidfiles/state so this boot starts like a clean reboot.
-- Single-Jive invariant (launcher-enforced): anything matching is ours from
-- a dead session. Survivors fail closed at the preflight as before.
local function reapVictims()
    local procs={}
    for _,exe in ipairs(REAP_EXES) do
        local f=io.open(RUN.."/"..exe..".pid","r")
        if f then
            local pid=tonumber(f:read("*l")); f:close()
            if pid then
                local c=io.open("/proc/"..tostring(pid).."/cmdline","rb")
                if c then local cmd=c:read("*a"); c:close(); procs[#procs+1]={pid=pid,cmdline=cmd} end
            end
        end
    end
    -- Full sweep: the shell only enumerates "pid cmdline" lines; all
    -- matching stays in Lua so no shell pattern touches our paths.
    local scan=RUN.."/reap.scan"
    os.execute("for f in /proc/[0-9]*/cmdline; do p=${f#/proc/}; p=${p%%/*}; "..
        "c=$(tr '\\0' ' ' <\"$f\" 2>/dev/null); [ -n \"$c\" ] && echo \"$p $c\"; done >"..
        string.format("%q",scan).." 2>/dev/null")
    local s=io.open(scan,"r")
    if s then
        for line in s:lines() do
            local pid,rest=line:match("^(%d+)%s+(.*)$")
            if pid then procs[#procs+1]={pid=tonumber(pid),cmdline=rest} end
        end
        s:close()
    end
    os.remove(scan)
    return Platform.ownDaemonPids(ROOT,REAP_EXES,procs)
end
local function reapGone(pid)
    local c=io.open("/proc/"..tostring(pid).."/cmdline","rb")
    if not c then return true end
    local cmd=c:read("*a"); c:close()
    return #Platform.ownDaemonPids(ROOT,REAP_EXES,{{pid=pid,cmdline=cmd}})==0
end
local function reapOrphans()
    local victims=reapVictims()
    if #victims==0 then migrationLog:info("StandaloneBase: orphan reap clean; no stale daemons"); return end
    for _,pid in ipairs(victims) do os.execute("kill "..tostring(pid).." >/dev/null 2>&1") end
    for _=1,20 do
        local pending=false
        for _,pid in ipairs(victims) do if not reapGone(pid) then pending=true; break end end
        if not pending then break end
        os.execute("sleep 0.1 >/dev/null 2>&1")
    end
    for _,pid in ipairs(victims) do
        if not reapGone(pid) then
            migrationLog:warn("StandaloneBase: orphan "..tostring(pid).." ignored SIGTERM; SIGKILL")
            os.execute("kill -9 "..tostring(pid).." >/dev/null 2>&1")
        end
    end
    -- Drop stale pidfiles/state (logs stay for forensics). Dirs stay; only contents go.
    local rm="rm -f"
    for _,exe in ipairs(REAP_EXES) do rm=rm.." "..string.format("%q",RUN.."/"..exe..".pid") end
    rm=rm.." "..string.format("%q",RUN.."/fence.status").." "..string.format("%q",RUN.."/firmware.state")
    os.execute(rm.." >/dev/null 2>&1")
    os.execute("find "..string.format("%q",RUN.."/vpn").." "..string.format("%q",RUN.."/image-cache")..
        " -mindepth 1 -delete >/dev/null 2>&1")
    for _,pid in ipairs(victims) do
        migrationLog:warn("StandaloneBase: reaped orphan pid "..tostring(pid)..
            (reapGone(pid) and "" or " (STILL ALIVE; preflight will arbitrate)"))
    end
end
local function refreshConfig()
    local f=io.open(CONFIG,"r")
    if f then f:close() else os.execute("cp "..ROOT.."/config.json "..CONFIG) end
end
function init(self)
    if started then return end
    -- Custom categories default above info/warn; without this not a single
    -- migrationLog line reaches jive.log (HttpTrace sets its own likewise).
    if migrationLog.setLevel then migrationLog:setLevel("info") end
    SERVICES=defaultServices()
    if platform.name == "unknown" or not Platform.packageMatches(platform.name) then
        migrationLog:error("StandaloneBase: unsupported board; services not started")
        return
    end
    if platform.reap_orphans_at_init then reapOrphans() end
    local arbitration=false
    if platform.name == "fab4" then
        local policy=io.open(paths.config_dir.."/tinysc-arbitration.enabled","r")
        if policy then policy:close(); arbitration=true end
    end
    local preflight=platform.port_preflight=="always"
        or (platform.port_preflight=="tinysc" and not arbitration)
    if preflight then
        local conflicts=Platform.portConflicts()
        if #conflicts > 0 then
            migrationLog:error("StandaloneBase: ports occupied: ", table.concat(conflicts,", "),
                platform.name=="rg35xxh" and "; stop the other local server, then retry"
                or "; inspect TinySC via Settings > Advanced > Squeezebox Server, then retry")
            return
        end
    end
    local musicMarker=io.open("/var/run/standalonebase/music-idle-test.enabled","r")
    if musicMarker then
        musicMarker:close()
        for _,name in ipairs({"MusicIdleFence.lua","MusicProduction.lua","NativeMusicOwnership.lua","OwnershipBinding.lua","MusicOwnership.lua","OwnershipDecoder.lua","sbmusic-session","sbbase-music","sbwebserver-music","sbmusic-metadata-helper"}) do
            local file=io.open(ROOT.."/"..name,"rb")
            if file then file:close() else musicMarker=nil;break end
        end
        if not musicMarker then migrationLog:warn("Ignoring incomplete developer music qualification bundle") end
    end
    if musicMarker then
        local firmware=io.open("/etc/squeezeos.version","r")
        local version=firmware and firmware:read("*l")
        if firmware then firmware:close() end
        if platform.name~="fab4" or not arbitration or version~="7.7.3 r16676" then
            migrationLog:error("Music qualification: firmware/arbitration refused");return
        end
        -- Capture function identities before loading any producer modules.
        -- Keeping the mutable Playback class itself would bless later hooks.
        local stockPlayback={}
        for key,value in pairs(require("jive.audio.Playback")) do stockPlayback[key]=value end
        self.musicStockPlayback=stockPlayback
        self.musicStockSend=require("jive.net.SlimProto").send
        local fence,reason=require("applets.StandaloneBase.MusicIdleFence").install()
        if not fence then migrationLog:error("Music qualification: ",reason);return end
        self.musicFence=fence
        SERVICES={SERVICES[1],{name="Music qualification session",exe="sbmusic-session",once=true,
            args="--base "..ROOT.."/sbbase-music --web "..ROOT.."/sbwebserver-music --helper "..ROOT.."/sbmusic-metadata-helper "..
            "--root '/media/sda1/mp3/Fleetwood Mac - Rumors-1977-FAF' --database /dev/standalone-music-test/library-wp4a3b.db "..
            "--token /var/run/sb-music-owner/token --catalog "..CONFIG.." --web-config "..paths.config_dir.." --web-root "..ROOT.." --port 80"}}
    end
    local upnp=io.open(ROOT.."/sbupnp","rb")
    if upnp then
        upnp:close()
        local networkBase=io.open(ROOT.."/sbbase-network","rb")
        local networkWeb=io.open(ROOT.."/sbwebserver-network","rb")
        local firmwareFile=io.open("/etc/squeezeos.version","r")
        local firmwareVersion=firmwareFile and firmwareFile:read("*l")
        if firmwareFile then firmwareFile:close() end
        local networkProfile=require("applets.StandaloneBase.NetworkProfile")
        local qualified,profileReason=networkProfile.allowed(platform.name,firmwareVersion,arbitration)
        if qualified and not networkProfile.runtime(ROOT,platform.name) then qualified=false;profileReason="incomplete_or_stale_network_package" end
        if not qualified then migrationLog:warn("Network playback unavailable: ",profileReason or "unsupported profile") end
        if networkBase and networkWeb and not self.musicFence and qualified then
            networkBase:close();networkWeb:close()
            os.execute("mkdir -m 700 /var/run/standalonebase /var/run/sb-music-owner >/dev/null 2>&1")
            local previousMarker=io.open("/var/run/standalonebase/music-fence.enabled","r")
            if previousMarker then previousMarker:close() end
            local marker=io.open("/var/run/standalonebase/music-fence.enabled","w")
            if marker then
                marker:close()
                local fence,reason=require("applets.StandaloneBase.PlaybackFenceV6").install()
                if fence then
                    self.networkFence=fence
                    self.networkFenceMarker=not previousMarker
                    SERVICES[2]={name="Bootstrap and music",exe="sbbase-network",args="--music-network --ownership-token /var/run/sb-music-owner/token --music-http-port 80 --config "..CONFIG..(arbitration and " --tinysc-arbitration" or "")}
                    SERVICES[3]={name="Webserver",exe="sbwebserver-network",args="--web-root "..ROOT.." --config-dir "..paths.config_dir,
                        env=imageCacheEnv}
                else
                    if not previousMarker then os.remove("/var/run/standalonebase/music-fence.enabled") end
                    migrationLog:error("Network decoder fence unavailable: ",reason)
                end
            end
        else
            if networkBase then networkBase:close() end
            if networkWeb then networkWeb:close() end
        end
        SERVICES[#SERVICES+1]={name="Network Music",exe="sbupnp",args="--daemon"}
    end
    started=true
    if arbitration then
        os.execute("mkdir -m 700 /var/run/standalonebase >/dev/null 2>&1")
        os.remove("/var/run/standalonebase/heartbeat.stop")
    end
    os.execute("mkdir -p "..RUN.." "..paths.config_dir)
    os.execute("chmod 755 "..ROOT.."/sb-terminal-helper "..ROOT.."/svgpngrenderer "..ROOT.."/sb-storage-helper "..ROOT.."/storage-setup.sh "..ROOT.."/storage-boot.sh >/dev/null 2>&1")
    redirectBootstrapServer()
    patchArtworkRouting()
    HttpTrace.apply()
    InstallerCompat.apply()
    suppressRetiredCloudServer()
    self.failures={}; self.backoff={}
    launch(SERVICES[1])
    refreshConfig()
    for i=2,#SERVICES do if not launch(SERVICES[i]) then self.failures[SERVICES[i].exe]=1 end end
    if upnp then self.networkMusic=require("applets.StandaloneBase.NetworkMusic").new(self) end
    self.timeSync=TimeSync.new(); self.timeSync:start()
    self.remoteBridge=RemoteBridge(); self.remoteBridge:init()
    local vpnOk,Vpn=pcall(require,"applets.StandaloneBase.Vpn")
    if vpnOk and type(Vpn)=="table" and type(Vpn.new)=="function" then self.vpn=Vpn.new(self) end
    if self.musicFence then
        local attempts,busy,expired=0,false,false
        self.musicStartupTimer=Timer(500,function()
            attempts=attempts+1
            if attempts>40 then
                expired=true;self.musicStartupTimer:stop();migrationLog:error("Music qualification: bridge startup deadline");return
            end
            if busy then return end
            local options={enabled=true,
                fence=self.musicFence,qualifiedFirmware=true,tokenPath="/var/run/sb-music-owner/token",
                stockPlayback=self.musicStockPlayback,stockSend=self.musicStockSend,
                ready=function() migrationLog:info("MUSIC_INITIAL_IDLE admitted; no autoplay") end,
                fault=function(reason) migrationLog:error("MUSIC_PRODUCTION refused: ",reason) end}
            busy=true
            local module=require("applets.StandaloneBase.MusicProduction")
            module.readiness(options,function(ready)
                busy=false
                if expired or not ready or not self.musicFence then return end
                self.musicProduction=module.new(options)
                self.musicStartupTimer:stop()
                if not self.musicProduction then migrationLog:error("Music qualification: composition refused") end
            end)
        end)
        self.musicStartupTimer:start()
    end
    if platform.extended_storage then self.firmwareUpdates=FirmwareUpdates.new(self,self.remoteBridge); self.firmwareUpdates:start() end
    self.alarmPlayback=AlarmPlayback.new()
    jnt:subscribe(self.alarmPlayback)
    redirectLiveBootstrapServer()
    self.monitor=Timer(15000,function() self:supervise() end); self.monitor:start()
    if arbitration then
        self.lifecycleHeartbeat=LifecycleHeartbeat.new(Framework,Timer)
        self.lifecycleHeartbeat:start()
        self.lifecycleGuardTimer=Timer(1000,function()
            self.lifecycleGuardTimer=nil
            local latch=io.open("/var/run/standalonebase/tinysc.latch","r")
            if latch then
                latch:close()
                -- A deliberate Base takeover is not a TinySC crash.
                pcall(function() appletManager:callService("SCGuardianTimer","stop") end)
            end
        end,true)
        self.lifecycleGuardTimer:start()
    end
    -- A firmware upgrade can leave sbdata intact while removing its boot
    -- support. Recover asynchronously after reinstall, never during check().
    if platform.extended_storage then
    self.storageRecoveryTimer=Timer(2000,function()
        self.storageRecoveryTimer=nil
        local status=storage:check()
        if tonumber(status.REPAIR_SUPPORTED)==1 or tonumber(status.RECOVERY_SUPPORTED)==1 then
            local operation=tonumber(status.REPAIR_SUPPORTED)==1 and storage.startRepair or storage.startRecovery
            operation(storage,nil,function(exitCode, result)
                self.storageRecoveryResult=result
                self.storageRecoveryFailed=exitCode~=0
            end)
        end
    end,true)
    self.storageRecoveryTimer:start()
    end
end
function startServices(self)
    for _,s in ipairs(SERVICES) do if not launch(s) then self.failures[s.exe]=1 end end
end
function supervise(self)
    if self.firmwareUpdates and self.firmwareUpdates:busy() then return end
    -- Preserve the ordinary bootstrap/web service if the optional network
    -- runtime repeatedly fails its platform or resource admission at startup.
    if SERVICES[2].exe=="sbbase-network" and not alive(SERVICES[2]) and
        (self.failures["sbbase-network"] or 0)>=5 then
        for _,index in ipairs({2,3}) do
            local service=SERVICES[index]
            if self.backoff[service.exe] then self.backoff[service.exe]:stop();self.backoff[service.exe]=nil end
            stop(service)
        end
        local ordinary=defaultServices()
        SERVICES[2]=ordinary[2];SERVICES[3]=ordinary[3]
        if self.networkFenceMarker then os.remove("/var/run/standalonebase/music-fence.enabled");self.networkFenceMarker=nil end
        migrationLog:error("Network music runtime unavailable; restoring bootstrap and web services")
        launch(SERVICES[2]);launch(SERVICES[3])
    end
    suppressRetiredCloudServer()
    redirectLiveBootstrapServer()
    connectToLocalServer()
    for _,s in ipairs(SERVICES) do
        if not alive(s) then
            local n=(self.failures[s.exe] or 0)+1; self.failures[s.exe]=n
            if not s.once and n <= 5 and not self.backoff[s.exe] then
                self.backoff[s.exe]=Timer(math.min(60000,n*5000),function() self.backoff[s.exe]=nil; launch(s) end,true)
                self.backoff[s.exe]:start()
            end
        else self.failures[s.exe]=0 end
    end
end
function menu(self)
    -- Network Playback remains in the existing Standalone settings window.
    local window=Window("text_list","Standalone Base")
    local menu=SimpleMenu("menu")
    for _,s in ipairs(SERVICES) do menu:addItem({text=s.name..": "..(alive(s) and "Running" or "Stopped")}) end
    if self.networkMusic then menu:addItem({text=self:string("NETWORK_MUSIC_NETWORK_PLAYBACK"),callback=function() self.networkMusic:settings() end}) end
    if platform.extended_storage then menu:addItem({text="Extended Storage",callback=function() self:storageMenu() end}) end
    menu:addItem({text="Web Access",callback=function() if not self.remoteBridge:isInjecting() then self:webAccessMenu() end end})
    if self.vpn then menu:addItem({text=self:string("VPN_TITLE"),callback=function()self.vpn:menu()end}) end
    if self.firmwareUpdates then menu:addItem({text="Custom Firmware Updates",callback=function() self.firmwareUpdates:menu() end}) end
	local version="0.7.5";local versionFile=io.open(ROOT.."/build-version","r")
	if versionFile then local value=versionFile:read(64);versionFile:close();if value then version=value:gsub("[\r\n].*","") end end
	menu:addItem({text="Version: "..version})
    window:addWidget(menu); window:show()
end
function webAccessMenu(self)
    local window=Window("text_list","Web Access")
    local menu=SimpleMenu("menu")
    menu:setHeaderWidget(Textarea("help_text","Pair a browser without SSH. Pairing actions must be selected on the physical Radio."))
    menu:addItem({text="Secure Web Pairing Code",callback=function() if not self.remoteBridge:isInjecting() then self:showPairingCode(window,true) end end})
    menu:addItem({text="Reset Device Certificate...",callback=function() if not self.remoteBridge:isInjecting() then self:confirmCertificateReset(window) end end})
    menu:addItem({text="Device Certificate",callback=function() if not self.remoteBridge:isInjecting() then self:showDeviceCertificate(window) end end})
    menu:addItem({text="Show Pairing Code",callback=function() if not self.remoteBridge:isInjecting() then self:showPairingCode(window) end end})
    menu:addItem({text="Revoke All Web Sessions",callback=function() if not self.remoteBridge:isInjecting() then self:confirmWebRevoke(window) end end})
    window:addWidget(menu); window:show()
end
function confirmCertificateReset(self,previous)
    local window=Window("text_list","Reset Device Certificate?")
    local menu=SimpleMenu("menu")
    menu:setHeaderWidget(Textarea("help_text","Advanced recovery only. This changes device identity, closes secure sessions and revokes browser pairing. Every browser must compare the NEW full fingerprint on this device before pairing again. Existing VPN profiles and credentials are preserved."))
    menu:addItem({text="Cancel",callback=function() window:hide() end})
    menu:addItem({text="Reset certificate and revoke sessions",callback=function()
        if self.remoteBridge:isInjecting() then return end
        self.remoteBridge:webAccess("certificate-reset",function(data,err)
            window:hide()
            if err or not data or not data:match('"ok"%s*:%s*true') then self:webAccessError(previous,"Certificate reset failed. Existing identity was preserved; check clock, entropy and storage.")
            else self:showDeviceCertificate(previous) end
        end)
    end})
    window:addWidget(menu);window:show()
end
function showDeviceCertificate(self,previous)
    self.remoteBridge:webAccess("certificate",function(data,err)
        if err or not data then self:webAccessError(previous,"Secure portal status unavailable."); return end
        local available=data:match('"available"%s*:%s*true')
        local fingerprint=data:match('"fingerprint"%s*:%s*"([A-Fa-f0-9:]+)"')
        local port=tonumber(data:match('"port"%s*:%s*(%d+)')) or 443
        local address=NetworkAddress.current()
        local window=Window("text_list","Device Certificate")
        local menu=SimpleMenu("menu")
        menu:setHeaderWidget(Textarea("help_text","Before entering a pairing code, inspect the certificate in your browser. Compare ALL SHA-256 groups below. Continue only if every group matches. Never accept an unexpected changed certificate."))
        menu:addItem({text=available and "HTTPS available" or "HTTPS unavailable",style="item_info"})
        if address then menu:addItem({text="https://"..address..(port==443 and "" or ":"..port),style="item_info"}) end
        if fingerprint and #fingerprint==95 then
            menu:addItem({text="SHA-256 certificate fingerprint",style="item_info"})
            for first=1,95,24 do menu:addItem({text=fingerprint:sub(first,math.min(first+22,95)),style="item_info"}) end
        else menu:addItem({text="Certificate unavailable. Check clock and storage.",style="item_info"}) end
        window:addWidget(menu);window:show()
    end)
end
function showPairingCode(self,previous,secure)
    self.remoteBridge:webAccess(secure and "secure-start" or "start",function(data,err)
        if err or not data then self:webAccessError(previous,"Could not create a pairing code."); return end
        local pin=data:match('"pin"%s*:%s*"(%d%d%d%d%d%d)"')
        local seconds=tonumber(data:match('"expiresIn"%s*:%s*(%d+)')) or 120
        if not pin then self:webAccessError(previous,"The pairing service returned an invalid response."); return end
        if previous then previous:hide() end
        local window=Window("text_list","Web Access")
        window:setAllowScreensaver(false)
        local menu=SimpleMenu("menu")
        menu:setHeaderWidget(Textarea("help_text",secure and "First compare the browser certificate fingerprint with Device Certificate. Then enter this HTTPS-only code. Screen capture is disabled while this code is active." or "This code authorizes ordinary HTTP management only. For secure provisioning use Secure Web Pairing Code."))
        local pinItem={text="Pairing code: "..pin:sub(1,3).." "..pin:sub(4,6)}
        local address=NetworkAddress.current()
        local securePort=tonumber(data:match('"https_port"%s*:%s*(%d+)')) or 443
        local addressItem={text=address and ("Web access: "..(secure and "https://" or "http://")..address..(secure and securePort~=443 and (":"..securePort) or "")) or "Web access: IP address unavailable",style="item_info"}
        local expiresItem={text="Expires in 02:00",style="item_info"}
        menu:addItem(pinItem); menu:addItem(addressItem); menu:addItem(expiresItem)
        local remaining=seconds
        local timer
        timer=Timer(1000,function()
            remaining=remaining-1
            if remaining<=0 then timer:stop(); menu:setText(expiresItem,"Code expired")
            else menu:setText(expiresItem,string.format("Expires in %02d:%02d",math.floor(remaining/60),remaining%60)) end
        end); timer:start()
        menu:addItem({text="Cancel Pairing",callback=function() timer:stop(); self.remoteBridge:webAccess("cancel",function() end); window:hide() end})
        window:addWidget(menu); window:show()
    end)
end
function confirmWebRevoke(self,previous)
    local window=Window("text_list","Revoke Web Sessions?")
    local menu=SimpleMenu("menu")
    menu:setHeaderWidget(Textarea("help_text","Every paired browser will be logged out immediately."))
    menu:addItem({text="Cancel",callback=function() window:hide() end})
    menu:addItem({text="Revoke All",callback=function()
        if self.remoteBridge:isInjecting() then return end
        self.remoteBridge:webAccess("revoke-all",function(data,err)
            window:hide(); if err or not data then self:webAccessError(previous,"Session revocation failed.") else self:webAccessError(previous,"All web sessions were revoked.") end
        end)
    end})
    window:addWidget(menu); window:show()
end
function webAccessError(self,previous,message)
    if previous then previous:hide() end
    local window=Window("text_list","Web Access")
    local menu=SimpleMenu("menu"); menu:setHeaderWidget(Textarea("help_text",message))
    menu:addItem({text="Close",callback=function() window:hide() end})
    window:addWidget(menu); window:show()
end
function storageMenu(self)
    local s=storage:check()
    local window=Window("text_list","Extended Storage")
    local menu=SimpleMenu("menu")
    menu:addItem({text="Status: "..ExtendedStorageState.statusLabel(s.STATUS),style="item_info"})
    if storage.process then
        menu:setHeaderWidget(Textarea("help_text","Recovering Extended Storage after firmware update. Please wait; do not restart yet."))
    elseif self.storageRecoveryFailed and s.STATUS~="ACTIVE" and s.STATUS~="REBOOT_REQUIRED" then
        menu:setHeaderWidget(Textarea("help_text","Extended Storage recovery stopped safely. See /tmp/sbstorage.log. Existing data and the previous applet tree were retained."))
    elseif s.STATUS=="ACTIVE" then
        menu:addItem({text="Capacity: "..ExtendedStorageState.mibFromKb(s.TOTAL_KB),style="item_info"})
        menu:addItem({text="Used: "..ExtendedStorageState.mibFromKb(s.USED_KB),style="item_info"})
        menu:addItem({text="Free: "..ExtendedStorageState.mibFromKb(s.FREE_KB),style="item_info"})
        menu:addItem({text="Applet storage: Extended Storage",style="item_info"})
    elseif tonumber(s.REPAIR_SUPPORTED)==1 then
        menu:setHeaderWidget(Textarea("help_text","Existing Extended Storage data is intact. Repair startup integration to restore boot support without erasing or replacing the applets."))
    elseif tonumber(s.RECOVERY_SUPPORTED)==1 then
        menu:setHeaderWidget(Textarea("help_text","Existing Extended Storage needs recovery, not initialization. Recovery runs automatically after Standalone Base starts. See /tmp/sbstorage.log if it cannot complete."))
    elseif s.STATUS=="AVAILABLE" then
        menu:setHeaderWidget(Textarea("help_text","Additional internal storage is available on this Radio."))
        if tonumber(s.INITIALIZATION_SUPPORTED)==1 then
            menu:addItem({text="Initialize Storage",callback=function() self:confirmStorageInitialization() end})
        else menu:addItem({text="Initialization prerequisites unavailable. See /tmp/sbstorage-check.log",style="item_info"}) end
    elseif s.STATUS=="REBOOT_REQUIRED" then
        menu:setHeaderWidget(Textarea("help_text","Extended Storage is ready. Restart the Radio to activate it."))
        menu:addItem({text="Restart Now",callback=function() appletManager:callService("reboot") end})
    else
        menu:setHeaderWidget(Textarea("help_text","Extended Storage cannot be initialized on the detected storage layout. Diagnostic details: /tmp/sbstorage-check.log."))
    end
    if not storage.process and tonumber(s.REINITIALIZATION_SUPPORTED)==1 then
        menu:addItem({text="Erase and reinitialize Extended Storage",callback=function()
            self:confirmStorageErasure()
        end})
    end
    if not storage.process and tonumber(s.REPAIR_SUPPORTED)==1 then
        menu:addItem({text="Repair startup integration (preserve data)",callback=function()
            if self.remoteBridge and self.remoteBridge:isInjecting() then return end
            storage:startRepair(nil,function(exitCode,result)
                self.storageRecoveryFailed=exitCode~=0
                self.storageRecoveryResult=result
                window:hide(); self:storageMenu()
            end)
        end})
    end
    window:addWidget(menu); window:show()
end

function confirmStorageInitialization(self)
    local window=Window("text_list","Initialize Extended Storage?")
    local menu=SimpleMenu("menu")
    menu:setHeaderWidget(Textarea("help_text","This creates or erases a dedicated approximately 64 MB storage volume in internal flash and migrates current applets to it. The normal firmware and settings storage will not be erased. A restart will be required."))
    menu:addItem({text="Cancel",callback=function() window:hide() end})
    menu:addItem({text="Initialize",callback=function() window:hide(); self:startStorageInitialization() end})
    window:addWidget(menu); window:show()
end

function confirmStorageErasure(self)
    if self.remoteBridge and self.remoteBridge:isInjecting() then return end
    local s=storage:check()
    if storage.process or tonumber(s.REINITIALIZATION_SUPPORTED)~=1 then return end
    local window=Window("text_list","Erase Extended Storage?")
    local menu=SimpleMenu("menu")
    menu:setHeaderWidget(Textarea("help_text","Permanently erase ALL data on Extended Storage: installed applets, custom stations, caches and backups. Only the dedicated sbdata volume is erased; firmware and normal settings outside it remain unchanged. Current applets will be copied back. This cannot be undone. A restart is required."))
    menu:addItem({text="Cancel",callback=function() window:hide() end})
    menu:addItem({text="Erase all data and reinitialize",callback=function()
        if self.remoteBridge and self.remoteBridge:isInjecting() then return end
        window:hide()
        self:startStorageInitialization(true)
    end})
    window:addWidget(menu); window:show()
end

function startStorageInitialization(self,eraseExisting)
    if eraseExisting then
        if self.remoteBridge and self.remoteBridge:isInjecting() then return end
        local s=storage:check()
        if storage.process or tonumber(s.REINITIALIZATION_SUPPORTED)~=1 then return end
    end
    local window=Window("text_list","Extended Storage")
    window:setAllowScreensaver(false)
    local menu=SimpleMenu("menu")
    local stageItem={text="Checking system...",style="item_info"}
    menu:addItem(stageItem); window:addWidget(menu); window:show()
    local function progress(status)
        local text=ExtendedStorageState.stageText(status.STAGE)
        if text then menu:setText(stageItem,text) end
    end
    local function done(exitCode,status)
        if exitCode==0 then self:storageSuccess(window)
        else self:storageError(window,tonumber(status.EXIT_CODE) or exitCode,status.ERROR) end
    end
    local ok
    if eraseExisting then ok=storage:startReinitialization(progress,done)
    else ok=storage:startInitialization(progress,done) end
    if not ok then self:storageError(window,1) end
end

function storageSuccess(self,previous)
    if previous then previous:hide() end
    local window=Window("text_list","Extended Storage")
    local menu=SimpleMenu("menu")
    menu:setHeaderWidget(Textarea("help_text","Extended Storage initialized successfully. Your applets have been migrated. Restart the Radio to activate Extended Storage."))
    menu:addItem({text="Restart Now",callback=function() appletManager:callService("reboot") end})
    menu:addItem({text="Later",callback=function() window:hide() end})
    window:addWidget(menu); window:show()
end

function storageError(self,previous,exitCode,reason)
    if previous then previous:hide() end
    local window=Window("text_list","Extended Storage")
    local menu=SimpleMenu("menu")
    menu:setHeaderWidget(Textarea("help_text",ExtendedStorageState.errorText(exitCode,reason)))
    menu:addItem({text="Error code: "..tostring(exitCode),style="item_info"})
    menu:addItem({text="Close",callback=function() window:hide() end})
    window:addWidget(menu); window:show()
end
function getStandaloneStorageInfo(self) return storage:getStorageInfo() end
function getStandaloneStorageCompatibility(self) return storage:getCompatibility() end
function getStandaloneStorageStatus(self) return storage:getStorageStatus() end
function getStandaloneStoragePreparation(self) return storage:getStoragePreparation() end
function verifyStandaloneStorage(self) return storage:verifyStorage() end
function free(self)
    if self.networkMusic then self.networkMusic:stop();self.networkMusic=nil end
    if self.networkFenceMarker then os.remove("/var/run/standalonebase/music-fence.enabled");self.networkFenceMarker=nil end
    if self.musicStartupTimer then self.musicStartupTimer:stop();self.musicStartupTimer=nil end
    if self.musicProduction then self.musicProduction:shutdown();self.musicProduction=nil end
    if self.musicFence then self.musicFence:shutdown();self.musicFence=nil end
    if self.lifecycleHeartbeat then self.lifecycleHeartbeat:stop(); self.lifecycleHeartbeat=nil end
    if self.lifecycleGuardTimer then self.lifecycleGuardTimer:stop(); self.lifecycleGuardTimer=nil end
    if self.firmwareUpdates then self.firmwareUpdates:stop(); self.firmwareUpdates=nil end
    if self.monitor then self.monitor:stop() end
    if self.storageRecoveryTimer then self.storageRecoveryTimer:stop(); self.storageRecoveryTimer=nil end
    if self.timeSync then self.timeSync:stop(); self.timeSync=nil end
    if self.vpn then self.vpn:stop();self.vpn=nil end
    if self.remoteBridge then self.remoteBridge:stop(); self.remoteBridge=nil end
    storage:stop()
    for _,t in pairs(self.backoff or {}) do t:stop() end
    for i=#SERVICES,1,-1 do stop(SERVICES[i]) end
    started=false; return true
end

return _M
