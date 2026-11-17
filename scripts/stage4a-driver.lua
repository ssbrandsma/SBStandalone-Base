-- Headless Stage 4a driver: runs the REAL InstallerTransaction verify
-- (plus Platform/NetworkProfile gates) under the device's own jive lua
-- 5.1.5 against the real release package. No Jive UI, no daemons.
-- Usage: jive-lua stage4a-driver.lua <remote-root>
-- All paths below the remote root; transaction dirs end up root-owned
-- (run whole remote script under sudo, like production Jive-as-root).
local R = assert(arg[1], "remote root required")
package.path = R .. "/ltest/?.lua;/opt/squeezebox-go/jive-compat/?.lua;" .. package.path
package.cpath = "/opt/squeezebox-go/jive/lib/lua/5.1/?.so;" .. package.cpath
local lfs = require("lfs")
local json = require("json")
assert(json.decode('{"a":1}').a == 1, "json module unusable")
local sha1 = require("sha1")
assert(sha1:new(), "sha1 module unusable")
local T = require("applets.StandaloneBase.InstallerTransaction")
local P = require("applets.StandaloneBase.Platform")
local NP = require("applets.StandaloneBase.NetworkProfile")

-- Real on-device identity with no Jive System global: cpuinfo has no
-- Hardware line, so this exercises the sun50iw9 device-tree backstop.
local detected = P.detectJive().name
print("detectJive=" .. detected)
assert(detected == "rg35xxh", "device misdetected: " .. detected)
assert(NP.allowed("rg35xxh", "9.0.0", false), "network profile rejects rg35xxh")

local function copyTree(src, dst)
    for name in lfs.dir(src) do
        if name ~= "." and name ~= ".." then
            local s, d = src .. "/" .. name, dst .. "/" .. name
            local mode = lfs.attributes(s, "mode")
            if mode == "directory" then
                lfs.mkdir(d)
                copyTree(s, d)
            else
                -- Truncate-write like the installer ZIP sink: prepared
                -- executable inodes (0755) keep identity through staging.
                local input = assert(io.open(s, "rb"))
                local data = input:read("*a")
                input:close()
                local output = assert(io.open(d, "wb"))
                assert(output:write(data))
                assert(output:close())
            end
        end
    end
end

local function runCase(tag, parent, staged, options, expect)
    lfs.mkdir(parent)
    local txn = T.new(parent, { StandaloneBase = true }, options)
    local dest = txn:destination("StandaloneBase")
    copyTree(staged, dest)
    assert(P.packageMatches("rg35xxh", dest), tag .. ": package mismatch")
    assert(not P.packageMatches("baby", dest), tag .. ": baby false-match")
    local ok, err = pcall(function() txn:verify("StandaloneBase") end)
    if expect then
        assert(ok, tag .. ": verify wrongly failed: " .. tostring(err))
    else
        assert(not ok, tag .. ": verify wrongly passed")
        print(tag .. " correctly refused: " .. tostring(err):sub(1, 90))
    end
    print(tag .. " done")
end

local base = { fs = lfs, io = io, os = os }
runCase("GOOD", R .. "/parent-good", R .. "/staged", base, true)
runCase("TAMPERED-ELF", R .. "/parent-tampered", R .. "/staged-tampered", base, false)
local wrong = { fs = lfs, io = io, os = os, platform = "baby" }
runCase("WRONG-PLATFORM", R .. "/parent-wrong", R .. "/staged", wrong, false)
print("STAGE 4A DEVICE PASS")
