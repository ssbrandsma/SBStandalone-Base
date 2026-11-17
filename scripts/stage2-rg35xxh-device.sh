#!/bin/sh
# Stage 2 isolated device deployment for rg35xxh. Uploads the static
# AArch64 set to /tmp/sb-rg35xxh-test, validates loading and loopback
# services with bounded logs, then cleans up. Requires the shared
# hardware lock held by sb-standalonebase; refuses otherwise.
# No frontend interaction, no reboot, no system changes, no sudo.
set -eu
root=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)
host=${SB_DEVICE_HOST:-rg35xxh}
remote=/tmp/sb-rg35xxh-test
lock=/tmp/rg35xxh-hw.lock
keep=""
for arg in "$@"; do
  case "$arg" in --keep) keep=1 ;; *) echo "usage: $0 [--keep]" >&2; exit 2 ;; esac
done
owner=$(ssh -o BatchMode=yes -o ConnectTimeout=15 "$host" "cat $lock 2>/dev/null | head -1") || owner=""
test "$owner" = "owner=sb-standalonebase" || { echo "shared lock not held by sb-standalonebase; refusing" >&2; exit 3; }
ssh -o BatchMode=yes "$host" "rm -rf $remote && mkdir -p $remote/bin $remote/logs $remote/conf $remote/web"
scp -q "$root/build-arm/rg35xxh/sbbase" "$root/build-arm/rg35xxh/sbwebserver" \
  "$root/build-arm/rg35xxh/sbproxy" "$root/build-arm/rg35xxh/sbvpn" \
  "$root/build-arm/rg35xxh/svgpngrenderer" "$root/build-arm/rg35xxh/music/sbmusic-metadata-helper" \
  "$root/build-arm/rg35xxh/music-session/sbbase_music" "$root/build-arm/rg35xxh/music-session/sbwebserver_music" \
  "$root/build-arm/rg35xxh/music-session/sbmusic-session" "$root/build-upnp/rg35xxh/sbupnp" \
  "$host:$remote/bin/"
scp -q "$root/native/sbwebserver/web/index.html" "$host:$remote/web/"
ssh -o BatchMode=yes "$host" "cd $remote && {
  trap 'kill \$(cat logs/*.pid) 2>/dev/null || true' EXIT; set -e;
  echo '== identity ==';
  if command -v file >/dev/null; then file bin/* | sed 's/, with.*//'; else ls -l bin; fi;
  echo '== versions ==';
  ./bin/sbbase --version; ./bin/sbbase --self-test && echo 'sbbase self-test OK';
  ./bin/sbupnp --version; ./bin/sbvpn --version; ./bin/sbproxy --version;
  printf '<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"32\" height=\"32\"><rect width=\"32\" height=\"32\" fill=\"red\"/></svg>' > t.svg;
  ./bin/svgpngrenderer --input t.svg --output t.png --width 32 --height 32;
  echo '== loopback services ==';
  printf '{\"server\":{\"name\":\"stage2\"},\"applets\":[]}' > conf/config.json;
  ($remote/bin/sbproxy --listen 127.0.0.1:18765 >>logs/proxy.log 2>&1 & echo \$! > logs/proxy.pid);
  ($remote/bin/sbwebserver --port 18080 --web-root $remote/web --config-dir $remote/conf >>logs/web.log 2>&1 & echo \$! > logs/web.pid);
  ($remote/bin/sbbase --config $remote/conf/config.json >>logs/base.log 2>&1 & echo \$! > logs/base.pid);
  sleep 2;
  python3 - <<'PYEOF'
import urllib.request
def get(url, headers={}):
    req = urllib.request.Request(url, headers=headers)
    try:
        with urllib.request.urlopen(req, timeout=5) as r: return r.status, r.read()[:120]
    except urllib.error.HTTPError as e: return e.code, b''
print('proxy health:', get('http://127.0.0.1:18765/health', {'X-SB-Public-Fetch': '1'})[0])
print('web snapshot unauth:', get('http://127.0.0.1:18080/api/monitor/snapshot')[0])
print('nowplaying:', get('http://127.0.0.1:9000/api/nowplaying')[1][:100])
assert get('http://127.0.0.1:18765/health', {'X-SB-Public-Fetch': '1'})[0] == 200
assert get('http://127.0.0.1:18080/api/monitor/snapshot')[0] == 401
assert get('http://127.0.0.1:9000/api/nowplaying')[1]
print('STAGE 2 DEVICE PASS')
PYEOF
  kill \$(cat logs/proxy.pid logs/web.pid logs/base.pid);
  sleep 1;
  orphans=0; for p in \$(cat logs/proxy.pid logs/web.pid logs/base.pid); do
    if kill -0 \$p 2>/dev/null; then echo "ORPHANED DAEMON \$p"; orphans=1; fi
  done; test \$orphans = 0 || exit 1; echo 'no orphans';
}"
if [ -z "$keep" ]; then
  ssh -o BatchMode=yes "$host" "rm -rf $remote && echo 'stage 2 test dir removed'"
else
  echo "kept $remote on $host (--keep)"
fi
