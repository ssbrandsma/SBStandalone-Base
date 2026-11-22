-- Direct-decode playback for platforms without a SlimProto client: MP3
-- items play through the local decoder with an NP claim, no server ops.
local root = assert(arg[1])
local requests, timers, windows = {}, {}, {}
local replies = {}
local decodeCalls, connects, services = {}, {}, {}
local savedOpen = io.open
io.open = function(path, ...) if path == "/var/run/sb-upnp/token" then return {read = function() return string.rep("a", 64) end, close = function() end} end return savedOpen(path, ...) end
package.preload["json"] = function() return {encode = function(v) return v end, decode = function(v) assert(replies[v], v) return replies[v] end} end
package.preload["jive.ui.Timer"] = function() return function(_, callback) return {start = function(self) timers[#timers + 1] = self; self.callback = callback end, stop = function(self) self.stopped = true end} end end
package.preload["jive.ui.Framework"] = function() return {constants = function(m) m.EVENT_WINDOW_POP = 1 return m end} end
package.preload["jive.ui.Window"] = function() return function(_, title) local w = {title = title} function w:addWidget(menu) self.menu = menu end function w:addListener(_, cb) self.pop = cb end return w end end
package.preload["jive.ui.SimpleMenu"] = function() return function() local m = {items = {}} function m:setItems(items) self.items = items end function m:addItem(item) self.items[#self.items + 1] = item end return m end end
package.preload["jive.net.RequestHttp"] = function() return function(sink, method, path, options) local r = {sink = sink, method = method, path = path, options = options} function r:t_getResponseStatus() return self._status or 200 end return r end end
package.preload["jive.net.SocketHttp"] = function() return function() return {fetch = function(self, request) self.request = request requests[#requests + 1] = request end, close = function(self) self.closed = true end} end end
local playback = {stream = nil}
function playback:stopInternal() self.stream = nil end
function playback:_streamConnect(host, port) connects[#connects + 1] = {host, port} self.stream = true end
local player = {playback = playback, incrementSequenceNumber = function() end}
package.preload["jive.slim.Player"] = function() return {getLocalPlayer = function() return player end, getCurrentPlayer = function() return player end} end
package.preload["squeezeplay.decode"] = function() return {start = function(_, fmt) decodeCalls[#decodeCalls + 1] = fmt end} end
package.preload["squeezeplay.stream"] = function() return {icyMetaInterval = function() end} end
_G.appletManager = {callService = function(_, name) services[#services + 1] = name return true end, getAppletInstance = function() return nil end}
local main = {addItem = function() end, removeItemById = function() end}
local applet = {string = function(_, key) return key end, tieAndShowWindow = function(_, window) windows[#windows + 1] = window end}
local M = dofile(root .. "/applet/NetworkMusic.lua")
local service = M.new(applet, {main = main, jnt = {}})
local server = {udn = "uuid:nas", name = "NAS", generation = 7}
local function track(over)
    local t = {id = "27$1", title = "Song", artist = "Singer", album = "Album", duration_ms = 180000, playable = true, uri = "http://192.168.1.67:50002/m/MP3/1.mp3", artwork = "http://192.168.1.67/art.jpg"}
    if over then for k, v in pairs(over) do t[k] = v end end
    return t
end
local function playRow()
    for _, item in ipairs(windows[#windows].menu.items) do
        if item.text == "NETWORK_MUSIC_PLAY" then return item end
    end
end
-- SlimProto absent (default host state): direct MP3 play.
local function lastReq() return requests[#requests] end
service:track(server, track())
assert(#windows[#windows].menu.items == 3, "direct hides queue rows")
playRow().callback()
assert(decodeCalls[1] == string.byte("m"), "mp3 decode started")
assert(connects[1][1] == "192.168.1.67" and connects[1][2] == 50002, "stream target")
assert(lastReq().path == "/api/nowplaying/claim", "claim posted")
local claim = lastReq().options.t_bodySource()
assert(claim.source == "upnp" and claim.name == "Network Music", "claim identity")
replies.claim = {success = true, active = true, session_id = "s1", generation = 1}
lastReq().sink("claim")
lastReq().sink(nil, nil)
assert(lastReq().path == "/api/nowplaying/update", "update posted")
local update = lastReq().options.t_bodySource()
assert(update.track.title == "Song" and update.track.artwork ~= "" and update.state == "playing", "update content")
replies.update = {success = true}
lastReq().sink("update")
lastReq().sink(nil, nil)
assert(services[1] == "goNowPlaying", "now playing opened")
-- Popping the window keeps background playback alive.
windows[#windows].pop()
local hbTimer
for _, t in ipairs(timers) do if not t.stopped then hbTimer = t end end
hbTimer.callback()
local hb = requests[#requests]
assert(hb.path == "/api/nowplaying/heartbeat", "heartbeat posted after pop")
replies.hb = {success = true}
hb.sink("hb")
hb.sink(nil, nil)
-- Dead decoder releases after two ticks.
playback.stream = nil
service:_directTick()
service:_directTick()
local rel = requests[#requests]
assert(rel.path == "/api/nowplaying/release", "release posted")
assert(hbTimer.stopped, "heartbeat stopped")
-- Preemption (failed heartbeat) yields the decoder.
service:track(server, track())
playRow().callback()
replies.claim2 = {success = true, active = true, session_id = "s2", generation = 2}
requests[#requests].sink("claim2")
requests[#requests].sink(nil, nil)
playback.stream = true
local hbTimer2
for _, t in ipairs(timers) do if not t.stopped then hbTimer2 = t end end
hbTimer2.callback()
local hb2 = requests[#requests]
assert(hb2.path == "/api/nowplaying/heartbeat")
hb2._status = 409
hb2.sink(nil, "http 409")
assert(playback.stream == nil, "decoder yielded")
local nreq = #requests
service:_directTick()
assert(#requests == nreq, "no release after preempt")
-- Chunked claim body assembles before decode (loopback coalescing varies).
service:track(server, track())
playRow().callback()
replies.claim12 = {success = true, active = true, session_id = "s3", generation = 3}
local cl = requests[#requests]
assert(cl.path == "/api/nowplaying/claim")
cl.sink("cla")
cl.sink("im12")
cl.sink(nil, nil)
assert(requests[#requests].path == "/api/nowplaying/update", "update after chunked claim")
-- Non-MP3 never touches decoder or network claim path.
local before = #requests + #decodeCalls
service:track(server, track({uri = "http://192.168.1.67:50002/m/FLAC/1.flac"}))
playRow().callback()
local foundUnsupported = false
for _, item in ipairs(windows[#windows].menu.items) do
    if item.text == "NETWORK_MUSIC_UNSUPPORTED" then foundUnsupported = true end
end
assert(foundUnsupported, "unsupported row offered")
assert(#requests + #decodeCalls == before, "no fetch or decode for flac")
-- SlimProto present: legacy server op path preserved.
package.preload["jive.slim.SlimProto"] = function() return {} end
local nreq2, ndec = #requests, #decodeCalls
service:track(server, track())
playRow().callback()
assert(#decodeCalls == ndec, "no direct decode with slimproto")
assert(requests[#requests].path == "/api/network-music", "server op used")
package.preload["jive.slim.SlimProto"] = nil
package.loaded["jive.slim.SlimProto"] = nil
io.open = savedOpen
print("network direct play: mp3 direct, np claim cycle, yield, unsupported gate, slimproto fallback passed")
