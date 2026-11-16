# Hardware test results — rg35xxh

Grading: PASS / FAIL / NOT RUN / BLOCKED / NOT APPLICABLE, with
observed evidence. Nothing below is claimed from host tests alone.

## Host evidence (observed, this checkout)

- `lua5.1` platform + network-profile suites: PASS (includes new
  rg35xxh identity/capability/path/admission cases).
- Static AArch64 builds (8 natives + helpers): PASS, zero warnings
  in first-party code; `verify-rg35xxh.sh`: ELF64/AArch64/static,
  no undefined symbols, no System V IPC references.
- qemu-aarch64 execution: sbbase `--version`/`--self-test`,
  sbvpn/sbproxy `--version`, svgpngrenderer SVG→PNG render,
  sbupnp `--version` + `test_sbupnp_core`: PASS.
- TLS probes (loopback, qemu): RSA-2048/4096 × TLS 1.2/1.3,
  GCM-accept/CBC-reject policy: PASS.
- `target:rg35xxh` discovery via real Comet API against the release
  fixture: exact 0.7.5 selection, newest-wins, no baby leak: PASS.
- Release package audit: 86 members, 8× ELF64/EM_AARCH64, no
  ARMv5/`.ko`/UBI/TinySC/storage members, no symlinks,
  `build-target=rg35xxh`: PASS (`verify-release.py` exit 0).
- XML repository `rg35xxh` + `baby|rg35xxh` acceptance via real
  sbwebserver API: PASS.
- Host CTest regression: see suite result (recorded at release).

## Stage 1 — Read-only inspection: PASS (2026-11-16, SSH read-only)

No Jive/SqueezeboxGo/input processes running; stock frontend
`dmenu.bin` active; no shared hardware lock present. Observed:

- Kernel `4.9.170`, `aarch64`; Ubuntu 22.04, glibc 2.35; 973 MiB
  RAM (784 available); root `/dev/mmcblk0p5` 6.9G/65%.
- cpuinfo: `CPU architecture: 8`, `CPU part: 0xd03` (Cortex-A53),
  `crc32` in features; no `Hardware`/`model name` lines.
- Device tree: model `sun50iw9`, compatible `allwinner,h616` +
  `arm,sun50iw9p1` (no board string; Jive machine stays primary).
- `shmget`/`semget` → `ENOSYS` (live ctypes probe); clock correct
  (2026-11-16 UTC, no 2022 skew); wlan0 `192.168.1.117`.
- ALSA cards 0 audiocodec / 1 ahubdam / 2 ahubhdmi, device free;
  `/dev/fb0` virtual 1280x1024; inputs `axp2202-pek`,
  `ANBERNIC-keys`, `dierct-keys-polled`.
- SqueezeboxGo 0.2.3 at `/opt/squeezebox-go`; identity patch
  present (`machine="rg35xxh"`, matching `setDeviceType`, installer
  `target:rg35xxh` with `baby` fallback on empty results).
- `JIVE_HOME_DIR=/opt/squeezebox-go/config/jive-home`; user applets
  in `userpath/applets/` (empty), settings in `userpath/settings/`;
  no StandaloneBase installed; launcher runs Jive as root with
  exit-42 frontend return and `NO_FRONTEND_STOP` opt-out.
- `/dev/net/tun` present, no system `openvpn`; `/run`+`/var/run`
  root-only, `/dev/shm` (487M tmpfs) and `/tmp` writable.
- `muse` has nopass sudo and audio/video/input groups.

Led to two host fixes (committed): device-tree backstop now keys
on `sun50iw9` with injectable model text; rg35xxh path defaults
use the observed `userpath/` layout.

## Stage 2 — Isolated deployment: NOT RUN

Upload ARM64 set to an isolated dir; loading, libraries,
permissions, per-service bounded-log runs.

## Stage 3 — Functional service integration: NOT RUN

Lifecycle start, web UI + pairing, HTTPS proxy, Now Playing,
local APIs, artwork, persistence, SysV-absence (strace spot
check for ENOSYS on IPC calls), write-volume sampling.

## Stage 4 — Real Applet Installer: NOT RUN

Fixture repo discovery, `target:rg35xxh` install via stock
installer, correct selection, daemon start, registration,
upgrade behavior.

## Stage 5 — SqueezeboxGo integration: NOT RUN

UI integration, identity, offline standalone operation,
networking/control APIs, source coordination, `audio-owner`
arbitration with Radio/Spotify backends, clean exit to StockOS.

## Stage 6 — Regression and resilience: NOT RUN

Reboot persistence, crash recovery, launch/exit cycles, orphan
check, RAM/SD budgets, stock gaming intact.
