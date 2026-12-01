#!/bin/sh
# Public-header syntax checks only; not a vendor build or ABI qualification.
set -eu
source_root=${1:?usage: check_squeezeplay_units.sh SOURCE OVERLAY}
overlay_root=${2:?usage: check_squeezeplay_units.sh SOURCE OVERLAY}
base=$(CDPATH= cd -- "$(dirname -- "$0")/../.." && pwd)
source_root=$(CDPATH= cd -- "$source_root" && pwd)
overlay_root=$(CDPATH= cd -- "$overlay_root" && pwd)
output=$(mktemp -d /tmp/sb-audio-check.XXXXXX)
cd "$source_root"
for unit in audio/streambuf audio/decode/decode audio/decode/decode_output audio/decode/decode_mad; do
 "${CC:-gcc}" -std=gnu99 -D_GNU_SOURCE -DSDL_HAS_64BIT_TYPE=1 -DHAVE_ARPA_INET_H=1 -DFPM_DEFAULT=1 -include time.h \
  -I"$base/tools/jive-render-diag/compile-headers" -I"$overlay_root/src/squeezeplay/src" \
  -Isrc/squeezeplay/src -Isrc/SDL-1.2.13/include -Isrc/lua-5.1.1/src \
  -Isrc/tolua++-1.0.92/include -Isrc/libmad-0.15.1b \
  -c "$overlay_root/src/squeezeplay/src/$unit.c" -o "$output/$(basename "$unit").o"
done
printf 'Compiled four public-header units in %s\n' "$output"
