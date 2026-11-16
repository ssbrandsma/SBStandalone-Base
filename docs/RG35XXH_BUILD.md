# Reproducible rg35xxh build

All rg35xxh natives are static musl AArch64 binaries: no ELF
interpreter, no shared dependencies, no glibc symbols at all, so the
StockOS glibc 2.35 ceiling is met by construction. Never ship
Ubuntu 24.04-built dynamically linked binaries for this target.

## Quick start (Linux x86_64 host)

```sh
sh scripts/fetch-rg35xxh-toolchain.sh   # pinned toolchain + CMake
sh scripts/build-rg35xxh.sh             # deps (if missing) + all daemons
sh packaging/build-package.sh rg35xxh   # StandaloneBase-<ver>-rg35xxh.zip
python3 scripts/verify-release.py . build-package/<ver> rg35xxh
```

Or the single release flow: `sh scripts/build-release.sh rg35xxh`
(review artifacts only; never publishes).

## Pinned inputs

| Input | Pin | Integrity |
|---|---|---|
| Bootlin `aarch64--musl--stable-2020.02-2` (gcc 8.4.0, musl 1.1.24) | `0798b1b1…45375d` sha256 | Bootlin `.sha256` file |
| CMake 3.31.8 linux-x86_64 | `630615d8…6909d0` sha256 | Kitware SHA-256 list |
| zlib v1.3.2 | `da607da7…a498` git | tag + commit assert |
| libpng v1.6.59 | `cd952f49…e580` git | tag + commit assert |
| libjpeg-turbo 3.2.0 | `c85e6b90…344` git | tag + commit assert |
| wolfSSL 5.9.4-stable (portal) | `82dbbbb8…9ccbc7` zip sha256 | existing repo pin |
| wolfSSL 5.8.2-stable (proxy) | `6697ed13…ba1a02` zip sha256 | recorded + version.h assert |
| curl 8.18.0 | `e9274a5f…cc0cf88f` tarball sha256 | curl.se + GitHub release digest match |
| pupnp | `fac04946…f700` git | existing repo pin (FetchContent) |

Same vintage (2020.02) as the project's ARM SDK: minimal syscall
surface for the 4.9 kernel.

## Flags and layout

- `-Os -march=armv8-a+crc -mtune=cortex-a53 -ffunction-sections
  -fdata-sections -DSB_TARGET_RG35XXH=1 -static -Wl,--gc-sections`
- `build-arm/rg35xxh/`: sbbase, sbwebserver, sbproxy, sbvpn,
  svgpngrenderer (+ `build-manifest.txt` with tool/data hashes).
- `build-arm/rg35xxh/music{,-session}/`: sbmusic archives,
  sbbase_music, sbwebserver_music, sbmusic-session,
  sbmusic-metadata-helper.
- `build-upnp/rg35xxh/`: sbupnp (+ pupnp manifest + notices).
- `build-rg35xxh-deps/`: image, portal-tls, proxy-tls, curl prefixes.

## Gates

- `scripts/verify-rg35xxh.sh`: ELF64, AArch64, static, no undefined
  symbols, no System V IPC references (`sem*`, `shm*`, `msg*`).
- `scripts/test-proxy-tls-rg35xxh.sh`: wolfSSL/curl probes under
  qemu-aarch64 against loopback TLS (RSA-2048/4096, TLS 1.2/1.3,
  GCM-only cipher policy).
- `scripts/test-rg35xxh-services.sh`: proxy/webserver/sbbase smoke
  under qemu-aarch64 (loopback only; needs ports 9000/3483 free).
- `tests/comet/test_catalog_targets.py`: `target:rg35xxh` discovery
  through the real Comet API (host or qemu sbbase).

## Host regression build (reuses repo suite)

```sh
./build-toolchains/cmake-3.31.8-linux-x86_64/bin/cmake -S . -B build-host \
  -DSB_WEB_TLS=OFF -DBUILD_SBPROXY=OFF
./build-toolchains/cmake-3.31.8-linux-x86_64/bin/cmake --build build-host -j"$(nproc)"
(cd build-host && ../build-toolchains/cmake-3.31.8-linux-x86_64/bin/ctest --output-on-failure)
```

TLS/proxy are disabled only because this host lacks OpenSSL/curl
dev headers; the shipped static TLS stack is covered by the
qemu probes above. Requires lua5.1, python3, qemu-aarch64.
