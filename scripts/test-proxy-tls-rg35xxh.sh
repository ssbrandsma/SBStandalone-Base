#!/bin/sh
# Deterministic rg35xxh TLS tests: host loopback servers, qemu-aarch64 probe.
set -eu
root=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)
toolchain=${SB_RG35XXH_TOOLCHAIN_DIR:-$root/build-toolchains}/aarch64--musl--stable-2020.02-2
deps=${SB_RG35XXH_DEPS:-$root/build-rg35xxh-deps}
curl_prefix=$deps/curl/prefix
wolf_prefix=$deps/proxy-tls/prefix
image_prefix=$deps/image/prefix
cc="$toolchain/bin/aarch64-buildroot-linux-musl-gcc"
out=$deps/proxy-tls/tests
test "$(tr -d '\r\n' < "$wolf_prefix/sbproxy-rsa-capacity")" = 4096
test "$(tr -d '\r\n' < "$wolf_prefix/sbproxy-static-rsa")" = aes-gcm-v1
mkdir -p "$out"
flags='-static -Os -march=armv8-a+crc -mtune=cortex-a53 -pthread'
for name in probe diagnostics; do
    if [ "$name" = probe ]; then
        source="$root/tools/sbproxy_tls_probe.c"
    else
        source="$root/tests/tls/test_tls_diagnostics.c"
    fi
    "$cc" $flags -I"$wolf_prefix/include" -I"$curl_prefix/include" "$source" \
        "$curl_prefix/lib/libcurl.a" "$wolf_prefix/lib/libwolfssl.a" "$image_prefix/lib/libz.a" -o "$out/$name"
done
qemu-aarch64 "$out/diagnostics"
SB_QEMU=qemu-aarch64 python3 "$root/tests/tls/test_rsa_capacity.py" "$out/probe"
SB_QEMU=qemu-aarch64 python3 "$root/tests/tls/test_legacy_rsa.py" "$out/probe"
