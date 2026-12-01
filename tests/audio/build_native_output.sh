#!/bin/bash
set -Eeuo pipefail
root=$(CDPATH= cd -- "$(dirname -- "$0")/../.." && pwd)
source "${SB_SQUEEZE_SDK_ENV:-/mnt/c/Projects/squeeze_userbuild/env.sh}"
platform=${1:-baby}
if [ "$platform" = fab4 ];then CFLAGS="-O2 -g -march=armv6 -mtune=arm1136jf-s -mfloat-abi=soft -fno-strict-aliasing";fi
tree=${SB_AUDIO_BUILD_ROOT:-$SQUEEZE_BUILD_ROOT/audio-diagnostics-v2b}/$platform/instrumented/tree/src/squeezeplay
work=$SQUEEZE_BUILD_ROOT/audio-output-harness/$platform
mkdir -p "$work"
cp "$root/tests/audio/native_output.c" "$work/"
$CC $CFLAGS -std=gnu99 -D_GNU_SOURCE -DHAVE_CONFIG_H -I"$tree/src" \
 -DSB_AUDIO_BACKEND_SOURCE=\"$tree/src/audio/decode/decode_alsa_backend.c\" \
 -I"$SQUEEZE_SYSROOT/usr/include" -I"$SQUEEZE_SYSROOT/usr/include/SDL" \
 -ffunction-sections -fdata-sections "$work/native_output.c" \
 "$tree/src/audio/decode/audio_helper.c" "$tree/src/audio/fifo.c" \
 $LDFLAGS -Wl,--gc-sections -lasound -lSDL -lpthread -lm -lrt -o "$work/native-output-arm"
cp "$work/native-output-arm" "$root/artifacts/audio-diagnostics/$platform/native-output-arm"
mkdir -p "$work/diag";chmod 700 "$work/diag"
SB_AUDIO_DIAG_DIR="$work/diag" qemu-arm -L "$SQUEEZE_SYSROOT" -E LD_LIBRARY_PATH="$SQUEEZE_SYSROOT/usr/lib:$SQUEEZE_SYSROOT/lib" "$work/native-output-arm"
