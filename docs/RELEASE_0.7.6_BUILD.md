# Standalone Base 0.7.6 — merged build

Built locally on 23 November 2026. No device or public server deployment was
performed for this release build.

## Merge

Pulled `origin/master` from `8a29c5c` to
`f7c7a1ca8aef5af9c267c8d94ca4b6492786a2f7` (fast-forward), then restored and
merged the complete pre-existing working tree. The recovery snapshot remains
in stash `773356b0759deeb0f3e6133ddebafe4f25d931e5`.

Resolved conflicts in `CMakeLists.txt`, `InstallerTransaction.lua`,
`StandaloneBaseApplet.lua`, `packaging/build-package.sh`, `deploy_dist.py` and
`verify-release.py`. Retained upstream RG35XX H paths, capabilities, ELF64
validation and network support alongside the local installer rollback repair,
PID recovery, crash archive, artwork/firmware management and web terminal.

Additional integration corrections:

- Top-level release build, package and verification `all` now include all three
  hardware targets. PowerShell packaging also accepts `rg35xxh`.
- RG35XX H builds/ships the correctly compiled terminal helper; the music
  builder uses its selected compiler triple for stripping it.
- RG35XX H ordinary webserver links shared crash-archive code. Its applet meta
  skips the SqueezeOS crash-uploader hook, since no UBI/storage helper is shipped.
- Native/software/catalog versions are 0.7.6. Local Base catalog entries include
  all three targets with SHA-1 values calculated from the final ZIPs; generated
  review catalogs are local only. Other applet entries are preserved.
- RG35XX H smoke tests disable catalog synchronization and use the current
  version rather than a fixed 0.7.5 fixture.

## Artifacts

See `build-package/0.7.6/`:

| Target | Architecture | ZIP bytes | Members |
| --- | --- | ---: | ---: |
| Baby / Radio | static musl ARMv5TE, soft float | 3,508,385 | 104 |
| Fab4 / Touch | static musl ARMv6, soft float | 3,404,578 | 102 |
| RG35XX H | static musl AArch64 / Cortex-A53 | 3,517,730 | 97 |

Each target has a ZIP, matching extension XML and manifest. The combined
`release-verification.json` records exact SHA-256 values. `catalog-review/`
contains matching local config/extensions review files; no URLs were published.

All include the appropriate ordinary and network-music daemons, disabled
terminal defaults, local xterm assets and required notices. The handheld excludes
SqueezeOS-only TinySC/UBI/storage binaries; the Baby alone includes its authorized
UBI module and image. Release verification checks CPU/ELF class, static linkage,
file modes, source/member identity, dependency notices, version consistency,
checksums, test-hook exclusion and the UPnP core under the matching QEMU CPU.

## Validation

- Complete merged host build succeeds with HTTPS, UPnP, music and sibling
  firmware-adapter tests enabled.
- 168 CTest cases exercised in a private network namespace: 167 passed on the
  full run. One VPN test failed only its final exact-text controller binding
  assertion (`vpn:window.vpnPage` versus formatted `vpn: window.vpnPage`). The
  assertion now permits whitespace while requiring the same binding, and the
  full VPN case passes its targeted rerun. All 168 cases therefore pass across
  the full run and rerun; this is not represented as one clean full run.
- The UPnP/VPN interface test passes in the isolated namespace rather than
  skipping. Both terminal suites pass; the ordinary suite intentionally skips
  its duplicate music-only subcase, which the music suite executes.
- Chrome passes actual HTTPS/WSS and System navigation using the Baby MD5/0644
  synthetic account profile: root authentication, wrong-password rejection,
  password clearing, top/vi, paste, resize, disablement and cleanup.
- RG35XX H QEMU service smoke passes proxy health/artwork routing, web UI/auth
  protection, HTTP terminal rejection and Base Now Playing.
- RG35XX H TLS probes pass RSA-2048/4096, TLS 1.2/1.3, legacy RSA/AES-GCM-only
  compatibility and diagnostic redaction.

Logs/results are retained in `.local/release076/`; portable verification evidence
is in `docs/release-0.7.6-evidence/`. Compiler warnings inherited from existing
third-party/legacy code remain visible in build logs; no warning-free claim is
made for the entire project.

## Limits and reproduction

0.7.6 has not been installed or accepted on hardware. The user confirmed the
previous Baby 0.7.5 root-login fix works; this build preserves that source.
Terminal authentication retains the SqueezeOS account-policy gate. RG35XX H's
StockOS account policy has not been validated for terminal use; unsupported
profiles fail closed, and terminal/root/remote access remain disabled by default.
Root webserver privilege and legacy-kernel detached-process limitations remain
as documented in the terminal review.

Use a Linux checkout with the documented pinned toolchains/dependencies:

```sh
sh scripts/fetch-rg35xxh-toolchain.sh
sh scripts/build-release.sh all
python3 scripts/verify-release.py . build-package/0.7.6 all
```

The actual Windows/WSL build used a frozen LF-normalized source snapshot at
`/tmp/sb-release076-source`, matching the working source, and reused the verified
Baby/Fab4 dependency prefixes. RG35XX H dependencies were built from pinned
inputs. No device credentials, pairing state or VPN profiles are packaged.
