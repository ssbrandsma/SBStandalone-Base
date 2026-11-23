#!/bin/sh
# Reproducible rg35xxh (AArch64 musl static) build of the core daemons.
# Excludes SqueezeOS-only components: TinySC control (no TinySC on the
# handheld), storage helpers/UBI (Baby-only) and the maintenance helper
# (System V IPC snapshot; unavailable on the 4.9 StockOS kernel).
set -eu
root=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)
toolchain=${SB_RG35XXH_TOOLCHAIN_DIR:-$root/build-toolchains}/aarch64--musl--stable-2020.02-2
target=aarch64-buildroot-linux-musl
cc="$toolchain/bin/$target-gcc"
strip="$toolchain/bin/$target-strip"
size="$toolchain/bin/$target-size"
readelf="$toolchain/bin/$target-readelf"
deps=${SB_RG35XXH_DEPS:-$root/build-rg35xxh-deps}
image_prefix=$deps/image/prefix
portal_prefix=$deps/portal-tls/prefix
proxy_prefix=$deps/proxy-tls/prefix
curl_prefix=$deps/curl/prefix
test -x "$cc" || { echo "run scripts/fetch-rg35xxh-toolchain.sh first" >&2; exit 1; }
if [ ! -f "$image_prefix/lib/libjpeg.a" ] || [ ! -f "$portal_prefix/lib/libwolfssl.a" ] || \
   [ ! -f "$proxy_prefix/lib/libwolfssl.a" ] || [ ! -f "$curl_prefix/lib/libcurl.a" ]; then
  sh "$root/scripts/build-rg35xxh-deps.sh"
fi
out="$root/build-arm/rg35xxh"
mkdir -p "$out"
flags="-Os -march=armv8-a+crc -mtune=cortex-a53 -ffunction-sections -fdata-sections -DSB_TARGET_RG35XXH=1"

"$cc" -static $flags -D_GNU_SOURCE -std=c99 -Wall -Wextra -Wpedantic -Wl,--gc-sections \
 "$root/native/sbterminal/helper.c" "$root/native/sbterminal/account.c" -o "$out/sb-terminal-helper"
"$strip" --strip-all "$out/sb-terminal-helper"

"$cc" -static $flags -std=c99 -Wall -Wextra -Wpedantic -Wl,--gc-sections \
  -I"$root/native/sbbase/include" "$root/native/sbbase/src/main.c" "$root/native/sblifecycle/tinysc.c" -pthread "$root/native/sbbase/src/ownership_bridge.c" "$root/native/common/upnp_ipc.c" "$root/native/common/music_resource_ipc.c" \
  "$root/native/sbbase/src/protocol.c" "$root/native/sbbase/src/nowplaying.c" \
  "$root/native/sbbase/src/alarms.c" "$root/native/sbbase/src/sleep.c" \
  "$root/native/sbbase/src/output_queue.c" "$root/native/sbbase/src/slim_controller.c" \
  "$root/native/sbbase/src/lms_command.c" "$root/native/common/music_contracts.c" -o "$out/sbbase"

"$cc" -static $flags -std=c99 -Wall -Wextra -pthread -Wl,--gc-sections \
  -D_GNU_SOURCE -D_POSIX_C_SOURCE=200809L -DMG_ENABLE_EPOLL=0 -DMG_ENABLE_POLL=1 \
  -DMG_ENABLE_DIRLIST=0 -DMG_ENABLE_SSI=0 -DMG_TLS=MG_TLS_WOLFSSL -I"$portal_prefix/include" -I"$portal_prefix/include/wolfssl" -include "$root/native/sbwebserver/src/portal_tls_config.h" -I"$root/native/sbwebserver/src" -I"$image_prefix/include" -I"$root/native/sbbase/include" \
  -I"$root/native/sbwebserver/third_party" -I"$root/native/sbwebserver/third_party/yxml" "$root/native/sbwebserver/src/"*.c \
  "$root/native/sbwebserver/third_party/mongoose.c" "$root/native/sbwebserver/third_party/yxml/yxml.c" "$root/native/sbbase/src/alarms.c" "$root/native/sbbase/src/nowplaying.c" "$root/native/common/crash_archive.c" "$image_prefix/lib/libz.a" "$portal_prefix/lib/libwolfssl.a" -o "$out/sbwebserver"

"$cc" -static $flags -std=c99 -Wall -Wextra -Wpedantic -pthread -Wl,--gc-sections \
  -D_GNU_SOURCE -I"$proxy_prefix/include" -I"$curl_prefix/include" "$root/native/sbproxy/sbproxy.c" \
  "$root/native/sbproxy/hls_playlist.c" "$root/native/sbproxy/hls_audio.c" "$root/native/sbproxy/hls_relay.c" \
  "$root/native/sbproxy/hls_id3.c" "$root/native/sbproxy/hls_metadata.c" \
  "$curl_prefix/lib/libcurl.a" "$proxy_prefix/lib/libwolfssl.a" "$image_prefix/lib/libz.a" -o "$out/sbproxy"

"$cc" -std=c99 -Os $flags -static -pthread \
 -D_GNU_SOURCE -DMG_ENABLE_EPOLL=0 -DMG_ENABLE_POLL=1 -DMG_ENABLE_DIRLIST=0 -DMG_ENABLE_SSI=0 \
 -Wall -Wextra -I"$root/native/sbvpn" -I"$root/native/sbwebserver/third_party" \
 "$root/native/sbvpn/main.c" "$root/native/sbvpn/profile.c" "$root/native/sbvpn/store.c" \
 "$root/native/sbvpn/process.c" "$root/native/sbvpn/ownership.c" "$root/native/sbvpn/network.c" "$root/native/sbvpn/json.c" "$root/native/sbvpn/traffic.c" "$root/native/sbvpn/verification.c" \
 "$root/native/sbwebserver/third_party/mongoose.c" -o "$out/sbvpn"

"$cc" -static $flags -std=c99 -Wall -Wextra -Wl,--gc-sections \
  -I"$root/native/svgpngrenderer/third_party" -I"$image_prefix/include" \
  "$root/native/svgpngrenderer/main.c" "$root/native/svgpngrenderer/raster.c" \
  "$image_prefix/lib/libpng16.a" "$image_prefix/lib/libjpeg.a" "$image_prefix/lib/libz.a" \
  -lm -o "$out/svgpngrenderer"

"$strip" --strip-all "$out/sbbase" "$out/sbwebserver" "$out/sbproxy" "$out/sbvpn" "$out/svgpngrenderer"
file "$out/sbbase" "$out/sbwebserver" "$out/sbproxy" "$out/sbvpn" "$out/svgpngrenderer"
"$size" "$out/sbbase" "$out/sbwebserver" "$out/sbproxy" "$out/sbvpn" "$out/svgpngrenderer"

sh "$root/scripts/verify-rg35xxh.sh" "$out" "$readelf"

{
  echo "target=rg35xxh"
  echo "flags=$flags"
  "$cc" --version | head -1
  sha256sum "$cc" "$curl_prefix/lib/libcurl.a" "$proxy_prefix/lib/libwolfssl.a" "$portal_prefix/lib/libwolfssl.a" \
    "$image_prefix/lib/libz.a" "$image_prefix/lib/libpng16.a" "$image_prefix/lib/libjpeg.a"
} > "$out/build-manifest.txt"

# Network music runtime (same 0.7.5 release profile as baby/fab4).
if [ "${SB_PACKAGE_UPNP:-1}" = 1 ]; then
  ARM_TOOLCHAIN_DIR="$toolchain" ARM_TOOLCHAIN_TRIPLE="$target" \
    ARM_IMAGE_PREFIX="$image_prefix" ARM_PORTAL_TLS_PREFIX="$portal_prefix" \
    sh "$root/scripts/build-music-session-arm.sh" rg35xxh
  ARM_TOOLCHAIN_DIR="$toolchain" ARM_TOOLCHAIN_TRIPLE="$target" \
    CMAKE="${CMAKE:-$root/build-toolchains/cmake-3.31.8-linux-x86_64/bin/cmake}" \
    sh "$root/scripts/build-upnp-arm.sh" rg35xxh
fi
