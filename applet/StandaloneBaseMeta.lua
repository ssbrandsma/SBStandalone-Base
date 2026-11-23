local oo = require("loop.simple")
local AppletMeta = require("jive.AppletMeta")
local CrashArchive = require("applets.StandaloneBase.CrashArchive")
local Platform = require("applets.StandaloneBase.Platform")
local hasCrashArchive = Platform.detectJive().name ~= "rg35xxh"
local appletManager = appletManager
local jiveMain = jiveMain
module(...)
oo.class(_M, AppletMeta)

function jiveVersion(meta) return 1, 1 end
function defaultSettings(meta) return { enabled = true, customFirmwareUpdates = false } end
function registerApplet(meta)
    -- All metas register before firmware CrashLog.configureApplet executes.
    -- Install this before loading Base: even a failed runtime must not upload
    -- whole retained crash reports through the legacy cloud client.
    if hasCrashArchive then CrashArchive.install(appletManager) end
    meta:registerService("getStandaloneStorageInfo")
    meta:registerService("getStandaloneStorageCompatibility")
    meta:registerService("getStandaloneImageURL")
    meta:registerService("getStandaloneArtworkURL")
    local applet = appletManager:loadApplet("StandaloneBase")
    jiveMain:addItem(meta:menuItem("standaloneBase", "home", "STANDALONE_BASE",
        function() applet:menu() end, 90))
end

return _M
