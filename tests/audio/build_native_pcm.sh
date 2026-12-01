#!/bin/bash
set -Eeuo pipefail
root=$(CDPATH= cd -- "$(dirname -- "$0")/../.." && pwd)
source "${SB_SQUEEZE_SDK_ENV:-/mnt/c/Projects/squeeze_userbuild/env.sh}"
platform=${1:-baby}
if [ "$platform" = fab4 ];then CFLAGS="-O2 -g -march=armv6 -mtune=arm1136jf-s -mfloat-abi=soft -fno-strict-aliasing";fi
tree=${SB_AUDIO_BUILD_ROOT:-$SQUEEZE_BUILD_ROOT/audio-diagnostics-v2b}/$platform/instrumented/tree/src/squeezeplay
work=$SQUEEZE_BUILD_ROOT/audio-pcm-harness/$platform
mkdir -p "$work/diag";chmod 700 "$work/diag";cp "$root/tests/audio/native_pcm.c" "$work/"
$CC $CFLAGS -std=gnu99 -D_GNU_SOURCE -DHAVE_CONFIG_H -I"$tree/src" \
 -DSB_PCM_SOURCE=\"$tree/src/audio/decode/decode_output.c\" \
 -I"$SQUEEZE_SYSROOT/usr/include" -I"$SQUEEZE_SYSROOT/usr/include/SDL" \
 -ffunction-sections -fdata-sections "$work/native_pcm.c" "$tree/src/audio/decode/audio_helper.c" "$tree/src/audio/fifo.c" \
 $LDFLAGS -Wl,--gc-sections -lSDL -lpthread -lm -lrt -o "$work/native-pcm-arm"
SB_AUDIO_DIAG_DIR="$work/diag" qemu-arm -L "$SQUEEZE_SYSROOT" -E LD_LIBRARY_PATH="$SQUEEZE_SYSROOT/usr/lib:$SQUEEZE_SYSROOT/lib" "$work/native-pcm-arm"
