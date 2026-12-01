#!/bin/sh
set -eu
root=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)
# 0.7.5 release profile includes network music; explicit 0 is diagnostic only.
SB_PACKAGE_UPNP=${SB_PACKAGE_UPNP:-1}
export SB_PACKAGE_UPNP

# The cross-toolchain is Linux ELF; Git Bash must enter WSL first.
case "$(uname -s)" in
  MINGW*|MSYS*|CYGWIN*)
    command -v wsl.exe >/dev/null 2>&1 || { echo "WSL is required for the Linux ARM toolchain" >&2; exit 1; }
    windows_script=$(cygpath -m "$root/packaging/build-package.sh")
    linux_script=$(MSYS_NO_PATHCONV=1 wsl.exe --exec wslpath -u "$windows_script" | tr -d '\r')
    test -n "$linux_script" || { echo "Could not resolve project path in WSL" >&2; exit 1; }
    echo "Running in WSL: packaging/build-package.sh $*"
    MSYS_NO_PATHCONV=1 exec wsl.exe --exec sh "$linux_script" "$@"
    ;;
esac

platform=${1:-baby}
case "$platform" in
 all) sh "$0" baby; sh "$0" fab4; sh "$0" rg35xxh; exit ;;
 baby|fab4|rg35xxh) ;;
 *) echo "Usage: $0 [baby|fab4|rg35xxh|all]" >&2; exit 2 ;;
esac
if [ "$platform" = rg35xxh ]; then
 test -x "$root/build-arm/$platform/sbvpn" || { echo "Build scripts/build-rg35xxh.sh first" >&2; exit 1; }
 sh "$root/scripts/verify-rg35xxh.sh" "$root/build-arm/$platform"
else
 test -x "$root/build-arm/$platform/sbvpn" || { echo "Build scripts/build-vpn-arm.sh first" >&2; exit 1; }
 sh "$root/scripts/verify-arm.sh" "$platform" "$root/build-arm/$platform"
fi
config=${SB_PACKAGE_CONFIG:-$root/config.json}
test -f "$config" || { echo "missing package catalog: $config" >&2; exit 1; }
module="$root/artifacts/sbubifs-authorized.ko"
expected_sha=63652ce67df06a78abb84a4986253bdab02fbd7b7c000779c60b3d393ba9566b
image="$root/artifacts/ubi/sbdata-empty.ubifs"
expected_image_sha=34f26e33d80393c1f1f497e85dff6b78dbc6fc0e2df98ed1150ea45c6631065d
if [ "$platform" = baby ]; then
test "$(wc -c <"$module" | tr -d ' ')" = 199119 || { echo "incorrect authorized module size" >&2; exit 1; }
test "$(sha256sum "$module" | awk '{print $1}')" = "$expected_sha" || { echo "incorrect authorized module SHA-256" >&2; exit 1; }
test "$(wc -c <"$image" | tr -d ' ')" = 1806336 || { echo "incorrect sbdata image size" >&2; exit 1; }
test "$(sha256sum "$image" | awk '{print $1}')" = "$expected_image_sha" || { echo "incorrect sbdata image SHA-256" >&2; exit 1; }
fi
stage=${SB_PACKAGE_STAGE:-$root/build-package/$platform/StandaloneBase}
output=${SB_PACKAGE_OUTPUT:-$root/build-package}
mkdir -p "$output"
output=$(CDPATH= cd -- "$output" && pwd)
version=${SB_PACKAGE_VERSION:-$(tr -d '\r\n' < "$root/VERSION")}
case "$version" in ''|*[!0-9A-Za-z.-]*) echo 'Invalid package version' >&2; exit 2;; esac
test "$version" = "$(tr -d '\r\n' < "$root/VERSION")" || { echo "Package version must match VERSION" >&2; exit 2; }
export SB_PACKAGE_VERSION="$version"
zipfile="$output/StandaloneBase-$version-$platform.zip"
rm -rf "$stage"
mkdir -p "$stage"
cp "$root/applet/Platform.lua" "$root/applet/StandaloneBaseMeta.lua" "$root/applet/StandaloneBaseApplet.lua" "$root/applet/StorageManager.lua" "$root/applet/ExtendedStorageState.lua" "$root/applet/TimeSync.lua" "$root/applet/TimeResolver.lua" "$root/applet/RemoteBridge.lua" "$root/applet/ServerMigration.lua" "$root/applet/NetworkAddress.lua" "$root/applet/strings.txt" "$stage/"
cp "$root/build-arm/$platform/sbbase" "$root/build-arm/$platform/sbwebserver" "$root/build-arm/$platform/sbproxy" "$stage/"
if [ "$platform" != rg35xxh ]; then
 cp "$root/build-arm/$platform/sb-storage-helper" "$root/build-arm/$platform/sb-storage-updater" "$stage/"
fi
cp "$root/build-arm/$platform/svgpngrenderer" "$stage/"
cp "$root/build-arm/$platform/sb-terminal-helper" "$stage/"
chmod 0755 "$stage/sb-terminal-helper"
cp "$root/applet/ImageRender.lua" "$root/applet/ArtworkUrlNormalizer.lua" "$stage/"
cp "$root/applet/Artwork.lua" "$stage/"
cp "$root/applet/InstallerCompat.lua" "$stage/"
cp "$root/applet/InstallerTransaction.lua" "$stage/"
cp "$root/applet/CrashArchive.lua" "$stage/"
cp "$root/applet/HttpTrace.lua" "$stage/"
cp "$root/applet/FirmwareUpdates.lua" "$stage/"
cp "$root/applet/AlarmPlayback.lua" "$stage/"
cp "$root/applet/LifecycleHeartbeat.lua" "$stage/"
if [ "$platform" != rg35xxh ]; then
 cp "$root/build-arm/$platform/sb-tinysc-control" "$stage/"
 chmod 0755 "$stage/sb-tinysc-control"
fi
cp "$root/native/svgpngrenderer/THIRD_PARTY.md" "$stage/SVG-THIRD-PARTY-NOTICES"
chmod 0755 "$stage/svgpngrenderer"
if [ "$platform" != rg35xxh ]; then
 cp "$root/scripts/storage-setup.sh" "$root/scripts/storage-boot.sh" "$stage/"
fi
cp "$root/scripts/patch-squeezeplay-artwork.sh" "$stage/"
if [ "$platform" = baby ]; then
 cp "$module" "$stage/sbubifs-authorized.ko"
 cp "$image" "$stage/sbdata-empty.ubifs"
fi
cp "$root/native/sbwebserver/web/index.html" "$stage/index.html"
for asset in terminal.html terminal.js terminal.css terminal-xterm.js terminal-xterm.css terminal-fit.js XTERM-LICENSE XTERM-FIT-LICENSE; do
  cp "$root/native/sbwebserver/web/$asset" "$stage/$asset"
done
printf '%s\n' '{"web_terminal_enabled":false,"web_terminal_allow_root":false,"web_terminal_allow_remote":false,"web_terminal_idle_seconds":300}' > "$stage/terminal-defaults.json"
cp "$root/native/sbwebserver/web/css/style.css" "$stage/style.css"
cp "$root/native/sbwebserver/third_party/yxml/COPYING" "$stage/YXML-LICENSE"
if [ "$platform" = rg35xxh ] && [ -z "${ARM_PORTAL_TLS_PREFIX:-}" ]; then
 portal_tls_prefix=$root/build-rg35xxh-deps/portal-tls/prefix
else
 portal_tls_prefix=${ARM_PORTAL_TLS_PREFIX:-$root/build-portal-tls/prefix}
fi
cp "$portal_tls_prefix/PORTAL-TLS-LICENSE" "$stage/PORTAL-TLS-LICENSE"
cp "$portal_tls_prefix/portal-tls-manifest.txt" "$stage/portal-tls-manifest.txt"
cp "$root/build-arm/$platform/sbvpn" "$stage/sbvpn"
cp "$root/applet/Vpn.lua" "$stage/Vpn.lua"
cp "$root/native/sbwebserver/web/js/secure.js" "$stage/secure.js"
cp "$root/native/sbwebserver/web/js/vpn.js" "$stage/vpn.js"
cp "$root/native/sbwebserver/web/js/repositories.js" "$stage/repositories.js"
cp "$root/applet/PlaybackFenceV4.lua" "$root/applet/RadioStop.lua" "$root/applet/SbCapture.lua" "$stage/"
cp "$root/native/sbwebserver/web/js/app.js" "$stage/app.js"
cp "$root/native/sbwebserver/web/js/backup.js" "$stage/backup.js"
cp "$root/native/sbwebserver/web/js/firmware.js" "$stage/firmware.js"
cp "$root/native/sbwebserver/web/js/remote.js" "$stage/remote.js"
cp "$root/native/sbwebserver/web/js/logs.js" "$stage/logs.js"
cp "$root/native/sbwebserver/web/js/audio-diagnostics.js" "$stage/audio-diagnostics.js"
cp "$root/native/sbwebserver/web/js/performance.js" "$stage/performance.js"
cp "$root/native/sbwebserver/web/vendor/uplot/uPlot.iife.min.js" "$stage/uPlot.iife.min.js"
cp "$root/native/sbwebserver/web/vendor/uplot/uPlot.min.css" "$stage/uPlot.min.css"
cp "$root/native/sbwebserver/web/vendor/uplot/LICENSE" "$stage/UPLOT-LICENSE"
cp "$root/native/sbwebserver/web/assets/virtual-radio/radio-front.webp" "$stage/radio-front.webp"
cp "$root/native/sbwebserver/web/assets/virtual-radio/touch-front.webp" "$stage/touch-front.webp"
cp "$config" "$stage/config.json"
cp "$root/config/catalog.example.json" "$stage/catalog.json"
cp "$root/native/sbproxy/cacert.pem" "$stage/cacert.pem"
chmod 0755 "$stage/sbvpn" "$stage/sbbase" "$stage/sbwebserver" "$stage/sbproxy" "$stage/patch-squeezeplay-artwork.sh"
if [ "$platform" != rg35xxh ]; then
 chmod 0755 "$stage/sb-storage-helper" "$stage/sb-storage-updater" "$stage/storage-setup.sh" "$stage/storage-boot.sh"
fi
cp "$root/build-arm/$platform/build-manifest.txt" "$stage/"
printf '%s\n' "$platform" > "$stage/build-target"
printf '%s\n' "$version" > "$stage/build-version"
if [ "${SB_PACKAGE_UPNP:-0}" = 1 ]; then
  sh "$root/packaging/stage-upnp.sh" "$platform" "$stage"
fi
if [ "${SB_PACKAGE_AUDIO_DIAGNOSTICS:-0}" = 1 ]; then
 test "$platform" != rg35xxh || { echo 'No native audio firmware profile for rg35xxh';exit 2; }
 python3 "$root/packaging/stage-audio.py" "$root" "$platform" "$stage"
fi
rm -f "$zipfile"
python3 - "$stage" "$zipfile" "$platform" <<'PYZIP'
import sys, zipfile, stat
from pathlib import Path
stage=Path(sys.argv[1])
shared={'sb-terminal-helper','sbvpn','sbbase','sbproxy','sbwebserver','svgpngrenderer','patch-squeezeplay-artwork.sh','sbupnp','sbbase-network','sbwebserver-network','audio-install.sh','audio-jive','audio-jive_alsa'}
squeezeos_only={'sb-tinysc-control','sb-storage-helper','sb-storage-updater','storage-setup.sh','storage-boot.sh'}
executables=shared if sys.argv[3]=='rg35xxh' else shared|squeezeos_only
with zipfile.ZipFile(sys.argv[2], 'w', zipfile.ZIP_DEFLATED) as z:
    for f in sorted(stage.iterdir()):
        info=zipfile.ZipInfo.from_file(f,f.name)
        info.create_system=3
        info.external_attr=(stat.S_IFREG | (0o755 if f.name in executables else 0o644)) << 16
        info.compress_type=zipfile.ZIP_DEFLATED
        z.writestr(info,f.read_bytes())
PYZIP
echo "$zipfile"

python3 "$root/packaging/target-metadata.py" "$root" "$platform" "$zipfile"
