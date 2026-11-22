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

## Stage 2 — Isolated deployment: PASS (2026-11-16, lock-held)

All 10 static AArch64 binaries execute natively (`file` confirms
ELF64 static). Observed on device: sbbase `--version`/`--self-test`
OK, sbupnp/sbvpn/sbproxy versions OK, svgpngrenderer 32x32 render
(~1.3ms, ~900 KiB peak RSS), loopback proxy health 200, webserver
snapshot-gate 401, sbbase Now Playing idle JSON. No orphans after
SIGTERM; test dir removed. Re-run after the SB_RUN_DIR rebuild:
same PASS output. Procedural note: the re-run briefly overlapped
the sibling's newly started Jive session (their processes appeared
mid-run); the run used only loopback ports and an isolated /tmp
dir, touched no fb/input/ALSA/system state, and cleaned up fully.
Lock released afterwards; further stages paused for coordination.
A harness EXIT-trap bug that masked the true exit code was fixed
in the committed script.

## Stage 3 — Functional service integration: PASS (2026-11-16)

Same window, before the sibling session started. Observed on
device: Comet `target:rg35xxh` discovery returns exactly the 0.7.5
fixture entry; Now Playing claim/update/GET roundtrip
(`playing`/`Stage3 Tone`/1252ms); proxy HTTPS egress 200/577B
(real DNS+TLS); artwork SVG sniff → 302 → `/api/image/render` →
200 PNG (1529B, valid magic); web UI 200 + app.js 200; idle RSS
proxy 372 KiB / web 596 KiB / base 316 KiB; no orphans; cleaned.
Notes: proxy drops redirect-class (3xx) upstream responses by
design (shared code, observed with a 300 test URL); the SVG
sanitizer rejects `class` attributes and some path decimals
(shared allowlist, 415) — both pre-existing shared behaviors,
unchanged. SD finding: `/tmp` is SD-backed, so the rg35xxh run
dir moved to `/dev/shm` via `SB_RUN_DIR` (committed + tested);
60s loaded sample showed no daemon-attributable SD writes.

## Stage 4 — Real Applet Installer: PARTIAL (4a PASS, 4b BLOCKED)

4a headless installer mechanics PASS (2026-11-17, lock-held,
`/tmp`-only, no daemons, no Jive): loopback download of the
release ZIP (4,473,107 bytes, 40-hex sha1 verified), flat
extraction honoring zip modes, then the REAL
InstallerTransaction verify plus Platform/NetworkProfile gates
under the device's own jive lua 5.1.5 with lfs/sha1/zipfilter.
Observed: `detectJive=rg35xxh` on true hardware with no System
global (sun50iw9 backstop works); GOOD verify passes (all Lua
compiled, 8 ELF64 binaries, compat contract, build-target match);
tampered e_machine refused ("Wrong native architecture");
wrong-platform refused ("Wrong installation target"). Cleaned.

4b placement mechanics at the real path PASS (2026-11-17,
lock-held): user applet dir verified empty, release ZIP uploaded
(sha1 matches feed `7e78c5b7`), extracted flat with zip modes to
`userpath/applets/StandaloneBase` (86 members, `build-target`
rg35xxh, exec bits on all 8 natives), staged sbbase
`--version`/`--self-test` OK from the installed path, all staged
Lua compiles under device luac 5.1.5 with zero failures. Removed
afterwards (dir verified empty); no Jive boot was attempted.

4b UI tap-through install into `userpath/applets/` BLOCKED: needs
a person on the handheld menus plus an agreed window. A Jive-boot
observation was additionally aborted when peer display testing
resumed mid-window; no Jive was launched by this work.

## Stage 5 — SqueezeboxGo integration: PARTIAL (two bugs found+fixed)

Boot 1 (broken package): registration died at
`StandaloneBaseApplet.lua:263: attempt to call global 'require'` —
`module()` rebinds the chunk env without a `_G` fallback, so lazy
post-module globals are nil. Latent 0.7.5 defect on every platform
(UPnP-staged path never ran on real hardware), not an rg35xxh
regression. Jive itself survived (good isolation).

Boot 2 (require fix): init launched all 5 daemons (proxy,
sbbase-network, sbwebserver-network, sbvpn with explicit
config/runtime, sbupnp) with JIVE_HOME + /dev/shm paths resolved,
NetworkProfile admitted rg35xxh, then died at line 316 `type` —
same class. Full audit found exactly one more (`table` here,
`error` ×2 in RemoteBridge); all localized, regression test
generalized to a global denylist (fails-first proven both times);
repackaged + release-verified (sha256 `2fbdde0e…`, 86 members).
Observed live: HttpTrace applet traffic, pidfiles/logs/fence
state under /dev/shm, Comet ACCEPTs, NP idle JSON; ALSA held
solely by jive_alsa, zero snd fds in my daemons; no arbiter dir
without playback.

Kill-recovery PASS: SIGTERM to the launcher → Jive gets
SIGTERM → `JIVE_EVENT_QUIT` → orderly shutdown incl. applet
`free()`: all 5 daemons stopped, no orphans, ALSA free, frontend
trap respected the inactive pre-state (left as found). Applet
removed afterwards (dir verified as-found with only the other's
StandaloneRadio, untouched).

Still needs a re-boot with the fixed package: clean registration,
supervise loop, audio handover under playback, exit-42.

Re-boot: CLOSED 2026-11-17 (SSH-driven Jive restart, no UI):
clean registration, zero errors, all 5 daemons freshly
supervised (`sbupnp` recovered), discovery + idle Now Playing
healthy, ALSA solely `jive_alsa`, ~2.1 MB total daemon RSS.
Reap proven with 4 logged victims; patch idempotent (`already
applied`); custom log category fixed (`setLevel`, previously
entirely silent so no `StandaloneBase` line ever reached the log).

`free()` reinterpreted 2026-11-17: direct SIGTERM to Jive posts
`JIVE_EVENT_QUIT` but applet `free()` provably does not run (all
pidfiles remain, 4 daemons orphaned). The kill-recovery
"orderly" result was launcher group-kill, not teardown. Menu
quit and SIGTERM-Jive both orphan; reap-at-init is therefore
THE boot-cleanliness mechanism. Post-uninstall orphans need an
explicit check (no future boot reaps them).

On-screen cover: root cause proven (stock `fetchArtwork`
routes loopback icons via the retired SqueezeNetwork
imageproxy — Bug-13937 list lacks 127.x), with failing fetches
in `jive.log`. Same mechanism explains the radio and Spotify
gaps. Fix: bundle SlimServer patch, applied and loaded. A
first guard attempt used `pcall`, which stock scope lacks —
it broke Now Playing on-device within minutes and was reverted
the same session; guards now probe via `os.execute` (present
in SlimServer scope, verified), and the viewer is excluded
(neither name exists there). Pixel proof 2026-11-17:
framebuffer captures of radio Now Playing show title, station,
elapsed time and the rendered NPO logo across frames (3:30 to
4:46, scrolling title, advancing clock); the proxy served the
fetches locally with zero SqueezeNetwork attempts. Spotify
likewise fetch-verified (2 covers via the patched path) and
user-confirmed on-screen.
Procedural incidents this window (both disclosed to peers): my
launcher trap's exe-scan mapper cleanup also killed a peer mapper
process (their jive was never signaled by me); my /tmp files
(lock, zip, boot log) vanished mid-window — unknown actor,
possibly a peer /tmp wipe, which makes /tmp locks unreliable.

## Stage 6 — Regression and resilience: BLOCKED (same reason)

Partial host-independent evidence only: idle RSS above;
reboot/persistence/orphan-after-exit/gaming-intact need the window.

## Coordination (2026-11-17 ~00:30 UTC)

Three sessions share the device: SqueezeboxGo player
(opal-altair, long test loops, unresponsive), Standalone Base
(this work, zero footprint between windows), Spotify Connect
(saffron-mintaka, waiting). Shared lock `/tmp/rg35xxh-hw.lock`
adopted in all stage scripts (hold-only-while-testing,
owner/since/purpose content, immediate release); used for the 4a
and Stage 5 windows. Reliability warning: my /tmp lock plus other
/tmp files vanished mid-window (unknown actor, possibly a peer
/tmp wipe) — file locks in /tmp are advisory only; treat active
processes/SSH as authoritative and message before invasive steps.
Order when the player idles: Spotify first (SSH completeable),
then Base UI tap + reboot session.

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

## UPnP discovery — Synology DS found, wedge fixed (2026-11-17)

Symptom: My Music empty despite a NAS on the LAN. Network path
proven fine (SSDP probe answered by the Synology at
192.168.1.67 plus one more host). Root cause: sbupnp's 5s
interface check false-fired at every Jive boot and the daemon
then wedged (break out of the main loop into a hanging join/
shutdown), invisible to supervision since the pidfile stayed
alive. dmesg shows recurring wlan0 link flaps, consistent with
a boot-time race. Fix: ride through transient failures
(12-strike budget, still serving) and exit cleanly for
supervisor restart on sustained absence, with an alarm
backstop; transition table unit-tested, qemu suite green.
Verified live: fresh daemon discovers DiskStation via the real
menu feed, log stays clean, supervision relaunches on kill.
Follow-up in the same session: servers reached Jive but the My
Music menu stayed empty — NetworkMusic attached items to node
`myMusic`, which does not exist; stock Jive names it `_myMusic`
(JiveMain + SlimMenus mapping, verified on-device). One-line
fix plus a node-count log line; maintained test updated (it had
enshrined the wrong id). Verified live: `network music nodes: 1`.
Tapping the entry then crashed: `Framework.constants` is a
function, not a table, in real Jive (three call sites indexed it;
both host stubs mirrored the wrong shape). Fixed all three via a
filled constants table; both stubs corrected to reproduce the
crash first. Verified live after restart with zero errors.
UI proof: framebuffer capture shows DiskStation rendered in the
My Music screen (titled by the connected StandaloneBase server);
live browse of the NAS root returns Music/Photo/Video containers
(one transient 502 on first browse, then clean). Multi-frame
captures across setup, menus and Now Playing show a responsive UI.
Playback: server-driven play is unreachable here — admission
needs a SlimProto-attached player and this Jive has no SlimProto
client (module absent, zero connections). Fix: direct MP3 decode
in NetworkMusic on SlimProto-less platforms (local decoder +
NP claim + heartbeat/release, Radio/Spotify pattern), server
path preserved where SlimProto exists. Verified live after
restart with zero errors; needs a real Play tap for audio proof.
