#!/bin/sh
# Stage 3 remote runner: executes ON the device. $1 is the test dir.
# Starts loopback services, runs integration probes, always stops daemons.
set -eu
remote=$1
cd "$remote"
mkdir -p "$remote/run" "$remote/conf/vpn"
trap 'kill $(cat logs/*.pid) 2>/dev/null' EXIT
export SB_RUN_DIR="$remote/run"
("$remote/bin/sbproxy" --listen 127.0.0.1:18765 >>logs/proxy.log 2>&1 & echo $! > logs/proxy.pid)
(SB_IMAGE_PROXY_URL=http://127.0.0.1:18765 "$remote/bin/sbwebserver" --port 18080 --web-root "$remote/webroot" --config-dir "$remote/conf" >>logs/web.log 2>&1 & echo $! > logs/web.pid)
("$remote/bin/sbbase" --config "$remote/conf/config.json" >>logs/base.log 2>&1 & echo $! > logs/base.pid)
("$remote/bin/sbvpn" --config "$remote/conf/vpn" --runtime "$SB_RUN_DIR/vpn" >>logs/vpn.log 2>&1 & echo $! > logs/vpn.pid)
sleep 2
for p in proxy web base vpn; do
  kill -0 $(cat logs/$p.pid) 2>/dev/null || { echo "DAEMON $p DIED AT STARTUP"; tail -20 logs/$p.log; exit 1; }
done
test -S "$SB_RUN_DIR/vpn/control.sock" || { echo "VPN socket missing under SB_RUN_DIR"; exit 1; }
echo "run-dir wiring: SB_RUN_DIR=$SB_RUN_DIR vpn socket OK"
python3 - <<'PYEOF'
import json, urllib.request, urllib.error
def post(path, payload, port=9000):
    data = json.dumps(payload).encode()
    req = urllib.request.Request(f'http://127.0.0.1:{port}{path}', data=data,
                                 headers={'Content-Type': 'application/json'})
    with urllib.request.urlopen(req, timeout=10) as r: return r.status, json.loads(r.read())
def get(url, headers={}, timeout=25):
    req = urllib.request.Request(url, headers=headers)
    try:
        with urllib.request.urlopen(req, timeout=timeout) as r: return r.status, r.read()
    except urllib.error.HTTPError as e: return e.code, b''
client = post('/cometd', [{'channel': '/meta/handshake'}])[1][0]['clientId']
ev = post('/cometd', [{'channel': '/slim/request', 'clientId': client,
    'data': {'response': '/' + client + '/slim/request',
             'request': ['', ['jiveapplets', 'target:rg35xxh', 'version:9.0.0']]}}])[1]
item = next(e['data'] for e in ev if 'data' in e)['item_loop']
print('discovery:', [(i['name'], i['version'], i['target']) for i in item])
assert len(item) == 1 and item[0]['target'] == 'rg35xxh', item
_, first = post('/api/nowplaying/claim', {'source': 'stage3', 'name': 'Stage 3',
    'capabilities': {'pause': True, 'next': True, 'seek': True}})
token = first['session_id']
st, _ = post('/api/nowplaying/update', {'session_id': token, 'state': 'playing',
    'position_ms': 1250, 'track': {'id': 'stage3:1', 'title': 'Stage3 Tone',
    'artist': 'Test', 'album': 'HW', 'duration_ms': 240000}})
assert st == 200, st
with urllib.request.urlopen('http://127.0.0.1:9000/api/nowplaying', timeout=10) as r:
    cur = json.loads(r.read())
print('nowplaying:', cur['state'], cur['track']['title'], cur['position_ms'])
assert cur['state'] == 'playing' and cur['track']['title'] == 'Stage3 Tone'
st, body = get('http://127.0.0.1:18765/https/example.com/')
print('proxy egress:', st, len(body), 'bytes')
assert st == 200 and len(body) > 500, (st, len(body))
req = urllib.request.Request('http://127.0.0.1:18765/artwork/64/64/18080/https/cdn.jsdelivr.net/npm/simple-icons/icons/github.svg')
class NoRedirect(urllib.request.HTTPRedirectHandler):
    def redirect_request(self, req, fp, code, msg, headers, newurl): return None
opener = urllib.request.build_opener(NoRedirect)
try:
    with opener.open(req, timeout=30) as r: code, loc = r.status, ''
except urllib.error.HTTPError as e: code, loc = e.code, e.headers.get('Location', '')
print('artwork redirect:', code, (loc or '')[:80])
assert code == 302 and '/api/image/render' in loc, (code, loc)
st, png = get(loc if loc.startswith('http://') else 'http://127.0.0.1:18080' + loc)
print('rendered:', st, len(png), 'bytes magic=', png[:8])
assert st == 200 and png[:8] == b'\x89PNG\r\n\x1a\n', (st, len(png))
st, root = get('http://127.0.0.1:18080/')
st2, js = get('http://127.0.0.1:18080/js/app.js')
print('web ui:', st, len(root), 'app.js:', st2, len(js))
assert st == 200 and b'<html' in root.lower() and st2 == 200 and len(js) > 1000
print('STAGE 3 DEVICE PASS')
PYEOF
echo '== rss =='
for p in proxy web base; do
  pid=$(cat logs/$p.pid); printf '%s pid %s rss ' "$p" "$pid"
  awk '/VmRSS/{print $2 $3}' /proc/$pid/status
done
kill $(cat logs/proxy.pid logs/web.pid logs/base.pid)
sleep 1
trap - EXIT
orphans=0
for p in $(cat logs/proxy.pid logs/web.pid logs/base.pid); do
  if kill -0 $p 2>/dev/null; then echo "ORPHANED DAEMON $p"; orphans=1; fi
done
test $orphans = 0 || exit 1
echo 'no orphans'
