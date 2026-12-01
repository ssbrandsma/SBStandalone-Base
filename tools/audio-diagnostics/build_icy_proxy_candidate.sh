#!/bin/bash
# OFFLINE test candidate only. No installation, publishing or device access.
set -euo pipefail
root=$(CDPATH= cd -- "$(dirname -- "$0")/../.." && pwd)
proxyroot=${SBHTTPSPROXY_ROOT:-/mnt/c/Projects/SBHttpsProxy}
cc=${ARM_TOOLCHAIN_DIR:-$proxyroot/build/toolchains/armv5-eabi--musl--stable-2020.02-2}/bin/arm-buildroot-linux-musleabi-gcc
tls=${ARM_TLS_PREFIX:-$proxyroot/build/arm/prefix}
wolf=${ARM_WOLFSSL_PREFIX:-$root/build-proxy-tls/prefix}
out=${1:-$root/.local/icy-periodicity/sbproxy-corrected-arm}
mkdir -p "$(dirname "$out")"
"$cc" -static -Os -marm -march=armv5te -mtune=arm926ej-s -mfloat-abi=soft -ffunction-sections -fdata-sections -std=c99 -pthread -Wl,--gc-sections -D_GNU_SOURCE -I"$wolf/include" -I"$tls/include" "$root/native/sbproxy/sbproxy.c" "$root/native/sbproxy/hls_playlist.c" "$root/native/sbproxy/hls_audio.c" "$root/native/sbproxy/hls_relay.c" "$root/native/sbproxy/hls_id3.c" "$root/native/sbproxy/hls_metadata.c" "$tls/lib/libcurl.a" "$wolf/lib/libwolfssl.a" -o "$out"
sha256sum "$cc" "$tls/lib/libcurl.a" "$wolf/lib/libwolfssl.a" "$out" > "$out.build-inputs.sha256"
