# 0.7.5 installer rollback rotation rebuild

Prepared 18 November 2026. This is a local rebuild of the experimental 0.7.5
packages, not a public republish. Installation feeds remain on stable 0.7.3.
The separately observed Baby full reboot issue remains unresolved.

The original transactional installer blocked installation, upgrades and
uninstallation when `.standalone-install` and `.standalone-previous` both
existed. The corrected installer validates completed transaction receipts and
backup file inventories before rotating the older slot. It preserves the
latest rollback, removes only the oldest verified backup, and resumes a
partially completed expiration through `.standalone-retired`. It rejects
unfinished transactions, pending journals, changed backups, symlinks, and
special files. No manual slot cleanup is needed for repeated normal operations
after the corrected code has been loaded by the normal firmware lifecycle.

Existing devices still running the old code can block installation of the fix
itself. Use the independently provided recovery script to archive their older
slot first; this rebuild cannot change code already loaded on those devices.

## Validation

- All 20 installer transaction/adapter host tests pass. Added regression cases
  cover six successive updates, mixed applets, uninstall/reinstall with full
  slots, interrupted expiration, unfinished receipts, corrupt backups, and
  symlinks. Existing commit failure and live executable inode checks still pass.
- Rebuilt Baby and Fab4 packages with the existing verified native binaries.
  ZIP integrity, source matching, inventory/dependency closure, target/version
  compatibility, executable permissions, static ARM ABI and QEMU UPnP core
  checks pass for both targets.
- Compared unpacked contents against the previous candidates: only
  `InstallerTransaction.lua` changed. No native binary was replaced or rebuilt.
- No Radio installation, restart, public artifact replacement or feed change
  was performed for this rebuild. Physical firmware acceptance remains pending.

## Local artifacts

Packages and per-target XML/manifest files are in
`.local/release075/rollback-fix/`. `release-verification.json` and
`rebuild-proof.json` record the package checks and hashes.

| Target | ZIP | Installer SHA-1 |
| --- | --- | --- |
| Baby | StandaloneBase-0.7.5-baby.zip | a8b0ebe31e1044c6f4f6562e9fd41942ca99c1fc |
| Fab4 | StandaloneBase-0.7.5-fab4.zip | c664a081a36e93367a3f3732d51bb9276bbc736b |

These same-version candidates have different hashes from the withdrawn public
0.7.5 files. The historical release manifest and public artifact bytes remain
unchanged; their hashes must not be used for these local rebuilds.
