#!/bin/sh
# Host-side service smoke for rg35xxh binaries under qemu-aarch64:
# proxy health gate + artwork route dispatch, webserver auth gate,
# sbbase catalog + Now Playing API. No external network; loopback only.
# sbbase binds fixed loopback ports 9000/3483: run alone, not in parallel
# with the CTest suite.
set -eu
root=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)
bin=$root/build-arm/rg35xxh
export SB_CATALOG_SYNC_DISABLED=1
tmp=$(mktemp -d /tmp/sb-rg35xxh-smoke.XXXXXX)
cleanup() { kill "$proxy_pid" "$web_pid" "$base_pid" 2>/dev/null || true; rm -rf "$tmp"; }
trap 'rc=$?; cleanup; exit $rc' EXIT INT TERM
proxy_pid=""; web_pid=""; base_pid=""
if curl -s -o /dev/null -m 1 http://127.0.0.1:9000/ 2>/dev/null; then
  echo "port 9000 already in use; stop other sbbase instances first" >&2; exit 3
fi
version=$(tr -d '\r\n' < "$root/VERSION")
printf '{"server":{"name":"smoke"},"applets":[{"name":"StandaloneBase","target":"rg35xxh","version":"%s"}]}' "$version" > "$tmp/config.json"
mkdir -p "$tmp/webconf"
waitpid() { # pattern -> pid on stdout
  for i in $(seq 1 50); do
    found=$(pgrep -f "$1" | head -1)
    if [ -n "$found" ]; then printf '%s' "$found"; return 0; fi
    sleep 0.1
  done
  echo "service did not start: $1" >&2; tail -5 "$tmp"/*.log >&2; return 1
}
setsid -f qemu-aarch64 "$bin/sbproxy" --listen 127.0.0.1:18765 </dev/null >>"$tmp/proxy.log" 2>&1
proxy_pid=$(waitpid "sbproxy --listen 127.0.0.1:18765")
setsid -f qemu-aarch64 "$bin/sbwebserver" --port 18080 --web-root "$root/native/sbwebserver/web" --config-dir "$tmp/webconf" </dev/null >>"$tmp/web.log" 2>&1
web_pid=$(waitpid "sbwebserver --port 18080")
setsid -f qemu-aarch64 "$bin/sbbase" --config "$tmp/config.json" </dev/null >>"$tmp/base.log" 2>&1
base_pid=$(waitpid "sbbase --config $tmp/config.json")
for i in $(seq 1 100); do
  curl -s -o /dev/null -m 1 http://127.0.0.1:18765/health -H 'X-SB-Public-Fetch: 1' && break
  sleep 0.1
done
check() { # name expected actual
  echo "-- $1: $3"
  test "$2" = "$3" || { echo "FAIL: $1 expected $2 got $3" >&2; exit 1; }
}
check "proxy health" 200 "$(curl -s -o /dev/null -w '%{http_code}' -m 5 http://127.0.0.1:18765/health -H 'X-SB-Public-Fetch: 1')"
check "proxy artwork bad dims" 400 "$(curl -s -o /dev/null -w '%{http_code}' -m 5 'http://127.0.0.1:18765/artwork/4/4/18080/https/x/y')"
check "proxy artwork not-http" 404 "$(curl -s -o /dev/null -w '%{http_code}' -m 5 'http://127.0.0.1:18765/artwork/64/64/18080/ftp/x')"
check "web root" 200 "$(curl -s -o /dev/null -w '%{http_code}' -m 5 http://127.0.0.1:18080/)"
check "web snapshot unauth" 401 "$(curl -s -o /dev/null -w '%{http_code}' -m 5 http://127.0.0.1:18080/api/monitor/snapshot)"
check "terminal rejects HTTP" 426 "$(curl -s -o /dev/null -w '%{http_code}' -m 5 http://127.0.0.1:18080/terminal)"
np=$(curl -s -m 5 http://127.0.0.1:9000/api/nowplaying)
echo "-- base nowplaying: $(printf '%s' "$np" | head -c 160)"
test -n "$np"
echo "rg35xxh service smoke passed"
