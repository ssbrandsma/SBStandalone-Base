# Known issues — rg35xxh port

## Open (need device facts)

1. **RESOLVED (Stage 1).** StockOS runtime paths confirmed:
   `JIVE_HOME_DIR=/opt/squeezebox-go/config/jive-home`, user
   applets in `userpath/applets/`, settings in `userpath/settings/`.
2. **USB data path unverified** (`has_usb=false`). The USB-C port may
   support storage/OTG; music discovery currently assumes microSD
   only. Enable after a Stage 5/6 storage probe.
3. **VPN partly confirmed.** `/dev/net/tun` exists (10:200) but no
   system `openvpn` binary is installed, and installing one would
   modify StockOS. VPN stays shipped-but-unavailable
   (`VPN_NOT_AVAILABLE`) until an openvpn source is agreed.
4. **CONFIRMED on hardware (2026-11-17): `free()` never runs
   on any Jive-exit path observed.** Menu quit (`os.exit(42)`) and
   direct SIGTERM to Jive (despite a `JIVE_EVENT_QUIT` log line) both
   leave 4 daemon orphans with pidfiles intact; the earlier
   kill-recovery "orderly" result is reinterpreted as launcher
   group-kill, not applet teardown. Mitigated in-package: rg35xxh
   `init()` reaps verified-own orphans before preflight (capability
   `reap_orphans_at_init`, proven with 4 logged victims on
   2026-11-17), so every boot starts like a clean reboot.
   Inter-session orphans remain until the next boot; a launcher-side
   stop hook is still the root-cause fix (proposed, not landed).
   Post-uninstall orphans need an explicit check (no future boot
   reaps them).
5. **RESOLVED (2026-11-17, hardware root cause + fix).** Stock
   `fetchArtwork` routes loopback icon URLs via the retired
   SqueezeNetwork imageproxy (Bug-13937 list lacks 127.x) — this was
   the Spotify/radio on-screen cover gap, proven by failing
   `jive.squeezenetwork.com` fetches in `jive.log`. The patcher now
   targets the bundle SlimServer automatically at startup
   (existence-gated), with uninstall-safe guarded calls. The viewer
   is excluded there: its sandbox has neither `pcall` nor `os` (a
   first `pcall`-based attempt broke Now Playing on-device and was
   reverted the same session); explicit-root viewer patches refuse.
   Companion finding: custom log categories default above
   info/warn, so no `StandaloneBase` line ever reached `jive.log`;
   `init()` now sets its level (same guarded pattern as HttpTrace).
6. **Remote key injection mapping.** The encoder/action fallback path
   is used (no touchscreen); mapping physical buttons to JIVE_KEY
   events needs a Stage 5 check.
7. **RESOLVED (Stage 1).** `/var/run` is root-writable only, but the
   SqueezeboxGo launcher runs Jive as root, so supervised daemons
   can create fence/token markers and the audio-owner directory.

## Accepted limitations

- `sbproxy` reports version 0.7.3 (stale vs package 0.7.5);
  pre-existing, cosmetic, shared with baby/fab4 — not changed.
- RESOLVED (Stage 3): `/tmp` is SD-backed on StockOS, so the
  rg35xxh run dir moved to `/dev/shm/standalonebase` (487M tmpfs,
  verified writable) via `SB_RUN_DIR`, consumed by all daemons;
  fence diagnostics follow. A 60s loaded sample showed no
  daemon-attributable SD writes with RAM-backed logs/state.
- Host regression runs with `SB_WEB_TLS=OFF -DBUILD_SBPROXY=OFF`
  (host lacks OpenSSL/curl dev headers); shipped TLS is covered by
  the qemu wolfSSL/curl probes instead.
- `installer_transaction` CTest needs Python `lupa` (absent here);
  the rg35xxh ELF branch was instead verified directly against all
  8 shipped binaries plus a negative case.
- The full CTest suite was run with UPnP off (default); UPnP
  coverage is the qemu `test_sbupnp_core` pass plus release verify.
