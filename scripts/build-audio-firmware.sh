#!/bin/bash
# Isolated native builds; never deploys and never changes SDK/source trees.
set -Eeuo pipefail
root=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)
platform=${1:?usage: build-audio-firmware.sh baby|fab4}
case "$platform" in baby|fab4) ;; *) exit 2;; esac
sdk_env=${SB_SQUEEZE_SDK_ENV:-/mnt/c/Projects/squeeze_userbuild/env.sh}
source "$sdk_env"
source_root=${SB_SQUEEZE_SOURCE:-$SQUEEZE_BUILD_ROOT/source}
revision=031ea8c9d75d2230355df5c3317088ea85874611
firmware_revision=${SB_AUDIO_FIRMWARE_REVISION:-17160}
case "$firmware_revision" in ''|*[!0-9]*) echo 'Invalid firmware revision';exit 2;; esac
test "$(git -C "$source_root" rev-parse HEAD)" = "$revision" || { echo 'Wrong source revision';exit 2; }
work=${SB_AUDIO_BUILD_ROOT:-$SQUEEZE_BUILD_ROOT/audio-diagnostics-v2}/$platform
out=${SB_AUDIO_OUTPUT:-$root/artifacts/audio-diagnostics}/$platform
mkdir -p "$work" "$out"
sha256sum "$root/scripts/prepare-audio-diagnostics.py" "$root/scripts/audio_flow_instrumentation.py" > "$out/instrumentation-sources.sha256"
printf '9.0.2 r%s\n' "$firmware_revision" > "$out/reported-firmware-version"
exec > "$out/build.log" 2>&1
# Build immutable candidates independently of any existing optimized UI builds.
for variant in baseline instrumented; do
 tree=$work/$variant/tree
 if [ ! -f "$work/$variant/prepared" ]; then
  test ! -e "$tree" || { echo "Incomplete tree exists: $tree; select a fresh SB_AUDIO_BUILD_ROOT";exit 2; }
  mkdir -p "$tree/src"
  cp -a "$source_root/src/squeezeplay" "$tree/src/"
  cp "$source_root/src/squeezeplay.version" "$tree/src/"
  find "$tree" -type f -exec sed -i 's/\r$//' {} +
  for recipe in "$root/packaging/audio-diagnostics/recipes/$platform/"*.patch; do
   test -f "$recipe" || continue
   (cd "$tree/src/squeezeplay";sed 's/\r$//' "$recipe" | patch -p1 --fuzz=0)
  done
  if [ "$variant" = instrumented ]; then
   python3 "$root/scripts/prepare-audio-diagnostics.py" --source "$tree" --output "$work/native-overlay"
   (cd "$tree";patch -p1 < "$work/native-overlay/audio-diagnostics.patch")
  fi
  touch "$work/$variant/prepared"
 fi
 if [ "$variant" = instrumented ]; then
  python3 "$root/scripts/prepare-audio-diagnostics.py" --source "$work/baseline/tree" --output "$work/native-overlay"
  python3 - "$work/native-overlay" "$tree" <<'PY'
import json,sys,shutil
from pathlib import Path
src,dst=map(Path,sys.argv[1:])
for path in json.loads((src/'manifest.json').read_text()):
 out=dst/path;out.parent.mkdir(parents=True,exist_ok=True);shutil.copyfile(src/path,out)
PY
 fi
 cd "$tree/src/squeezeplay"
 export CFLAGS="-O2 -g -march=armv5te -mtune=arm926ej-s -mfloat-abi=soft -fno-strict-aliasing"
 rotation=--enable-screen-rotation
 if [ "$platform" = fab4 ]; then
  export CFLAGS="-O2 -g -march=armv6 -mtune=arm1136jf-s -mfloat-abi=soft -fno-strict-aliasing"
  rotation=--disable-screen-rotation
 fi
 export CXXFLAGS="$CFLAGS"
 export SDL_CONFIG="$SQUEEZE_CONTROL/sdl-config" FREETYPE_CONFIG="$SQUEEZE_CONTROL/freetype-config"
 export SDL_CFLAGS="-I$SQUEEZE_SYSROOT/usr/include/SDL -D_GNU_SOURCE=1 -D_REENTRANT"
 export SDL_LIBS="-L$SQUEEZE_SYSROOT/usr/lib -lSDL -lpthread"
 mkdir -p config
 libtoolize --copy --force
 aclocal -I config -I "$SQUEEZE_SYSROOT/usr/share/aclocal"
 autoheader
 automake --foreign --add-missing --copy
 autoconf
 CPPFLAGS="$CPPFLAGS -DSQUEEZEPLAY_REVISION=\\\"$firmware_revision\\\"" \
 bash ./configure --build=x86_64-pc-linux-gnu --host="$SQUEEZE_TARGET" \
  --prefix=/usr --disable-portaudio --enable-fsync-workaround "$rotation"
 GIT_DIR="$source_root/.git" GIT_WORK_TREE="$source_root" make -j"$JOBS" all
 mkdir -p "$out/$variant"
 cp jive jive_alsa "$out/$variant/"
 if [ "$variant" = instrumented ]; then
  cp jive "$out/$variant/audio-jive";cp jive_alsa "$out/$variant/audio-jive_alsa"
  "$SQUEEZE_TARGET-strip" --strip-unneeded "$out/$variant/audio-jive" "$out/$variant/audio-jive_alsa"
 fi
 cp src/config.h config.log "$out/$variant/"
 cp share/jive/net/SlimProto.lua "$out/$variant/SlimProto.lua"
 if [ "$variant" = instrumented ]; then
  cp src/audio/sb_audio_diag.h src/audio/audio_diag_redact.h src/audio/audio_capture.h src/audio/audio_flow.h "$out/$variant/"
  cp "$work/native-overlay/manifest.json" "$out/native-source-manifest.json"
 fi
 for exe in jive jive_alsa; do
  "$SQUEEZE_TARGET-readelf" -h -A -l -d -V "$exe" > "$out/$variant/$exe.elf.txt"
 done
 sha256sum jive jive_alsa
 done
sha256sum -c "$out/instrumentation-sources.sha256"
python3 "$root/scripts/verify-audio-firmware.py" --platform "$platform" --artifacts "$out" --source "$source_root" --recipes "$root/packaging/audio-diagnostics/recipes/$platform" --readelf "$SQUEEZE_TC/bin/$SQUEEZE_TARGET-readelf"
