#!/bin/sh
# Stage 3 functional service integration on device (no Jive required):
# real Comet discovery, Now Playing claim/update roundtrip, proxy HTTPS
# egress, proxied SVG artwork render, web UI assets, RSS sampling.
# Isolated /tmp dir, loopback only + two small public fetches, cleanup.
# Requires the shared hardware lock held by sb-standalonebase.
set -eu
root=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)
host=${SB_DEVICE_HOST:-rg35xxh}
remote=/tmp/sb-rg35xxh-stage3
lock=/tmp/sb-hw-test.lock
keep=""
for arg in "$@"; do
  case "$arg" in --keep) keep=1 ;; *) echo "usage: $0 [--keep]" >&2; exit 2 ;; esac
done
owner=$(ssh -o BatchMode=yes -o ConnectTimeout=15 "$host" "cat $lock 2>/dev/null | head -1") || owner=""
test "$owner" = "owner=sb-standalonebase" || { echo "shared lock not held by sb-standalonebase; refusing" >&2; exit 3; }
ssh -o BatchMode=yes "$host" "rm -rf $remote && mkdir -p $remote/bin $remote/logs $remote/conf"
scp -q "$root/build-arm/rg35xxh/sbbase" "$root/build-arm/rg35xxh/sbwebserver" \
  "$root/build-arm/rg35xxh/sbproxy" "$root/build-arm/rg35xxh/svgpngrenderer" \
  "$root/build-arm/rg35xxh/sbvpn" "$root/scripts/stage3-remote.sh" "$host:$remote/bin/"
scp -rq "$root/native/sbwebserver/web" "$host:$remote/webroot"
python3 "$root/packaging/prepare-rg35xxh-fixture.py" "$root" "$root/build-package/0.7.5" \
  --base-url http://127.0.0.1:8000 --output /tmp/stage3-fixture >/dev/null
scp -q /tmp/stage3-fixture/config.json "$host:$remote/conf/config.json"
rc=0
ssh -o BatchMode=yes "$host" "sh $remote/bin/stage3-remote.sh $remote" || rc=$?
if [ -z "$keep" ]; then
  ssh -o BatchMode=yes "$host" "rm -rf $remote && echo 'stage 3 test dir removed'"
else
  echo "kept $remote on $host (--keep)"
fi
exit $rc
