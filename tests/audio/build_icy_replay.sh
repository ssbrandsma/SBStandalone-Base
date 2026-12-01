#!/bin/bash
# Builds offline-only probes; never installs or contacts firmware.
set -euo pipefail
root=$(CDPATH= cd -- "$(dirname -- "$0")/../.." && pwd)
source "${SB_SQUEEZE_SDK_ENV:-/mnt/c/Projects/squeeze_userbuild/env.sh}"
tree=${SB_ICY_BASELINE_TREE:-$SQUEEZE_BUILD_ROOT/audio-diagnostics-v2b/baby/baseline/tree/src/squeezeplay}
out=${1:-$root/.local/icy-periodicity}
work=$SQUEEZE_BUILD_ROOT/icy-periodicity
mkdir -p "$work" "$out"
# Refuse an accidental different decoder or filter revision.
python3 - "$root" "$tree" <<'PY'
import hashlib,json,pathlib,sys
root,tree=map(pathlib.Path,sys.argv[1:]);m=json.loads((root/'packaging/audio-diagnostics/manifest.json').read_text())
for relative in ['src/audio/decode/decode_aac.c','src/audio/streambuf.c']:
 key='src/squeezeplay/'+relative
 assert hashlib.sha256((tree/relative).read_bytes()).hexdigest()==m[key]['original_sha256'],relative+' baseline revision differs'
PY
cp "$root/tests/audio/icy_decoder_replay.c" "$root/tests/audio/native_icy.c" "$work/"
$CC $CFLAGS -std=gnu99 -D_GNU_SOURCE -DHAVE_CONFIG_H -DSB_AAC_SOURCE=\"$tree/src/audio/decode/decode_aac.c\" -I"$tree/src" -I"$SQUEEZE_SYSROOT/usr/include" -I"$SQUEEZE_SYSROOT/usr/include/SDL" -ffunction-sections -fdata-sections "$work/icy_decoder_replay.c" "$tree/src/audio/mp4.c" $LDFLAGS -Wl,--gc-sections -lfdk-aac -lm -o "$work/icy-decoder-replay"
$CC $CFLAGS -std=gnu99 -D_GNU_SOURCE -DHAVE_CONFIG_H -DSB_STREAM_SOURCE=\"$tree/src/audio/streambuf.c\" -I"$tree/src" -I"$SQUEEZE_SYSROOT/usr/include" -I"$SQUEEZE_SYSROOT/usr/include/SDL" -ffunction-sections -fdata-sections "$work/native_icy.c" "$tree/src/audio/fifo.c" $LDFLAGS -Wl,--gc-sections -lSDL -lpthread -o "$work/native-icy"
cp "$work/icy-decoder-replay" "$out/icy-decoder-replay-arm"
cp "$work/native-icy" "$out/native-icy-arm"
