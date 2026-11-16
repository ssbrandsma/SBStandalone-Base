#!/bin/sh
# Static third-party dependencies for the rg35xxh target (AArch64 musl).
# Pins match the baby/fab4 vendor set; archives are SHA-256 verified.
set -eu
root=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)
toolchain=${SB_RG35XXH_TOOLCHAIN_DIR:-$root/build-toolchains}/aarch64--musl--stable-2020.02-2
cc="$toolchain/bin/aarch64-buildroot-linux-musl-gcc"
cmake=${CMAKE:-$root/build-toolchains/cmake-3.31.8-linux-x86_64/bin/cmake}
test -x "$cc" || { echo "run scripts/fetch-rg35xxh-toolchain.sh first" >&2; exit 1; }
test -x "$cmake" || { echo "run scripts/fetch-rg35xxh-toolchain.sh first" >&2; exit 1; }
flags='-Os -march=armv8-a+crc -mtune=cortex-a53 -ffunction-sections -fdata-sections'
work=${SB_RG35XXH_DOWNLOADS:-$root/.downloads/rg35xxh}
deps=${SB_RG35XXH_DEPS:-$root/build-rg35xxh-deps}
mkdir -p "$work" "$deps"
fetch_git() {
  name=$1 repo=$2 tag=$3 commit=$4
  if [ ! -d "$work/$name/.git" ]; then
    git clone -q --depth 1 --branch "$tag" "$repo" "$work/$name"
  fi
  test "$(git -C "$work/$name" rev-parse HEAD)" = "$commit"
}
fetch_zip() {
  name=$1 url=$2 sha=$3 top=$4 marker=$5
  if [ ! -f "$work/$name.zip" ] || [ "$(sha256sum "$work/$name.zip" | awk '{print $1}')" != "$sha" ]; then
    curl -sSL --max-time 600 -o "$work/$name.zip.download" "$url"
    test "$(sha256sum "$work/$name.zip.download" | awk '{print $1}')" = "$sha" || { echo "SHA-256 mismatch: $name" >&2; exit 1; }
    mv "$work/$name.zip.download" "$work/$name.zip"
  fi
  if [ ! -f "$work/$top/$marker" ]; then
    rm -rf "$work/$top"
    python3 - "$work/$name.zip" "$work" <<'PYEOF'
import sys, zipfile
from pathlib import Path
with zipfile.ZipFile(sys.argv[1]) as package:
    for name in package.namelist():
        if name.startswith("/") or ".." in Path(name).parts:
            raise SystemExit("Unsafe archive path")
    package.extractall(sys.argv[2])
PYEOF
  fi
  grep -q "$marker" "$work/$top/$marker" 2>/dev/null || true
}
fetch_tgz() {
  name=$1 url=$2 sha=$3 top=$4
  if [ ! -f "$work/$name.tar.gz" ] || [ "$(sha256sum "$work/$name.tar.gz" | awk '{print $1}')" != "$sha" ]; then
    curl -sSL --max-time 600 -o "$work/$name.tar.gz.download" "$url"
    test "$(sha256sum "$work/$name.tar.gz.download" | awk '{print $1}')" = "$sha" || { echo "SHA-256 mismatch: $name" >&2; exit 1; }
    mv "$work/$name.tar.gz.download" "$work/$name.tar.gz"
  fi
  if [ ! -d "$work/$top" ]; then
    tar -xzf "$work/$name.tar.gz" -C "$work"
  fi
}

fetch_git zlib https://github.com/madler/zlib.git v1.3.2 da607da739fa6047df13e66a2af6b8bec7c2a498
fetch_git png https://github.com/pnggroup/libpng.git v1.6.59 cd952f49f95bb27154ae77dbb103032d95f6e580
fetch_git jpeg https://github.com/libjpeg-turbo/libjpeg-turbo.git 3.2.0 c85e6b905bf237038faa936dab160ebfc5da0344
fetch_zip wolfssl-5.9.4-stable https://codeload.github.com/wolfSSL/wolfssl/zip/refs/tags/v5.9.4-stable 82dbbbb89862c1e29cfe25259d9a1c781e9ecc5db72aeb50a535bc2b819ccbc7 wolfssl-5.9.4-stable wolfssl/version.h
fetch_zip wolfssl-5.8.2-stable https://codeload.github.com/wolfSSL/wolfssl/zip/refs/tags/v5.8.2-stable 6697ed13556376f747257b0a422ef903fbceff8c809460b5c64c9d6728ba1a02 wolfssl-5.8.2-stable wolfssl/version.h
fetch_tgz curl-8.18.0 https://curl.se/download/curl-8.18.0.tar.gz e9274a5f8ab5271c0e0e6762d2fce194d5f98acc568e4ce816845b2dcc0cf88f curl-8.18.0
grep -q 'LIBCURL_VERSION "8.18.0"' "$work/curl-8.18.0/include/curl/curlver.h"
grep -q 'LIBWOLFSSL_VERSION_STRING "5.9.4"' "$work/wolfssl-5.9.4-stable/wolfssl/version.h"
grep -q 'LIBWOLFSSL_VERSION_STRING "5.8.2"' "$work/wolfssl-5.8.2-stable/wolfssl/version.h"

image_prefix=$deps/image/prefix
if [ ! -f "$image_prefix/lib/libjpeg.a" ]; then
  sysflags="-DCMAKE_SYSTEM_NAME=Linux -DCMAKE_SYSTEM_PROCESSOR=aarch64 -DCMAKE_C_FLAGS=-Os"
  "$cmake" -S "$work/zlib" -B "$work/zlib-rg35xxh" $sysflags -DCMAKE_C_COMPILER="$cc" -DCMAKE_INSTALL_PREFIX="$image_prefix" -DZLIB_BUILD_SHARED=OFF -DZLIB_BUILD_TESTING=OFF
  "$cmake" --build "$work/zlib-rg35xxh" -j4
  "$cmake" --install "$work/zlib-rg35xxh"
  "$cmake" -S "$work/png" -B "$work/png-rg35xxh" $sysflags -DCMAKE_C_COMPILER="$cc" -DCMAKE_INSTALL_PREFIX="$image_prefix" -DCMAKE_PREFIX_PATH="$image_prefix" -DPNG_SHARED=OFF -DPNG_TESTS=OFF -DPNG_TOOLS=OFF -DPNG_ARM_NEON=off
  "$cmake" --build "$work/png-rg35xxh" -j4
  "$cmake" --install "$work/png-rg35xxh"
  "$cmake" -S "$work/jpeg" -B "$work/jpeg-rg35xxh" $sysflags -DCMAKE_C_COMPILER="$cc" -DCMAKE_INSTALL_PREFIX="$image_prefix" -DENABLE_SHARED=OFF -DWITH_TURBOJPEG=OFF -DWITH_SIMD=OFF -DCMAKE_BUILD_TYPE=MinSizeRel
  "$cmake" --build "$work/jpeg-rg35xxh" --target jpeg-static -j4
  mkdir -p "$image_prefix/include" "$image_prefix/lib"
  cp "$work/jpeg-rg35xxh/libjpeg.a" "$image_prefix/lib/"
  cp "$work/jpeg-rg35xxh/jconfig.h" "$work/jpeg/src/jpeglib.h" "$work/jpeg/src/jmorecfg.h" "$work/jpeg/src/jerror.h" "$image_prefix/include/"
fi

portal_prefix=$deps/portal-tls/prefix
if [ ! -f "$portal_prefix/lib/libwolfssl.a" ]; then
  "$cmake" -S "$work/wolfssl-5.9.4-stable" -B "$work/wolfssl-portal-rg35xxh" -DCMAKE_SYSTEM_NAME=Linux \
      -DCMAKE_SYSTEM_PROCESSOR=aarch64 -DCMAKE_C_COMPILER="$cc" \
      -DCMAKE_INSTALL_PREFIX="$portal_prefix" -DCMAKE_BUILD_TYPE=MinSizeRel \
      -DCMAKE_C_FLAGS="$flags -DSP_INT_BITS=4096 -DHAVE_SERVER_RENEGOTIATION_INFO -DHAVE_EXTENDED_MASTER -DWOLFSSL_HAVE_SP_ECC -DWOLFSSL_SP_SMALL" -DBUILD_SHARED_LIBS=OFF \
      -DBUILD_SP=ON -DBUILD_SP_C=ON -DWOLFSSL_MLKEM=OFF -DWOLFSSL_PQC_HYBRIDS=OFF -DWOLFSSL_EXTRA_PQC_HYBRIDS=OFF -DWOLFSSL_MLDSA=OFF -DWOLFSSL_DILITHIUM=OFF \
      -DWOLFSSL_ALT_CERT_CHAINS=ON -DWOLFSSL_CURL=ON -DWOLFSSL_TLS13=ON \
      -DWOLFSSL_OPENSSLALL=ON -DWOLFSSL_OPENSSLEXTRA=ON -DWOLFSSL_KEYGEN=ON -DWOLFSSL_CERTGEN=ON -DWOLFSSL_CERTEXT=ON -DWOLFSSL_DTLS=OFF -DWOLFSSL_EXAMPLES=OFF -DWOLFSSL_CRYPT_TESTS=OFF
  "$cmake" --build "$work/wolfssl-portal-rg35xxh" -j4
  "$cmake" --install "$work/wolfssl-portal-rg35xxh"
  "$cmake" -DSB_TLS_PREFIX="$portal_prefix" -P "$root/scripts/export-portal-tls.cmake"
  cp "$work/wolfssl-5.9.4-stable/COPYING" "$portal_prefix/PORTAL-TLS-LICENSE"
  { printf '%s\n' 'wolfSSL=5.9.4' 'source=https://github.com/wolfSSL/wolfssl/tree/v5.9.4-stable' 'archive_sha256=82dbbbb89862c1e29cfe25259d9a1c781e9ecc5db72aeb50a535bc2b819ccbc7' 'target=aarch64-musl rg35xxh'; (cd "$portal_prefix" && sha256sum lib/libwolfssl.a); } > "$portal_prefix/portal-tls-manifest.txt"
fi

proxy_prefix=$deps/proxy-tls/prefix
if [ ! -f "$proxy_prefix/lib/libwolfssl.a" ]; then
  "$cmake" -S "$work/wolfssl-5.8.2-stable" -B "$work/wolfssl-proxy-rg35xxh" -DCMAKE_SYSTEM_NAME=Linux \
      -DCMAKE_SYSTEM_PROCESSOR=aarch64 -DCMAKE_C_COMPILER="$cc" \
      -DCMAKE_INSTALL_PREFIX="$proxy_prefix" -DCMAKE_BUILD_TYPE=MinSizeRel \
      -DCMAKE_C_FLAGS="$flags -DWOLFSSL_NO_ASN_STRICT -DSP_INT_BITS=4096 -DWOLFSSL_STATIC_RSA" -DBUILD_SHARED_LIBS=OFF \
      -DWOLFSSL_ALT_CERT_CHAINS=ON -DWOLFSSL_CURL=ON -DWOLFSSL_TLS13=ON \
      -DWOLFSSL_DTLS=OFF -DWOLFSSL_EXAMPLES=OFF -DWOLFSSL_CRYPT_TESTS=OFF
  "$cmake" --build "$work/wolfssl-proxy-rg35xxh" -j4
  "$cmake" --install "$work/wolfssl-proxy-rg35xxh"
  "$cmake" -DSB_TLS_PREFIX="$proxy_prefix" -P "$root/scripts/export-proxy-tls.cmake"
fi

curl_prefix=$deps/curl/prefix
if [ ! -f "$curl_prefix/lib/libcurl.a" ]; then
  cd "$work/curl-8.18.0"
  CC="$cc" CFLAGS="$flags" ./configure --host=aarch64-buildroot-linux-musl \
      --prefix="$curl_prefix" --disable-shared --enable-static \
      --with-wolfssl="$proxy_prefix" --with-zlib="$image_prefix" \
      --disable-ldap --disable-ldaps --disable-rtsp --disable-dict \
      --disable-telnet --disable-tftp --disable-pop3 --disable-imap \
      --disable-smtp --disable-gopher --disable-mqtt \
      --without-libpsl --without-nghttp2 --without-libidn2 \
      --without-zstd --without-brotli --disable-manual --disable-docs > "$work/curl-configure.log"
  make -j4 > "$work/curl-build.log"
  make install > "$work/curl-install.log"
  cd "$root"
fi
echo "rg35xxh static dependencies ready in $deps"
