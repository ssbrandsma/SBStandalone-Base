#!/bin/sh
# Stage 4a headless installer mechanics on device: serves the release
# ZIP over loopback, downloads with sha1 verification, extracts flat
# honoring zip modes, then runs the REAL InstallerTransaction verify
# (plus Platform/NetworkProfile gates and negative controls) under
# the device's own jive lua 5.1.5. No daemons, no Jive UI, /tmp only.
# Requires the shared hardware lock held by sb-standalonebase.
set -eu
root=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)
host=${SB_DEVICE_HOST:-rg35xxh}
remote=/tmp/sb-stage4a
lock=/tmp/rg35xxh-hw.lock
owner=$(ssh -o BatchMode=yes -o ConnectTimeout=15 "$host" "cat $lock 2>/dev/null | head -1") || owner=""
test "$owner" = "owner=sb-standalonebase" || { echo "shared lock not held by sb-standalonebase; refusing" >&2; exit 3; }
version=$(tr -d '\r\n' < "$root/VERSION")
zip="StandaloneBase-$version-rg35xxh.zip"
sha1=$(python3 -c "import hashlib;print(hashlib.sha1(open('$root/build-package/0.7.5/$zip','rb').read()).hexdigest())")
ssh -o BatchMode=yes "$host" "rm -rf $remote && mkdir -p $remote"
scp -q "$root/build-package/0.7.5/$zip" "$root/scripts/stage4a-remote.sh" "$root/scripts/stage4a-driver.lua" "$host:$remote/"
rc=0
ssh -o BatchMode=yes "$host" "sudo -n sh $remote/stage4a-remote.sh $remote $version $sha1" || rc=$?
ssh -o BatchMode=yes "$host" "sudo -n rm -rf $remote && echo 'stage 4a test dir removed'"
exit $rc
