# Known issues — rg35xxh port

## Open (need device facts)

1. **StockOS runtime paths unconfirmed.** `JIVE_HOME_DIR`-derived
   defaults and the user applet directory layout are taken from the
   SqueezeboxGo launcher scripts, not yet observed on a running
   device. Stage 1 must confirm them; `SB_*` overrides exist as a
   backstop.
2. **USB data path unverified** (`has_usb=false`). The USB-C port may
   support storage/OTG; music discovery currently assumes microSD
   only. Enable after a Stage 5/6 storage probe.
3. **VPN availability unknown.** `sbvpn` is shipped and runs, but
   `/dev/net/tun`, a system openvpn 2.5+, and CAP_NET_ADMIN on
   StockOS are unconfirmed. If absent, VPN reports
   `VPN_NOT_AVAILABLE` cleanly; tested logic, untested environment.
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
7. **`/var/run` writability.** Fence/token markers assume a writable
   `/var/run/standalonebase`. If the app user lacks permission,
   markers fail (loudly, non-fatally); resolution is a
   launcher-created directory or `SB_VAR_DIR`-style override.

## Accepted limitations

- `sbproxy` reports version 0.7.3 (stale vs package 0.7.5);
  pre-existing, cosmetic, shared with baby/fab4 — not changed.
- Ephemeral state stays in `/tmp/standalonebase` until a RAM-backed
  dir's writability is proven on device; then move pidfiles, logs,
  sockets and short-lived caches (SD endurance).
- Host regression runs with `SB_WEB_TLS=OFF -DBUILD_SBPROXY=OFF`
  (host lacks OpenSSL/curl dev headers); shipped TLS is covered by
  the qemu wolfSSL/curl probes instead.
- `installer_transaction` CTest needs Python `lupa` (absent here);
  the rg35xxh ELF branch was instead verified directly against all
  8 shipped binaries plus a negative case.
- The full CTest suite was run with UPnP off (default); UPnP
  coverage is the qemu `test_sbupnp_core` pass plus release verify.
