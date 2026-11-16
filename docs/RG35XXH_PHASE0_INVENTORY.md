# RG35XX H Port — Phase 0: Inventory, Compatibility Matrix, Plan

Status: accepted. Baseline: VERSION 0.7.5, single source tree, per-target
static ARM binaries + ZIPs (`baby`, `fab4`). No `rg35xxh` support exists
in-tree (verified: zero first-party matches for `rg35xxh`).

Source: host inspection of every file cited below (Nov 2026) plus a
5-surface agent sweep whose per-file claims were spot-verified inline.
Uncited bodies are listed as residual risk, not as assumed facts.

## 1. Repository inventory

### Jive applet (pure Lua 5.1, `applet/`, 41 files + `strings.txt`)

| Area | Owner files |
|---|---|
| Meta-applet, registration, home menu | `StandaloneBaseMeta.lua` |
| Service supervisor (proxy/base/web/vpn/upnp), menus, `free()` shutdown | `StandaloneBaseApplet.lua` |
| Board identity (`/proc/cpuinfo` Hardware) | `Platform.lua` |
| Network-playback admission (board+firmware pins) | `NetworkProfile.lua` |
| Stock-installer adapter + staged transactions | `InstallerCompat.lua`, `InstallerTransaction.lua` |
| Server bootstrap migration (UUID/127.0.0.1) | `ServerMigration.lua` |
| Artwork routing/render URL | `Artwork.lua`, `ImageRender.lua`, `ArtworkUrlNormalizer.lua` |
| Remote control bridge, NTP time sync, VPN UI | `RemoteBridge.lua`, `TimeSync.lua`, `Vpn.lua` |
| Audio ownership chain + fences | `Ownership*.lua`, `PlaybackFence*.lua`, `Music*.lua` |
| Baby-only storage/firmware UX | `StorageManager.lua`, `ExtendedStorageState.lua`, `FirmwareUpdates.lua` |

Hardcoded SqueezeOS paths: `ROOT=/usr/share/jive/applets/StandaloneBase`,
`RUN=/tmp/standalonebase`, `CONFIG=/mnt/storage/standalonebase/config.json`,
settings `/etc/squeezeplay/userpath/settings`, `build-target` marker.

### Native daemons (C, pthreads; `native/`)

| Binary | Sources | Deps |
|---|---|---|
| `sbbase` (loopback LMS: SlimProto/CometD/HTTP, catalog, Now Playing) | `native/sbbase/src/*.c` + `sblifecycle/tinysc.c`, `native/common/*` | libc, pthread |
| `sbwebserver` (management UI + APIs) | `native/sbwebserver/src/*.c`, vendored `mongoose.c`, `yxml.c` | wolfSSL 5.9.4, zlib (static) |
| `sbproxy` (HTTPS/artwork/HLS proxy) | `native/sbproxy/*.c`, `cacert.pem` | libcurl + wolfSSL 5.8.2 (static) |
| `sbvpn` (VPN manager, AF_UNIX RPC) | `native/sbvpn/*.c` | openvpn 2.5+ at runtime, `/dev/net/tun` |
| `sbupnp` 0.3.1 (optional MediaServer discovery) | `native/sbupnp/src/*.c` | pupnp 22.2.2 (pinned, static) |
| `sb-storage-helper/updater` | `native/sbstorage/` | UBI sysfs/proc |
| `svgpngrenderer` (sandboxed SVG→PNG CLI) | `native/svgpngrenderer/` + NanoSVG/stb | libpng, libjpeg-turbo, zlib (static) |
| `sb-tinysc-control`, `sb-maintenance-helper` | `native/sblifecycle/`, `native/sbmaintenance/` | `/proc`, SysV sem snapshot (maintenance only) |
| `sbmusic-*` (library/scanner/metadata/storage) | `native/sbmusic/` | SQLite 3.54.1 amalgamation (vendored) |

Kernel modules: `sbdiag` (load/unload probe, no runtime role),
`sbubifs` (Baby-only authorized `.ko` + UBI images in `artifacts/`).
Production is static-only ARM32 EABI5 soft-float; zero `.so` shipped.

### Build / packaging / repo / tests

- Host: root `CMakeLists.txt` (`SB_TARGET` host|baby|fab4) + CTest.
- ARM release: `scripts/build-arm.sh` + `build-{vpn,lifecycle,maintenance,
  music,upnp,image}-arm.sh` (direct-cc, Bootlin armv5 musl SDK from
  sibling SBHttpsProxy — **absent on this host**), `verify-arm.sh`
  (EABI5, v5TE/v6, static, no INTERP/NEEDED).
- Packaging: `packaging/build-package.sh` → flat
  `StandaloneBase-<ver>-<target>.zip` + `build-target`/`build-version`;
  `target-metadata.py` (ELF+exec-bit asserts, `.xml`/`.manifest.json`);
  `stage-upnp.sh` (`network-music.compat.json`, `target==board`).
- Repo protocol: `config.json` catalog + Logitech `extensions.xml`;
  device query `jiveapplets` with `target:`/`version:` params
  (`native/sbbase/src/main.c` `catalog_response`, empty target→`baby`,
  newest-wins, capacity failure→empty); XML target allowlist in
  `repository_xml.c` (`*`|baby|fab4|combos); conflict marking in
  `repository_sources.c` (`same_identity` baby||fab4).
- Tests: `tests/` (~155 CTest incl. Lua 5.1, shell, python, node;
  `test_platform.lua`, `test_network_profile.lua`, catalog target tests,
  release/deployment, hardware-gated scripts). No CI config; releases
  qualified manually.

### Reference project (read-only sibling `SqueezeboxRG35XXH`)

- ADR-0005: machine `rg35xxh`, SlimProto id 9 / model `rg35xxh`,
  query `target:rg35xxh` → `target:baby` fallback → SN.
- `stock/bundle/rg35xxh-identity.patch`, `jive-env.sh`
  (`/dev/fb0`, `hw:CARD=audiocodec`, `JIVE_HOME_DIR=$BUNDLE_ROOT/state/jive-home`),
  `run-jive.sh` (exit-42 return-to-frontend).
- `audio/arbiter/DESIGN.md`: `audio-owner` flock arbiter,
  `/run/squeezebox-audio/{mutex,owner}`, reap-on-stale, event lines.
- `standalone/BACKEND_PLAN.md`, `ui/input/rg35xxh-stock.map`,
  `audio/alsa/`, `docs/EXTERNAL-SOURCES.md` (pins).

## 2. Platform compatibility matrix

Legend: OK portable · ADAPT small port · REWORK substantial · N/A not
applicable · BLOCKED needs device proof.

| Component | baby/fab4 | rg35xxh verdict | Notes |
|---|---|---|---|
| Applet Lua (supervisor, menus, migration) | base | ADAPT | Machine-aware `Platform.detect` + capability table + path resolution; skip TinySC/Extended-Storage/FirmwareUpdates on rg35xxh |
| `sbbase` (server/protocol/Now Playing) | base | ADAPT | Rebuild AArch64; player model `rg35xxh`; HELLO map; catalog already generic via `sb_applet_compatible` |
| `sbwebserver` (UI + APIs) | base | ADAPT | Rebuild; `REMOTE_PLATFORM`, fb auto→`fb0`, touch stays encoder-only (no touchscreen); repo target allowlist + identity |
| `sbproxy` + HLS + TLS | base | ADAPT | Rebuild AArch64 static (libcurl/wolfSSL); clock-skew behavior already defensive — verify |
| `svgpngrenderer` | base | ADAPT | Rebuild; sandbox rlimits portable |
| `sbmusic` core (SQLite/scanner/metadata) | base | ADAPT | Rebuild; generalize fab4-only removable-storage gate to capability; mmap stays off |
| Auth/PIN, portal, logs, monitor, backup | base | OK/ADAPT | Portable; backup allowlist is SqueezeOS settings — scope to rg35xxh settings dir |
| `sbupnp` / network music | base | ADAPT | Rebuild; admit rg35xxh profile (decoder/ownership probes stay mandatory) |
| `sbvpn` | base | ADAPT/BLOCKED | Board detect + rebuild; needs `/dev/net/tun`+openvpn+CAP_NET_ADMIN proof on StockOS, else clean `VPN_NOT_AVAILABLE` |
| `sbstorage`, `sbubifs`, UBI images, `sbdata` boot | base | N/A | Baby-only; excluded from rg35xxh package |
| `sb-tinysc-control`, TinySC arbitration | base | N/A | No TinySC on RG35XX H; port-conflict preflight stays as generic check |
| `sb-maintenance-helper` (SysV sem snapshot) | base | N/A/ADAPT | Only SysV IPC user; excluded from rg35xxh runtime set (no SqueezeOS watchdog/UI semaphores to snapshot) |
| `sbdiag` kernel module | probe | N/A | 2.6.26 probe; not shipped for rg35xxh |
| Firmware upload/recovery (UBI/cramfs) | base | N/A | Baby-only; rg35xxh must refuse with clear error, never write firmware areas |
| Remote framebuffer/input injection | base | ADAPT | fb0 path OK; key injection via rg35xxh evdev map needs device proof |
| Audio ownership | SqueezeOS impl | REWORK (integrate) | Adopt sibling `audio-owner` arbiter; no second lock; backends open ALSA only while holding claim |
| Lifecycle (dedicated device → app) | base | ADAPT | `free()` already stops all services; verify Jive calls it on SqueezeboxGo exit; no orphans; exit-42 preserved |
| Packaging/repo (`target:`/XML/config) | base | ADAPT | Add `rg35xxh` target end-to-end; fixture repo + discovery tests |
| Docs/release/SBOM | base | ADAPT | RG35XXH doc set + provenance + checksums |

Kernel/facility audit: no `shmget/shmat/msgget` anywhere; SysV limited
to `sbmaintenance` `semget/semctl(1234)` snapshot (excluded on rg35xxh).
Remaining kernel surface is `/proc`, `/sys`, `/dev` reads, AF_UNIX +
`SCM_RIGHTS`, epoll/poll, framebuffer ioctl/mmap — all available on 4.9.
SQLite mmap explicitly disabled. Storage writes must move to RAM-backed
`/run` for ephemeral state (1 GiB RAM / SD endurance).

## 3. Implementation plan

- **Phase 1 — Platform registration + tests.** Central capability design
  in `Platform.lua` (`detect` machine-aware, `capabilities()`, path
  resolution with env overrides, SqueezeOS defaults unchanged);
  `StandaloneBaseApplet`/`NetworkProfile`/`InstallerTransaction` admit
  `rg35xxh` via capabilities; native `SB_TARGET_RG35XXH` + player model
  + repo target/identity + fb source; extend `test_platform.lua`,
  network-profile, catalog-target tests. baby/fab4 behavior unchanged.
- **Phase 2 — Native AArch64.** Pinned Bootlin `aarch64` musl toolchain
  (static-only, zero glibc dependency → glibc-2.35 ceiling moot);
  `scripts/build-rg35xxh.sh` + `verify-rg35xxh.sh` (Machine AArch64,
  static, no SysV in required paths); qemu-aarch64 self-tests; TLS/image
  static deps rebuilt for AArch64; provenance + hashes documented.
- **Phase 3 — Packaging + discovery.** `build-package.sh` `rg35xxh`
  branch (no `.ko`/UBI/TinySC artifacts), metadata, `config.json` +
  `extensions.xml` entries, fixture repo + `target:rg35xxh` discovery/
  selection/upgrade tests, fallback-removal criteria.
- **Phase 4 — Functional integration.** RUN/CONFIG path wiring,
  `audio-owner` adoption, lifecycle/exit verification plan, web/proxy/NP/
  artwork/radio/storage integration tests, RAM/SD budgets.
- **Phase 5 — Device validation (gated).** Exclusive lock with sibling
  session → Stages 1–6, evidence-graded PASS/FAIL/NOT RUN/BLOCKED/N/A.
- **Phase 6 — Release.** Docs, SBOM/licenses, checksums, manifest,
  regression (155 CTest + Lua), upgrade/uninstall paths.

## 4. Dependency / blocker matrix

| # | Item | Owner | Status |
|---|---|---|---|
| 1 | Bootlin aarch64-musl toolchain download + pin | this repo | OPEN (network OK) |
| 2 | StockOS runtime paths (`JIVE_HOME_DIR`, user applet dir, writable config) | device probe Stage 1 | OPEN |
| 3 | `/proc/device-tree/model`, cpuinfo text on H700 | device probe Stage 1 | OPEN (design uses `System:getMachine()` primary, cpuinfo secondary) |
| 4 | `audio-owner` path/interface in SqueezeboxGo release | sibling repo | Interface known; adoption planned, no sibling change needed |
| 5 | `free()`-on-exit guarantee in SqueezeboxGo | sibling repo | Verify; else provide patch proposal (no direct edit) |
| 6 | `/dev/net/tun` + openvpn + CAP_NET_ADMIN on StockOS | device probe | OPEN → VPN may ship as clean unavailable |
| 7 | Hardware lock vs active SqueezeboxGo session | sibling session/user | Protocol required before any SSH |
| 8 | cmake + host test run (cmake missing on host) | host | OPEN (`apt install cmake`; Lua tests run directly meanwhile) |
| 9 | ARM32 Bootlin SDK absent (baby/fab4 rebuilds) | host | Known gap; rg35xxh toolchain independent; no baby/fab4 rebuild claimed |
| 10 | Live repo publication credentials | owner | Fixture + instructions prepared; no live claim without access |

## 5. Acceptance mapping

Criteria 1,4,5,6 ← Phase 1+3. 2,3 ← Phase 2 (+ABI/SysV tests).
7,8,9,10,11,12,15 ← Phase 4+5. 13,14 ← host suite + regression.
16 ← Phase 6 docs. Partial verification is labeled BLOCKED/NOT RUN,
never production-ready.
