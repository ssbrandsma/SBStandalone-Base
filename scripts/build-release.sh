#!/bin/sh
# Build local review artifacts only; this script never publishes or deploys.
set -eu
root=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)
target=${1:-all}
case "$target" in baby|fab4|rg35xxh|all) ;; *) echo 'usage: build-release.sh baby|fab4|rg35xxh|all' >&2;exit 2;; esac
if [ "$target" = all ]; then
 for platform in baby fab4 rg35xxh; do sh "$0" "$platform"; done
 python3 "$root/scripts/verify-release.py" "$root" "${SB_RELEASE_OUTPUT:-$root/build-package/$(tr -d '\r\n' < "$root/VERSION")}" all
 exit
fi
if [ "${SB_PACKAGE_AUDIO_DIAGNOSTICS:-0}" = 1 ]; then
 test "$target" != rg35xxh || { echo 'Audio firmware supports baby/fab4 only';exit 2; }
 bash "$root/scripts/build-audio-firmware.sh" "$target"
 python3 "$root/scripts/prepare-audio-radio.py" --source "${SB_AUDIO_RADIO_SOURCE:?Set SB_AUDIO_RADIO_SOURCE to the matching StreamPlayer.lua}" --output "$root/artifacts/audio-diagnostics/radio"
fi
if [ "$target" != rg35xxh ]; then
 portal=${ARM_PORTAL_TLS_PREFIX:-$root/build-portal-tls/prefix}
 if [ ! -f "$portal/lib/libwolfssl.a" ]; then sh "$root/scripts/build-portal-tls.sh"; fi
 image=${ARM_IMAGE_PREFIX:-$root/build-image-arm/prefix}
 if [ ! -f "$image/lib/libpng16.a" ] || [ ! -f "$image/lib/libjpeg.a" ]; then sh "$root/scripts/build-image-libs.sh"; fi
fi
export SB_PACKAGE_UPNP=1
export SB_PACKAGE_VERSION=$(tr -d '\r\n' < "$root/VERSION")
export SB_PACKAGE_OUTPUT=${SB_RELEASE_OUTPUT:-$root/build-package/$SB_PACKAGE_VERSION}
if [ "$target" = rg35xxh ]; then
 sh "$root/scripts/build-rg35xxh.sh"
else
 sh "$root/scripts/build-arm.sh" "$target"
fi
sh "$root/packaging/build-package.sh" "$target"
python3 "$root/scripts/verify-release.py" "$root" "$SB_PACKAGE_OUTPUT" "$target"
