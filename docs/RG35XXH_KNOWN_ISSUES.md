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
4. **`free()`-on-exit guarantee.** Shutdown relies on Jive calling
   the applet's `free()` when SqueezeboxGo exits. Confirm on device;
   if it doesn't, propose (don't land) a launcher-side stop hook.
5. **Artwork patch targets.** The SlimServer/ImageViewer patch
   applies only to SqueezeOS firmware paths and safely no-ops
   elsewhere. If SqueezeboxGo's Lua carries the legacy imageproxy
   pattern at bundle paths, invoke the script with explicit paths.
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
