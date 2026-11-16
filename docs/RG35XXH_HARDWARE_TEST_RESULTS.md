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

## Stage 1 — Read-only inspection: NOT RUN

Architecture/runtime, services, filesystem layout, player identity
(`getMachine`, HELO id/model), installer query config, runtime
paths (`JIVE_HOME_DIR`, applet dir, writable config), cpuinfo +
device-tree model text, ALSA/mixer state, `/dev/net/tun`,
frontend unit. Requires: exclusive hardware lock (BLOCKED while
the sibling SqueezeboxGo session holds the device).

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
