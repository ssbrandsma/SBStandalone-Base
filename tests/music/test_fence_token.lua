-- Fence token discovery must recognize every daemon carrying an
-- ownership token, not just the fab4 qualification binary.
local root = assert(arg[1])
local V6 = dofile(root .. "/applet/PlaybackFenceV6.lua")
assert(type(V6._tokenFromCmdline) == "function")
local net = "/opt/squeezebox-go/config/jive-home/userpath/applets/StandaloneBase/sbbase-network\0--music-network\0--ownership-token\0/var/run/sb-music-owner/token\0--music-http-port\080\0"
assert(V6._tokenFromCmdline(net) == "/var/run/sb-music-owner/token")
local music = "/usr/share/jive/applets/StandaloneBase/sbbase-music\0--ownership-token\0/var/run/sb-music-owner/token\0"
assert(V6._tokenFromCmdline(music) == "/var/run/sb-music-owner/token")
local web = "/opt/squeezebox-go/config/jive-home/userpath/applets/StandaloneBase/sbwebserver-network\0--web-root\0/x\0"
assert(V6._tokenFromCmdline(web) == nil)
assert(V6._tokenFromCmdline("/opt/squeezebox-go/jive/bin/jive\0") == nil)
assert(V6._tokenFromCmdline("") == nil)
assert(V6._tokenFromCmdline(nil) == nil)
local noflag = "/x/sbbase-network\0--music-network\0"
assert(V6._tokenFromCmdline(noflag) == nil)
print("fence token discovery: sbbase-network, sbbase-music and rejects passed")
