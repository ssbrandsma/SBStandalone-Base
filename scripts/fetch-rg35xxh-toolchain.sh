#!/bin/sh
# Fetch and verify the pinned reproducible toolchain for the rg35xxh target:
# Bootlin aarch64 musl cross-compiler plus a pinned host CMake.
# Static musl output carries no glibc dependency, so the StockOS glibc 2.35
# ceiling is met by construction. Idempotent; safe to re-run.
set -eu
root=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)
TC_NAME=aarch64--musl--stable-2020.02-2
TC_SHA256=0798b1b11969b0a6f792ae52f19e8da40d7fcce147d6c202fe27e1a43345375d
TC_URL=https://toolchains.bootlin.com/downloads/releases/toolchains/aarch64/tarballs/$TC_NAME.tar.bz2
CMAKE_VER=3.31.8
CMAKE_SHA256=630615d8e98ac33eba7fbe472626dff5c899c85af3c024585ae109166a6909d0
CMAKE_URL=https://github.com/Kitware/CMake/releases/download/v$CMAKE_VER/cmake-$CMAKE_VER-linux-x86_64.tar.gz
dir=${SB_RG35XXH_TOOLCHAIN_DIR:-$root/build-toolchains}
mkdir -p "$dir"
fetch() {
  file=$1 url=$2 sha=$3
  if [ -f "$dir/$file" ] && [ "$(sha256sum "$dir/$file" | awk '{print $1}')" = "$sha" ]; then
    echo "cached: $file"
  else
    echo "fetching: $url"
    curl -sSL --max-time 600 -o "$dir/$file.download" "$url"
    test "$(sha256sum "$dir/$file.download" | awk '{print $1}')" = "$sha" || { echo "SHA-256 mismatch: $file" >&2; exit 1; }
    mv "$dir/$file.download" "$dir/$file"
  fi
}
fetch "$TC_NAME.tar.bz2" "$TC_URL" "$TC_SHA256"
fetch "cmake-$CMAKE_VER-linux-x86_64.tar.gz" "$CMAKE_URL" "$CMAKE_SHA256"
if [ ! -x "$dir/$TC_NAME/bin/aarch64-buildroot-linux-musl-gcc" ]; then
  tar -xjf "$dir/$TC_NAME.tar.bz2" -C "$dir"
fi
if [ ! -x "$dir/cmake-$CMAKE_VER-linux-x86_64/bin/cmake" ]; then
  tar -xzf "$dir/cmake-$CMAKE_VER-linux-x86_64.tar.gz" -C "$dir"
fi
"$dir/$TC_NAME/bin/aarch64-buildroot-linux-musl-gcc" --version | head -1
"$dir/cmake-$CMAKE_VER-linux-x86_64/bin/cmake" --version | head -1
