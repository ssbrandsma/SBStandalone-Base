-- Keep firmware crash reports local, before CrashLog.configureApplet scans.
local fs=require("lfs")
local os=require("os")
local type,pcall=type,pcall
local logger=require("jive.utils.log").logger("StandaloneBase.crashlogs")
local M={}
local lastAttempt
local function reportPath(path)
    return type(path)=="string" and path:match("^/root/crashlog%.[^/]*$")~=nil
end
local function pending()
    for name in fs.dir("/root") do
        if name:match("^crashlog%.") then return true end
    end
    return false
end
function M.archive()
    local ok,found=pcall(pending)
    if not ok then logger:warn("Cannot inspect local crash reports");return false end
    if not found then return true end
    local now=os.time()
    if lastAttempt and now>=lastAttempt and now-lastAttempt<10 then return false end
    lastAttempt=now
    -- No report body enters the Jive VM, even if archiving fails. Actual file
    -- operations and bounded cross-filesystem copying belong to the helper.
    pcall(os.execute,"/usr/share/jive/applets/StandaloneBase/sb-storage-helper archive-crashlogs >/tmp/sb-crash-archive.log 2>&1")
    local checked,remaining=pcall(pending)
    if checked and not remaining then return true end
    logger:warn("Crash reports could not all be archived; remote upload remains suppressed")
    return false
end
function M.install(manager)
    if manager._standaloneCrashArchive then return end
    local original=manager.callService
    manager.callService=function(self,service,...)
        local path=...
        if service=="crashLog" and reportPath(path) then M.archive();return true end
        return original(self,service,...)
    end
    manager._standaloneCrashArchive=true
    M.archive()
end
return M
