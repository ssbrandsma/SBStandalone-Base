#!/bin/bash
set -Eeuo pipefail
root=$(CDPATH= cd -- "$(dirname -- "$0")/../.." && pwd)
source "${SB_SQUEEZE_SDK_ENV:-/mnt/c/Projects/squeeze_userbuild/env.sh}"
platform=${1:-baby}
if [ "$platform" = fab4 ];then CFLAGS="-O2 -g -march=armv6 -mtune=arm1136jf-s -mfloat-abi=soft -fno-strict-aliasing";fi
variant=${2:-instrumented}
tree=${SB_AUDIO_BUILD_ROOT:-$SQUEEZE_BUILD_ROOT/audio-diagnostics-v2b}/$platform/$variant/tree/src/squeezeplay
work=$SQUEEZE_BUILD_ROOT/audio-codec-harness/$platform-$variant
mkdir -p "$work"
cp "$root/tests/audio/native_codec.c" "$work/"
$CC $CFLAGS -std=gnu99 -D_GNU_SOURCE -DHAVE_CONFIG_H -I"$tree/src" -I"${SB_AUDIO_BUILD_ROOT:-$SQUEEZE_BUILD_ROOT/audio-diagnostics-v2b}/$platform/instrumented/tree/src/squeezeplay/src" \
 -I"$SQUEEZE_SYSROOT/usr/include" -I"$SQUEEZE_SYSROOT/usr/include/SDL" \
 -ffunction-sections -fdata-sections "$work/native_codec.c" \
 "$tree/src/audio/decode/decode_aac.c" "$tree/src/audio/decode/decode_mad.c" "$tree/src/audio/mp4.c" \
 $LDFLAGS -Wl,--gc-sections -lfdk-aac -lmad -lm -lrt -o "$work/native-codec-arm"
name=native-codec-arm
if [ "$variant" = baseline ];then name=native-codec-baseline-arm;fi
cp "$work/native-codec-arm" "$root/artifacts/audio-diagnostics/$platform/$name"
printf '%s\n' "$work/native-codec-arm"
