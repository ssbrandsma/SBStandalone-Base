#!/bin/sh
# Operator-invoked, reversible native overlay. Never flashes firmware or UBI.
set -eu
stage=$(CDPATH= cd "$(dirname "$0")" && pwd)
root=${SB_AUDIO_ROOT:-}
case "$root" in ''|/*) ;; *) echo 'SB_AUDIO_ROOT must be absolute';exit 2;; esac
platform=$(cat "$stage/audio-platform")
action=${1:-preflight}
backup=${2:-}
md5() { md5sum "$1" | awk '{print $1}'; }
check_payload() { (cd "$stage"; md5sum -c audio-payload.md5); }
service() {
 if [ -n "$root" ];then echo "FIXTURE service $1";return;fi
 case "$1" in start|restart)
  # Keep the new UI process independent of the installing SSH channel.
  nohup /etc/init.d/squeezeplay "$1" > /tmp/audio-native-service.log 2>&1 < /dev/null;;
 *) /etc/init.d/squeezeplay "$1";;esac
}
wait_stopped() {
 if [ -n "$root" ]; then return;fi
 n=0
 while pidof jive jive_alsa >/dev/null 2>&1; do n=$((n+1));test "$n" -lt 30 || { echo 'Audio processes did not stop';return 1; };sleep 1;done
}
stop_base() {
 if [ -n "$root" ];then return;fi
 for f in /proc/[0-9]*/cmdline;do
  binary=$(tr '\000' '\n' < "$f" 2>/dev/null | head -n 1) || continue
  case "$binary" in "$stage/sbbase"|"$stage/sbbase-network"|"$stage/sbwebserver"|"$stage/sbwebserver-network"|"$stage/sbproxy"|"$stage/sbupnp")
   pid=${f#/proc/};pid=${pid%%/*};kill "$pid" 2>/dev/null || :;;
  esac
 done
}
preflight() {
 check_payload
 test ! -L "$root/etc/default/sb-audio-diagnostics" || { echo "Refusing a symlinked diagnostics configuration";return 1; }
 if [ -z "$root" ];then test "$stage" = /usr/share/jive/applets/StandaloneBase || { echo 'Install the complete Base package before invoking its native installer';return 1; };fi
 test "$(id -u)" = 0 || { test -n "$root" || { echo 'Run as root';return 1; }; }
 case "$(head -n 1 "$root/etc/squeezeos.version")" in '9.0.2 '*) ;; *) echo 'Only firmware 9.0.2 is supported';return 1;; esac
 test "$(head -n 1 "$root/etc/squeezeos.version")" = "$(cat "$stage/audio-native-firmware-version")" || { echo 'Native build firmware revision does not match the installed firmware';return 1; }
 case "$platform" in
 baby) grep -Eiq 'Baby|Squeezebox.*Radio' "$root/proc/cpuinfo";;
 fab4) grep -Eiq 'Fab4|Squeezebox.*Touch' "$root/proc/cpuinfo";;
 *) return 1;; esac
 for file in /usr/bin/jive /usr/bin/jive_alsa /etc/init.d/squeezeplay /usr/share/jive/jive/net/SlimProto.lua;do test -f "$root$file" && test ! -L "$root$file";done
 if ! grep -q "^$(md5 "$root/usr/share/jive/jive/net/SlimProto.lua")$" "$stage/audio-slimproto-original.md5" && [ "$(md5 "$root/usr/share/jive/jive/net/SlimProto.lua")" != "$(md5 "$stage/audio-SlimProto.lua")" ]; then
  echo 'Installed SlimProto.lua differs from the matched source; stop and reconcile it';return 1
 fi
 if [ -f "$root/usr/share/jive/applets/StandaloneRadio/StreamPlayer.lua" ];then
  grep -q "^$(md5 "$root/usr/share/jive/applets/StandaloneRadio/StreamPlayer.lua")$" "$stage/audio-radio-original.md5" || [ "$(md5 "$root/usr/share/jive/applets/StandaloneRadio/StreamPlayer.lua")" = "$(md5 "$stage/audio-StreamPlayer.lua")" ] || { echo 'StandaloneRadio source differs; regenerate its hook';return 1; }
 fi
 if [ -z "$root" ];then
  # Eagerly resolve actual device libraries/BSP without starting UI or audio.
  SB_AUDIO_DIAG_DISABLED=1 SB_AUDIO_PLATFORM="$platform" LD_BIND_NOW=1 \
   LUA_PATH="$stage/?.lua" SDL_VIDEODRIVER=dummy SDL_AUDIODRIVER=dummy \
   /lib/ld-linux.so.3 "$stage/audio-jive" audio-probe
 fi
 if [ -z "$root" ];then
  reserve=${SB_AUDIO_ROOT_RESERVE_KIB:-4096}
  case "$reserve" in ''|*[!0-9]*) echo 'Invalid root reserve';return 1;; esac
  test "$reserve" -ge 1024 && test "$reserve" -le 65536 || { echo 'Root reserve must be 1024..65536 KiB';return 1; }
  needed=$(( ($(wc -c < "$stage/audio-jive")+$(wc -c < "$stage/audio-jive_alsa"))/1024+reserve ))
  free=$(df -Pk /usr/bin | tail -n 1 | awk '{print $4}')
  test "$free" -ge "$needed" || { echo 'Insufficient writable root headroom for atomic replacement/rollback';return 1; }
 fi
 echo "PASS preflight platform=$platform firmware=9.0.2 fixture_root=${root:-none}; hardware performance is not qualified"
}
restore() {
 test -n "$backup" && test -d "$backup" && test -f "$backup/original.md5"
 test "$(cat "$backup/platform")" = "$platform"
 test "$(head -n 1 "$root/etc/squeezeos.version")" = "$(head -n 1 "$backup/firmware.version")"
 (cd "$backup";md5sum -c original.md5)
 cp -p "$backup/jive" "$root/usr/bin/.jive.audio-restore";mv "$root/usr/bin/.jive.audio-restore" "$root/usr/bin/jive"
 cp -p "$backup/jive_alsa" "$root/usr/bin/.jive_alsa.audio-restore";mv "$root/usr/bin/.jive_alsa.audio-restore" "$root/usr/bin/jive_alsa"
 cp -p "$backup/SlimProto.lua" "$root/usr/share/jive/jive/net/SlimProto.lua"
 cp -p "$backup/squeezeplay.init" "$root/etc/init.d/squeezeplay"
 if [ -f "$backup/StreamPlayer.lua" ];then cp -p "$backup/StreamPlayer.lua" "$root/usr/share/jive/applets/StandaloneRadio/StreamPlayer.lua";fi
 if [ -f "$backup/diagnostics.env" ];then cp -p "$backup/diagnostics.env" "$root/etc/default/sb-audio-diagnostics";else rm -f "$root/etc/default/sb-audio-diagnostics";fi
 test "$(md5 "$backup/jive")" = "$(md5 "$root/usr/bin/jive")"
 test "$(md5 "$backup/jive_alsa")" = "$(md5 "$root/usr/bin/jive_alsa")"
 test "$(md5 "$backup/SlimProto.lua")" = "$(md5 "$root/usr/share/jive/jive/net/SlimProto.lua")"
 test "$(md5 "$backup/squeezeplay.init")" = "$(md5 "$root/etc/init.d/squeezeplay")"
 if [ -f "$backup/StreamPlayer.lua" ];then test "$(md5 "$backup/StreamPlayer.lua")" = "$(md5 "$root/usr/share/jive/applets/StandaloneRadio/StreamPlayer.lua")";fi
 if [ -f "$backup/diagnostics.env" ];then test "$(md5 "$backup/diagnostics.env")" = "$(md5 "$root/etc/default/sb-audio-diagnostics")";else test ! -e "$root/etc/default/sb-audio-diagnostics";fi
}
case "$action" in
 preflight) preflight;;
 install)
  preflight
  case "$backup" in /*) ;; *) echo 'Supply an absolute persistent backup directory';exit 2;; esac
  test "$backup" != / && test ! -L "$backup"
  if [ -d "$backup" ];then test -z "$(ls -A "$backup")";else mkdir -m 700 "$backup";fi
  printf '%s\n' "$platform" > "$backup/platform";cp "$root/etc/squeezeos.version" "$backup/firmware.version"
  cp -p "$root/usr/bin/jive" "$backup/jive";cp -p "$root/usr/bin/jive_alsa" "$backup/jive_alsa"
  cp -p "$root/usr/share/jive/jive/net/SlimProto.lua" "$backup/SlimProto.lua"
  cp -p "$root/etc/init.d/squeezeplay" "$backup/squeezeplay.init"
  if [ -f "$root/usr/share/jive/applets/StandaloneRadio/StreamPlayer.lua" ];then cp -p "$root/usr/share/jive/applets/StandaloneRadio/StreamPlayer.lua" "$backup/StreamPlayer.lua";fi
  if [ -f "$root/etc/default/sb-audio-diagnostics" ];then cp -p "$root/etc/default/sb-audio-diagnostics" "$backup/diagnostics.env";fi
  (cd "$backup";md5sum jive jive_alsa SlimProto.lua squeezeplay.init platform firmware.version > original.md5;if [ -f StreamPlayer.lua ];then md5sum StreamPlayer.lua >> original.md5;fi;if [ -f diagnostics.env ];then md5sum diagnostics.env >> original.md5;fi)
  stopped=0;complete=0
  recover() { rm -f "$root/usr/bin/.jive.audio-new" "$root/usr/bin/.jive_alsa.audio-new";if [ "$stopped" = 1 ] && [ "$complete" = 0 ];then restore;service restart;fi; }
  trap recover EXIT;trap 'exit 130' HUP INT TERM
  stopped=1;service stopwdog;wait_stopped;stop_base
  # Copy and verify siblings before atomic rename; do not truncate live executables.
  cp "$stage/audio-jive" "$root/usr/bin/.jive.audio-new"
  cp "$stage/audio-jive_alsa" "$root/usr/bin/.jive_alsa.audio-new"
  test "$(md5 "$stage/audio-jive")" = "$(md5 "$root/usr/bin/.jive.audio-new")"
  test "$(md5 "$stage/audio-jive_alsa")" = "$(md5 "$root/usr/bin/.jive_alsa.audio-new")"
  chmod 755 "$root/usr/bin/.jive.audio-new" "$root/usr/bin/.jive_alsa.audio-new"
  mv "$root/usr/bin/.jive.audio-new" "$root/usr/bin/jive";mv "$root/usr/bin/.jive_alsa.audio-new" "$root/usr/bin/jive_alsa"
  cp "$stage/audio-SlimProto.lua" "$root/usr/share/jive/jive/net/SlimProto.lua"
  if [ -f "$backup/StreamPlayer.lua" ];then cp "$stage/audio-StreamPlayer.lua" "$root/usr/share/jive/applets/StandaloneRadio/StreamPlayer.lua";fi
  mkdir -p "$root/etc/default"
  if [ ! -f "$root/etc/default/sb-audio-diagnostics" ];then
  printf '%s\n' 'unset SB_AUDIO_DIAG_DISABLED' 'export SB_AUDIO_DIAG_INTERVAL_MS=1000' 'export SB_AUDIO_DIAG_HISTORY_SECONDS=900' > "$root/etc/default/sb-audio-diagnostics"
  fi
  chmod 600 "$root/etc/default/sb-audio-diagnostics"
  if grep -q 'SB_AUDIO_DIAG_ENV_V2' "$backup/squeezeplay.init";then
   cp "$backup/squeezeplay.init" "$root/etc/init.d/.squeezeplay.audio-new"
  else
  awk 'BEGIN{done=0} {print} !done && /^[ \t]*start\)/ {print "        # SB_AUDIO_DIAG_ENV_V2";print "        if [ -r /etc/default/sb-audio-diagnostics ]; then . /etc/default/sb-audio-diagnostics; fi";done=1} END{if(!done)exit 2}' "$backup/squeezeplay.init" > "$root/etc/init.d/.squeezeplay.audio-new"
  fi
  chmod 755 "$root/etc/init.d/.squeezeplay.audio-new";mv "$root/etc/init.d/.squeezeplay.audio-new" "$root/etc/init.d/squeezeplay"
  sync;service restart;complete=1;trap - EXIT HUP INT TERM
  echo "Installed overlay. Backup: $backup. Verify all native stages and playback before keeping it."
  ;;
 rollback)
  test -n "$backup" && test "$backup" != / && test -d "$backup"
  service stopwdog;wait_stopped;stop_base;restore;sync;service restart
  echo 'Restored and verified original native binaries, Lua files, init script and configuration';;
 *) echo 'usage: audio-install.sh preflight | install /persistent/empty/backup | rollback /persistent/backup';exit 2;;
esac
