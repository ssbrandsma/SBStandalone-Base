#!/bin/sh
# Stage 5 re-boot (fixed package) + Stage 6 checks on device.
# Installs at the real applet path, boots Jive via the stock launcher,
# verifies clean registration/supervision/discovery/audio-exclusivity,
# terminates via launcher trap, verifies orphans/frontend/ALSA, then
# uninstalls. Reboot only with --allow-reboot. UI-dependent items
# (installer tap, playback handover, exit-42) stay manual; see docs.
# Requires the shared hardware lock held by sb-standalonebase.
set -eu
root=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)
host=${SB_DEVICE_HOST:-rg35xxh}
remote=/tmp/sb-stage56
lock=/tmp/rg35xxh-hw.lock
applet_root=/opt/squeezebox-go/config/jive-home/userpath/applets/StandaloneBase
allow_reboot=""
for arg in "$@"; do
  case "$arg" in --allow-reboot) allow_reboot=1 ;; *) echo "usage: $0 [--allow-reboot]" >&2; exit 2 ;; esac
done
owner=$(ssh -o BatchMode=yes -o ConnectTimeout=15 "$host" "cat $lock 2>/dev/null | head -1") || owner=""
test "$owner" = "owner=sb-standalonebase" || { echo "shared lock not held by sb-standalonebase; refusing" >&2; exit 3; }
version=$(tr -d '\r\n' < "$root/VERSION")
zip="StandaloneBase-$version-rg35xxh.zip"
test -f "$root/build-package/0.7.5/$zip" || { echo "build the package first" >&2; exit 1; }
want=$(python3 -c "import hashlib;print(hashlib.sha1(open('$root/build-package/0.7.5/$zip','rb').read()).hexdigest())")
scp -q "$root/build-package/0.7.5/$zip" "$host:$remote.zip"
ssh -o BatchMode=yes "$host" "set -eu
  existing=\$(ls -A /opt/squeezebox-go/config/jive-home/userpath/applets/StandaloneBase 2>/dev/null || true)
  test -z \"\$existing\" || { echo 'applet dir not clean'; exit 1; }
  sudo -n python3 - '$remote.zip' '$want' <<'PYEOF'
import hashlib, sys, zipfile
from pathlib import Path
data = Path(sys.argv[1]).read_bytes()
assert hashlib.sha1(data).hexdigest() == sys.argv[2], 'sha1 mismatch'
z = zipfile.ZipFile(sys.argv[1])
assert z.testzip() is None
dest = Path('/opt/squeezebox-go/config/jive-home/userpath/applets/StandaloneBase')
dest.mkdir()
for info in z.infolist():
    assert '/' not in info.filename
    t = dest / info.filename
    t.write_bytes(z.read(info.filename))
    mode = (info.external_attr >> 16) & 0o777
    if mode: t.chmod(mode)
print('installed', len(list(dest.iterdir())), 'members')
PYEOF
  test \"\$(sudo -n cat $applet_root/build-target)\" = rg35xxh
  $applet_root/sbbase --version
  echo STAGE-INSTALLED"
test "$?" = 0 || exit 1
echo "installed; partner UI tap would go here (manual step, skipped headless)"
ssh -o BatchMode=yes "$host" "set -eu
  systemctl is-active launcher.service >/dev/null 2>&1 && prestate=active || prestate=inactive
  echo \"frontend pre-state: \$prestate\" > $remote.prestate
  awk '/mmcblk0 /{print \$6, \$10}' /proc/diskstats > $remote.disk0
  sudo -n env -u HOME setsid /opt/squeezebox-go/launch.sh >/tmp/sb-jive5-boot.log 2>&1 < /dev/null &
  sleep 45
  pgrep -x jive >/dev/null || { echo 'JIVE DID NOT START'; tail -20 /dev/shm/squeezebox-go/logs/jive.log; exit 1; }
  echo JIVE-UP
  if grep -a 'Error while evaluating applet StandaloneBase' /dev/shm/squeezebox-go/logs/jive.log; then echo REGISTRATION-FAILED; exit 1; fi
  grep -a 'Registering: StandaloneBase' /dev/shm/squeezebox-go/logs/jive.log | tail -1
  echo REGISTRATION-CLEAN
  for exe in sbproxy sbbase-network sbwebserver-network sbvpn sbupnp; do
    pgrep -f \"userpath/applets/StandaloneBase/\$exe\" >/dev/null || { echo \"DAEMON MISSING: \$exe\"; exit 1; }
  done
  echo SUPERVISION-OK
  ls /dev/shm/standalonebase/*.pid | wc -l
  python3 - <<'PYEOF'
import http.client, json
c = http.client.HTTPConnection('127.0.0.1', 9000, timeout=10)
c.request('POST', '/cometd', json.dumps([{'channel': '/meta/handshake'}]), {'Content-Type': 'application/json'})
client = json.loads(c.getresponse().read())[0]['clientId']
c.request('GET', '/api/nowplaying')
np = json.loads(c.getresponse().read())
assert np['api_version'] == 1, np
print('NP-API-OK state=' + np['state'])
PYEOF
  echo ---AUDIO---; sudo -n fuser /dev/snd/pcm* 2>&1
  for pid in \$(pgrep -f 'userpath/applets/StandaloneBase/s[b]'); do
    if sudo -n ls -l /proc/\$pid/fd 2>/dev/null | grep -q snd; then echo \"ALSA-LEAK pid \$pid\"; exit 1; fi
  done
  echo AUDIO-EXCLUSIVE-OK
  ls -la /run/squeezebox-audio/ 2>/dev/null || echo no-arbiter-dir
  echo ---RSS---; ps -eo comm,rss | grep -E '^(sbbase|sbproxy|sbwebserver|sbvpn|sbupnp|jive) ' | head -8"
test "$?" = 0 || exit 1
ssh -o BatchMode=yes "$host" "set -eu
  test \$(pgrep -f 'launch\.s[h]' | wc -l) = 1 || { echo 'launcher ambiguous, refusing'; exit 1; }
  L=\$(pgrep -f 'launch\.s[h]' | head -1)
  test -n \"\$L\" || { echo 'no launcher found'; exit 1; }
  sudo -n kill -TERM \"\$L\"; sleep 25
  pgrep -x jive >/dev/null && { echo 'JIVE STILL UP'; exit 1; } || echo JIVE-DOWN
  pgrep -f 'userpath/applets/StandaloneBase/s[b]' >/dev/null && { echo 'DAEMON ORPHANS'; exit 1; } || echo NO-ORPHANS
  sudo -n fuser /dev/snd/* 2>&1 | head -2; echo '(empty means ALSA free)'
  prestate=\$(cat $remote.prestate | cut -d' ' -f3)
  now=\$(systemctl is-active launcher.service 2>/dev/null || echo unknown)
  echo \"frontend pre=\$prestate now=\$now\"
  sudo -n rm -rf $applet_root
  test ! -e $applet_root && echo APPLET-REMOVED
  awk '/mmcblk0 /{print \$6, \$10}' /proc/diskstats > $remote.disk1
  echo \"disk0: \$(cat $remote.disk0) disk1: \$(cat $remote.disk1)\""
test "$?" = 0 || exit 1
if [ -n "$allow_reboot" ]; then
  ssh -o BatchMode=yes "$host" "sudo -n rm -rf $remote $remote.* /tmp/sb-stage4b.zip /tmp/sb-jive-boot.log /tmp/sb-jive5-boot.log; printf 'owner=sb-standalonebase\nsince=%s\npurpose=stage6-reboot STALE-AFTER-PLUS-20MIN session=west-chromosphere\n' \"\$(date -u +%FT%TZ)\" | sudo -n tee $lock >/dev/null; echo REBOOTING; sudo -n reboot" || true
  echo "waiting for device return..."
  for i in $(seq 1 60); do
    sleep 10
    if ssh -o BatchMode=yes -o ConnectTimeout=8 "$host" true 2>/dev/null; then echo UP; break; fi
    test "$i" = 60 && { echo "DEVICE DID NOT RETURN"; exit 1; }
  done
  ssh -o BatchMode=yes "$host" "set -eu
    uptime
    pgrep -x jive >/dev/null && echo UNEXPECTED-JIVE || echo no-jive-after-reboot
    ps -eo args | grep -iE '[S]tandaloneBase/sb' && echo SB-ORPHANS || echo no-sb-processes
    echo "frontend=$(systemctl is-active launcher.service 2>/dev/null || echo inactive)"
    ls -d /dev/shm/standalonebase 2>/dev/null && echo STALE-RUN-DIR || echo run-clean
    ls -A /opt/squeezebox-go/config/jive-home/userpath/applets/
    ls -A /opt/squeezebox-go/config/jive-home/userpath/applets/ | grep -q StandaloneBase && { echo APPLET-LEAK; exit 1; } || echo applet-absent
    df -h / | tail -1
    sudo -n rm -f $lock && echo LOCK-RELEASED"
else
  echo "reboot skipped (no --allow-reboot); cleaning up, lock stays held by caller flow"
  ssh -o BatchMode=yes "$host" "sudo -n rm -rf $remote $remote.* /tmp/sb-stage4b.zip; echo cleaned"
fi
