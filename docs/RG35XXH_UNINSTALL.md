# Uninstalling Standalone Base on the RG35XX H

## Standard removal

Remove Standalone Base through the Jive Applet Installer (or the
applet manager). Removal:

1. Stops the supervised daemons (proxy, base, webserver, VPN, UPnP)
   via the same `free()` path as Jive exit — no orphaned processes.
2. Deletes the staged applet directory, including all AArch64 natives.
3. Leaves `$JIVE_HOME_DIR/standalonebase` (config, stations, tokens)
   in place so a reinstall keeps working settings.

## Full cleanup (explicit)

To remove user data as well, delete with the same user that runs
SqueezeboxGo:

```sh
rm -rf "$JIVE_HOME_DIR/standalonebase"
```

Also remove any `.pre-standalonebase` settings backups under
`$JIVE_HOME_DIR/settings` only if the bootstrap server migration
should be forgotten; otherwise leave them (they document the
pre-install server selection).

## Guarantees

- No StockOS system files, games, ROMs, saves, frontend settings,
  bootloader, kernel or shared libraries are modified at any point,
  so there is nothing to restore outside the two directories above.
- A failed install or upgrade rolls the applet directory back to the
  previous committed tree (installer transaction journal) and never
  leaves a half-written applet behind.
