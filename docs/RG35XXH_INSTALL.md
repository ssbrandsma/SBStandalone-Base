# Installing Standalone Base on the RG35XX H

Target state (once published): open SqueezeboxGo from the StockOS App
Center, open the Jive Applet Installer, install Standalone Base for
`rg35xxh`, let services initialize, use standalone playback without an
external LMS. Updates arrive through the same installer.

## Requirements

- SqueezeboxGo with `System:getMachine() == "rg35xxh"` and the
  `target:rg35xxh` installer query.
- A repository serving a `StandaloneBase` entry with `target=rg35xxh`
  (see UPGRADE for publication; local testing uses the fixture below).
- Wi-Fi for streams/radio; no LMS server and no internet needed for
  local/offline functions after install.

## Standard install

1. Start SqueezeboxGo.
2. Open the native Jive Applet Installer.
3. Install Standalone Base (the `rg35xxh` package is selected
   automatically; it contains only AArch64 natives).
4. Wait for proxy/base/web services to start (Standalone Base menu
   shows them Running).
5. Remove the temporary `baby` fallback only after confirming the
   `rg35xxh` entry is discovered (see fallback criteria in UPGRADE).

## Local fixture install (pre-publication testing)

On a host reachable by the handheld:

```sh
python3 packaging/prepare-rg35xxh-fixture.py . build-package/<ver> \
  --base-url http://<host>:8000 --output fixture-repo
python3 -m http.server 8000 -d fixture-repo
```

Point the installer's repository at
`http://<host>:8000/extensions-rg35xxh.xml` and install normally.
The transaction verifies the staged tree (receipt journal, Lua
compile, ELF64/AArch64 static checks per binary, compat contract)
before committing; failures roll back without touching Jive.

## After install

- Persistent state lives under `$JIVE_HOME_DIR/standalonebase`
  (config, stations, tokens); nothing is written outside the applet
  and Jive home directories.
- The management web UI is loopback-only by default; pair a browser
  via Standalone Base > Web Access (PIN, 120 s expiry).
- Exiting SqueezeboxGo stops all Standalone services; StockOS games,
  ROMs and saves are untouched. No reboot, bootloader, kernel or
  frontend changes are ever made.
