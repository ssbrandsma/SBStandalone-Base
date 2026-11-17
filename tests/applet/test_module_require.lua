-- Regression: sandboxed Jive keeps require out of _G, and module()
-- rebinds the chunk environment, so any applet file calling module()
-- must capture require as an upvalue first if it requires lazily.
-- (Found live: registration died at a post-module require on device.)
local root = arg[1]
local pipe = assert(io.popen('ls "' .. root .. '/applet/"*.lua'))
local checked, guarded = 0, 0
for path in pipe:lines() do
    local f = assert(io.open(path, "r"))
    local text = f:read("*a")
    f:close()
    local modAt = text:find("\nmodule%s*%(")
    if modAt then
        local after = text:sub(modAt)
        if after:find("[^_.%w]require%s*%(") then
            checked = checked + 1
            local before = text:sub(1, modAt)
            assert(before:find("local%s+require%s*=%s*require"),
                path .. ": lazy require without upvalue")
            guarded = guarded + 1
        end
    end
end
pipe:close()
assert(checked >= 1, "test is vacuous: no lazy require found")
print("module() require sandbox regression passed (" .. guarded .. " file(s) guarded)")
