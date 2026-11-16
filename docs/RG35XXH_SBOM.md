# SBOM — StandaloneBase 0.7.5 rg35xxh package

Original StandaloneBase code: MIT (see LICENSE). Vendored and
linked components keep their own licenses; the texts staged in the
package (`*-LICENSE`, `GPL-*`, notices) are authoritative at release.

## Shipped/linked inventory

| Component | Version/pin | License | Used by |
|---|---|---|---|
| wolfSSL (portal) | 5.9.4-stable | GPL-2.0-or-later | sbwebserver (static) |
| wolfSSL (proxy) | 5.8.2-stable | GPL-2.0-or-later | sbproxy (static) |
| curl (libcurl) | 8.18.0 | curl (MIT-like) | sbproxy (static) |
| zlib | 1.3.2 | zlib | sbwebserver, sbproxy, svgpngrenderer (static) |
| libpng | 1.6.59 | libpng | svgpngrenderer (static) |
| libjpeg-turbo | 3.2.0 | IJG/BSD-3-clause/zlib | svgpngrenderer (static) |
| pupnp/ixml | 22.2.2 @ fac04946 | BSD-3-clause (Intel) | sbupnp (static) |
| SQLite amalgamation | 3.54.1 | Public domain | sbmusic (static) |
| Mongoose | 7.17 | GPL-2.0 (dual commercial) | sbwebserver, sbvpn (source) |
| yxml | blicky snapshot (UPSTREAM.json) | MIT | sbwebserver (source) |
| NanoSVG | 239e102 | zlib | svgpngrenderer (source) |
| stb_image_write | v1.16 @ 2c980bb | MIT/Public-domain | svgpngrenderer (source) |
| uPlot (JS/CSS) | vendored | MIT | web UI assets |
| CA bundle (cacert.pem) | Mozilla snapshot | MPL-2.0 | sbproxy trust store |
| musl libc | 1.1.24 (toolchain) | MIT | all natives (static) |
| gcc runtime | 8.4.0 (toolchain) | GPL-3.0 + runtime exception | all natives |

Combined-work note (unchanged from baby/fab4): binaries linking
wolfSSL/Mongoose are distributed under GPL-2.0 terms with notices
staged in-package; no static linking beyond the already-shipped set
was introduced for rg35xxh.

## Runtime environment (not shipped)

SqueezePlay/Jive 9.0.0 (SqueezeboxGo), PUC Lua 5.1.5, StockOS
Ubuntu 22.04 userspace. Optional: system openvpn 2.5+ for VPN.

## Provenance

Toolchain + dependency pins, archive hashes and build flags are in
`docs/RG35XXH_BUILD.md`; per-build tool/data hashes in the staged
`build-manifest.txt`, `upnp-build-manifest.txt` and
`network-runtime-manifest.txt`; package hash in
`release-verification.json`.
