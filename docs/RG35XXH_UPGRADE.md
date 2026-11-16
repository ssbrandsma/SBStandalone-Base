# Upgrading and repository publication for rg35xxh

## Upgrade behavior (device)

The installer compares versions per `(name, target)`; an entry is an
upgrade only when its version sorts newer than the installed
`build-version`. Reinstalling the same version, upgrading, and
removal all run inside the staged installer transaction
(`InstallerTransaction.lua`): verify-then-commit with journaled
rollback. User data under `$JIVE_HOME_DIR/standalonebase` survives
upgrades. Server bootstrap migration backups (`*.pre-standalonebase`)
are created once and never overwritten.

## Repository protocol (recap)

- SqueezeboxGo queries `jiveapplets` with `target:rg35xxh` first,
  then the temporary `target:baby` fallback, then squeezenetwork.
- `sb_applet_compatible` matches `*`, exact, and `|`-combined
  targets; empty query target still defaults to `baby` (legacy path).
- Newest version wins per applet name; capacity failure yields an
  empty catalog rather than a partial one.
- XML feeds accept `rg35xxh` and all `|` combinations with
  baby/fab4; anything else is skipped with a diagnostic.
- Package URLs carry the file name; SHA-1 in the feed must match the
  downloaded bytes (verified by the stock installer sink).

## Publishing a release (maintainer)

Live publication needs repository credentials; without them, ship
the fixture (INSTALL) and these review artifacts instead. With
access, follow the existing release process:

1. `sh scripts/build-release.sh rg35xxh` (build + package + verify).
2. `python3 packaging/prepare-release.py --version <ver> ...` to
   refresh `config.json`, `extensions*.xml` and `release-<ver>.json`
   (now includes the rg35xxh StandaloneBase artifact; Radio/Qobuz/
   Spotify entries come from their own projects).
3. Review `catalog-review/` output, then deploy with the existing
   remote procedure (timestamped backup, install-then-advertise,
   per-file `.sha1`, rollback trap).
4. Verify from the device: installer shows Standalone Base for the
   true `target:rg35xxh` query; installed `build-target` reads
   `rg35xxh`; `file` on every staged native reports AArch64.

## Baby-fallback removal criteria (SqueezeboxGo repo)

Remove the `target:baby` fallback only when all hold on a stock
device with no fixture configured:

1. `target:rg35xxh` returns the StandaloneBase entry.
2. The downloaded ZIP's `build-target` is `rg35xxh`.
3. No staged native is ARM32 (`file` shows AArch64 for all 8).
4. Install, upgrade (older→newer), reinstall, and removal each
   complete through the unmodified stock installer path.
5. Pure-Lua baby applets the user still needs remain installable
   (they are unaffected; only the Base fallback goes away).

The fallback lives in the SqueezeboxGo repository; change it there,
not here.
