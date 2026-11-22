# Standalone Base on the Anbernic RG35XX H — Platform

Target name: `rg35xxh`. First-class platform alongside `baby` (Radio)
and `fab4` (Touch): same applet, same services, same APIs, AArch64
native binaries, StockOS-aware paths.

## Identity contract

- `System:getMachine() == "rg35xxh"` (authoritative; ADR-0005 in the
  SqueezeboxGo project).
- SlimProto: device id 9, model `rg35xxh`.
- Applet Installer query: `target:rg35xxh`.
- Display 640x480; CPU 4x Cortex-A53 (AArch64); 1 GiB RAM; Wi-Fi;
  ALSA `plughw:CARD=audiocodec,DEV=0`; microSD; buttons via evdev.
- StockOS: Ubuntu 22.04 (glibc 2.35), kernel 4.9.170, systemd,
  NetworkManager. No System V IPC (`shmget`/`semget` return ENOSYS).

## Capabilities (`applet/Platform.lua`)

Single registry; services branch on capabilities, never on machine
names. rg35xxh highlights vs baby/fab4:

| Capability | baby | fab4 | rg35xxh |
|---|---|---|---|
| arch | armv5te | armv6 | aarch64 |
| display | 320x240 | 480x272 | 640x480 |
| has_touch / has_battery | -/- | touch/- | -/battery |
| has_usb / has_sd | -/- | yes/yes | verify/yes |
| has_sysv_ipc | yes | yes | **no** |
| has_tinysc | no | yes | no |
| port_preflight | never | tinysc | **always** |
| reap_orphans_at_init | no | no | **yes** |
| extended_storage | yes | no | no |
| removable_storage | no | yes | yes |
| firmware_pinned | yes | yes | no (decoder/ownership probes only) |

Detection: explicit `System:getMachine()` wins for rg35xxh; otherwise
`/proc/cpuinfo` Hardware lines (baby/fab4, unchanged); backstop is a
Cortex-A53 + `/proc/device-tree/model` containing `RG35XX` heuristic
for plain-shell contexts.

## Paths (`Platform.paths`)

Environment overrides win; otherwise per-platform defaults:

| Path | baby/fab4 | rg35xxh |
|---|---|---|---|
| applet root | `/usr/share/jive/applets/StandaloneBase` | `$JIVE_HOME_DIR/userpath/applets/StandaloneBase` |
| config dir | `/mnt/storage/standalonebase` | `$JIVE_HOME_DIR/standalonebase` |
| settings dir | `/etc/squeezeplay/userpath/settings` | `$JIVE_HOME_DIR/userpath/settings` |
| run dir | `/tmp/standalonebase` | `/dev/shm/standalonebase` (RAM-backed, SD endurance) |

On device, `JIVE_HOME_DIR=/opt/squeezebox-go/config/jive-home`
(SqueezeboxGo 0.2.3, verified Stage 1); the user applet directory is
`userpath/applets/` and settings live in `userpath/settings/`.
The SqueezeboxGo launcher runs Jive as root, so supervised daemons
inherit a writable `/var/run` and can create the audio-owner state
directory. The applet exports `SB_RUN_DIR` (plus `SB_IMAGE_CACHE_ROOT`
for the webserver on rg35xxh) to every daemon, and passes sbvpn
explicit `--config`/`--runtime` paths, so pidfiles, logs, sockets,
transient state and the artwork cache all resolve under the run
directory; native defaults stay `/tmp/standalonebase` when unset.

Overrides: `SB_APPLET_DIR`, `SB_CONFIG_DIR`, `SB_SETTINGS_DIR`,
`SB_RUN_DIR`. `JIVE_HOME_DIR` is exported by the SqueezeboxGo
launcher (`$BUNDLE_ROOT/state/jive-home`).

## Excluded SqueezeOS-only components

Not built, shipped, or started on rg35xxh: `sb-tinysc-control`,
TinySC arbitration, `sb-storage-helper`/`sb-storage-updater`,
`sbubifs` kernel module, UBI/`sbdata` images and boot scripts,
`sb-maintenance-helper` (SysV snapshot), `sbdiag` probe, firmware
upload/recovery, Extended Storage UX, custom firmware updates.
The installer transaction refuses non-static or non-AArch64 natives.

## Audio ownership

Standalone Base ships no ALSA opener (verified: no `snd_*`, `/dev/snd`
or `/dev/dsp` references in `native/`). Playback that leaves this
package (SqueezePlay, Standalone Radio, Spotify/Qobuz Connect) must
hold the SqueezeboxGo `audio-owner` claim (`/run/squeezebox-audio`,
flock mutex, reap-on-stale) before opening ALSA. No second lock
implementation exists in this repository.

## Lifecycle

SqueezeboxGo is an app, not a dedicated device. `free()` in
`StandaloneBaseApplet.lua` stops every supervised daemon in reverse
order plus timers, fences and bridges, so exiting to StockOS (exit-42
contract owned by the SqueezeboxGo launcher) leaves no Standalone
Base processes behind. Supervision restarts crashed daemons with
backoff while Jive runs; a repeatedly failing network runtime falls
back to the ordinary bootstrap/web services automatically.
On rg35xxh the menu exit path (`os.exit(42)`) skips applet teardown,
so `init()` reaps verified-own orphan daemons before the port
preflight and every boot starts like a clean reboot.
