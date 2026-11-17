-- Regression: module() rebinds the chunk environment without a _G
-- fallback, so any applet file calling module() must capture every
-- global it uses below as an upvalue first. (Found live: applet
-- registration died at a post-module require, then at type, on
-- device; the UPnP-staged path had never run on real hardware.)
local root = arg[1]
local denied = { "require", "type", "error", "assert", "print", "table",
    "tonumber", "tostring", "ipairs", "pairs", "pcall", "unpack", "select",
    "next", "math", "string", "os", "io", "coroutine" }
local function strip(text)
    local out = {}
    for line in (text .. "\n"):gmatch("(.-)\n") do
        line = line:gsub("%-%-.*$", "")
        line = line:gsub([["(?:[^"\\]|\\.)*"]], '""')
        line = line:gsub([['(?:[^'\\]|\\.)*']], "''")
        out[#out + 1] = line
    end
    return table.concat(out, "\n")
end
local function localsIn(text)
    local found = {}
    for list in text:gmatch("local%s+function%s+([A-Za-z_][%w]*)") do
        found[list] = true
    end
    for list in text:gmatch("local%s+([A-Za-z_][%w%s,]*)=") do
        for name in list:gmatch("[A-Za-z_][%w]*") do
            found[name] = true
        end
    end
    return found
end
local pipe = assert(io.popen('ls "' .. root .. '/applet/"*.lua'))
local checked = 0
for path in pipe:lines() do
    local f = assert(io.open(path, "r"))
    local text = f:read("*a")
    f:close()
    local modAt = text:find("\nmodule%s*%(")
    if modAt then
        local before = strip(text:sub(1, modAt))
        local after = strip(text:sub(modAt))
        local localized = localsIn(before)
        -- Post-module locals resolve on their own; never flag them.
        for name in pairs(localsIn(after)) do
            localized[name] = true
        end
        for _, name in ipairs(denied) do
            if after:find("[^_.%w:]" .. name .. "%s*[%.%({]") then
                checked = checked + 1
                assert(localized[name], path .. ": post-module global '" ..
                    name .. "' without upvalue")
            end
        end
    end
end
pipe:close()
assert(checked >= 1, "test is vacuous: no post-module global found")
print("module() sandbox regression passed (" .. checked .. " use(s) guarded)")
