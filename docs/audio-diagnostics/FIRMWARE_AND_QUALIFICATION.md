# Audio diagnostics firmware and qualification

## Target and artifact status

Target **SqueezeOS 9.0.2** on Baby (ARMv5TE, soft float) and Fab4 (ARMv6,
soft float). Do not install the native overlay on 7.7.3. Packages are local
review/qualification candidates, not a published or hardware-qualified release.
They are installable **firmware overlays**, not flashable kernel/rootfs images.
The existing firmware updater, bootloader, UBI layout and recovery paths are
unchanged. Baby at the explicitly authorized target was contacted and the native overlay
installed on 9.0.2 r17160. Device BSP/Lua binding and all eight native producer
files were verified through an authenticated report. No kernel/rootfs was
flashed. Fab4 remains untested on physical hardware.

Outputs are under `artifacts/audio-diagnostics/`:

* `dist/StandaloneBase-0.7.6-baby.zip` and `...-fab4.zip`: complete Base packages
  with native `audio-jive`, `audio-jive_alsa`, Lua hooks and the operator installer.
* `baby/` and `fab4/`: independent baseline/instrumented ELF builds, configure
  evidence, source/header hashes, dependency/ABI manifests and native output tests.
* `native-validation/`: real ARM codec-to-collector/report tests and native logs.
* `fixtures/`: generated test tones, deliberate corruption copies, encoder
  commands, independent ffprobe metadata and checksums.
* `source-comparison.json`: normalized source hashes for the pinned SDK and
  the fresh SqueezePlay clone.

The CodeSourcery **2010q1-202 GCC 4.4.1** SDK builds both native binaries.
Source is pinned to `031ea8c9d75d2230355df5c3317088ea85874611`. All eight inspected
audio implementation/header files are identical, after newline normalization,
to the fresh clone at `766b6a8b3c3c7722d586125b068b47facf9d4a77`.
The existing Baby and Fab4 recipe patches are applied before instrumentation;
their hashes are recorded. Baseline and instrumented configure feature files,
ELF architecture, loader, dependencies, symbol versions and existing exports
are compared. Stripped installation payloads are checked again. Baby also passes
loader, dependency, symbol-version and export checks against the saved 9.0.2
r17146 device binaries; their hashes and results are in its build manifest.
Both complete native Jive executables pass eager Lua/telemetry binding under
QEMU with their matching CPU models. That check explicitly leaves the physical
BSP unavailable; the device installer performs the actual BSP binding check.

This is a reproducible public-source reconstruction, not a bit-for-bit claim
about an unknown installed image. In particular, Fab4's closed BSP is retained
from the installed firmware. The installer eagerly resolves the actual device
libraries and BSP without invoking BSP initialization or starting UI/audio.
Exact factory-image auditing remains incomplete: official reference-image
downloads failed in this environment. `scripts/fetch-audio-reference.py` records
reference bytes/checksums when retrieval succeeds; it never disables TLS checks.
The publisher lists 9.0.2 images for both platforms at
[LMS Clients / squeezeos](https://sourceforge.net/projects/lmsclients/files/squeezeos/).

## Rebuild

Use a case-sensitive Linux build workspace. Do not compile the legacy sources
directly on DrvFS: the old compiler can fail on its large inode numbers.

```sh
# Existing reconstructed SDK; env.sh names compiler, sysroot, host tools and source.
export SB_SQUEEZE_SDK_ENV=/mnt/c/Projects/squeeze_userbuild/env.sh
export SB_AUDIO_BUILD_ROOT=/home/sjoerd/squeeze_userbuild/audio-diagnostics-v2b
bash scripts/build-audio-firmware.sh baby
bash scripts/build-audio-firmware.sh fab4

python3 scripts/prepare-audio-radio.py \
  --source /path/to/matching/StandaloneRadio/StreamPlayer.lua \
  --output artifacts/audio-diagnostics/radio

# Run in the SDK environment/WSL distribution that owns that SDK workspace.
export SB_PACKAGE_AUDIO_DIAGNOSTICS=1
export SB_AUDIO_RADIO_SOURCE=/path/to/matching/StandaloneRadio/StreamPlayer.lua
export SB_RELEASE_OUTPUT="$PWD/artifacts/audio-diagnostics/dist"
sh scripts/build-release.sh baby
sh scripts/build-release.sh fab4
```

The build never deploys. Staging rejects stale native/redaction headers and
payload checksums. Normal packages remain available with the audio profile
unset. The diagnostics profile explicitly rejects RG35XXH until it has a native
firmware build profile. SDK dependencies are build tools, not an LMS runtime.

## Install and rollback

1. Keep a working SSH/recovery route and a persistent backup location. First
   install ordinary 9.0.2 if necessary; this overlay does not convert 7.7.3.
2. Validate/install the Base ZIP using the existing deployment procedure,
   using the transactional stock installer and preserving configuration. Follow
   its startup/recovery instructions before invoking the native overlay installer.
   `deploy_dist.py --dry-run` validates both ZIPs locally, but its direct-copy path
   deliberately rejects network-runtime and non-Baby deployments; do not bypass
   that gate. The package stays flat and uses existing platform/version checks
   and authentication.
3. On the device, run:

   ```sh
   cd /usr/share/jive/applets/StandaloneBase
   sh audio-install.sh preflight
   sh audio-install.sh install /your/persistent/empty/audio-backup
   ```

   Preflight checks firmware, hardware, payload integrity, exact installed Lua
   source revisions, writable headroom, eager native bindings and BSP linkage.
   A different Radio/SlimProto revision is rejected; obtain that exact source
   and regenerate the hook rather than overwriting user changes.
4. Verify the new session and every producer in Audio Diagnostics, including
   `output`. Check the source states and actual codec/rate. Save a report before
   starting the test matrix. Installation is not hardware qualification.

The installer journals original binaries, Lua files, startup script and prior
diagnostics configuration with checksums. It uses the existing `stopwdog` and
restart actions, waits for audio processes to exit, stops only Base's exact-path
producer daemons, and replaces executable siblings with atomic renames. An
interrupted installation attempts restoration. No flash/partition commands run.
Do not assume a shell rollback survives power failure; keep the persistent
backup and normal firmware recovery route.

```sh
cd /usr/share/jive/applets/StandaloneBase
sh audio-install.sh rollback /your/persistent/audio-backup
```

Rollback verifies backup/platform/firmware identity and restores native files,
Lua hooks, startup script and diagnostics settings. Restore the prior Base ZIP
as well if rolling back Base itself; the native journal does not replace the
existing Base deployment backup. Sandbox tests prove file restoration, not
physical-device reboot recovery.

## Configuration and measurement integrity

The installer sources `/etc/default/sb-audio-diagnostics` from the existing
startup action. Settings must apply to **every** producer and collector:

| Setting | Default | Meaning |
| --- | --- | --- |
| `SB_AUDIO_DIAG_DISABLED` | unset | Any set value disables that process; use `unset`, not `0`, to enable. Restart all producers/collector after changes. |
| `SB_AUDIO_DIAG_DIR` | `/tmp/sb-audio-diagnostics` | Private, same-owner 0700 RAM/tmpfs directory; never persistent flash. |
| `SB_AUDIO_DIAG_INTERVAL_MS` | 1000 | 250–60000 ms; use the same interval for producers and collector. |
| `SB_AUDIO_DIAG_HISTORY_SECONDS` | 900 | 60–3600 seconds; at most 3600 history samples. |

Audio hooks are allocation-free, non-blocking and do no filesystem work. Shared
regions are initialized/prefaulted/locked before playback. Producers publish a
new inode on restart. The collector checks PID **and kernel start ticks**, so a
reused PID cannot revive an old producer. ABI v3 adds independent audio-body input/output counters; replace producers
and collector together. GCC 4.4 uses aligned 32-bit accesses
and explicit publication barriers; no 64-bit/RMW atomic library lock is needed.

`metric_state` distinguishes `measured_zero`, `measured`, `unobserved`, `stale`,
`unsupported` and `unavailable`. Source state separately identifies unsupported
ABIs. Retained numeric values from dead/stale producers are historical; stale
occupancy becomes a historical gap. Kernel `MemAvailable` is unavailable on old
kernels; actual `MemFree`, total memory and measured producer RSS are separate.
A separately labelled reclaimable estimate is MemFree + Buffers + Cached +
supported SReclaimable - supported Shmem, clamped to MemFree..MemTotal. It is
a heuristic and is never substituted for the kernel MemAvailable field.
RSS sums deduplicate producer PIDs but still include shared pages per process.

Lifetime occupancy extrema and completed-interval extrema are different fields.
Eight fixed monotonic buckets per native slot capture extrema under the existing
locks, including PCM drains/writes/flushes. Buckets are aligned to the producer
interval, not browser polling. A sampler delay exceeding their span invalidates
the interval extrema instead of reporting a partial interval as complete.
PCM byte capacity is allocation minus the FIFO's reserved byte; capacity in whole
frames is its floor divided by the actual internal frame width. Device sample
width and internal frame width are explicitly different measurements.

Constructor publication uses a new inode and a single reserved staging filename
per producer, reclaiming a private, owned regular staging file after a crash.
Producer services must remain single-instance. No playback thread publishes files.

Each native slot has 256 preallocated event entries. The collector retains 4096
events and 256 session metadata records. Native events carry measured 64-bit
monotonic microseconds, producer PID/incarnation, type and value. Publication and
read barriers protect ARM snapshots. Overflow is explicit in
`native_event_drops`, `event_overwrites` and `session_metadata_overwrites`;
counter totals remain available, but an overflowing event trace is incomplete.
Session-counter boundaries retain sampling resolution; socket-generation events
provide the native boundary timestamp. Counters extend wrapping 32-bit deltas;
sampling must occur at least once per wrap. Sampled realtime and bracketed clock
anchors allow correlation with wall-clock system logs without using wall time
for diagnostic ordering.

## API and offline reports

Existing paired-browser authentication protects these `GET`-only, `no-store`
routes; no ingest endpoint or LMS service is introduced:

* `/api/audio-diagnostics`: current sources, availability, configuration, compact
  history, native events, sessions and thread statistics.
* `?since_ms=N&after_event=E`: independent history and event cursors. Use the
  returned `collector_id` to reset local state after collector restart. An event
  can arrive after the sample covering its timestamp; its independent cursor
  prevents that event being lost.
* `/api/audio-diagnostics/report`: complete **retained** history/events, session
  metadata, native metric definitions/units, actual codec/output format,
  firmware/hardware/build identifiers, CPU/memory data, limitations and bounded
  relevant log tail. Unsupported identities/metadata are explicit nulls.

The formatting buffer is bounded at 4 MiB; queued diagnostic output is budgeted.
Source, history, event and session storage are bounded independently. Export
includes only the last 32 KiB of messages and states log availability/truncation.
URL user-info, query/fragment values and opaque credential-like path segments
are redacted before native storage. Sensitive log lines are omitted/redacted;
the report never includes cookies, environment dumps, private configuration or
audio payload. Inspect logs before external sharing; unknown free-form secrets
cannot be inferred reliably from arbitrary log text.

The full native definitions are in `metric-definitions.json` here and embedded
in reports. Incoming/forwarded proxy rates measure delivered body bytes, not
wire framing/retransmits; they can include non-audio proxy transfers. Receive
gaps include backpressure/pauses. Send duration includes execution time. Decoder
`work_us` includes callback waits. DMA occupancy, exact scheduler latency,
hardware missing-frame counts and every ALSA recovery branch are unsupported.
Codec error totals cover the instrumented callback branches, not every codec
initialization/MP4 parser failure; zero does not exclude failures in those paths.
Relevant native log messages remain necessary for those cases.

## Can starvation causes be proved unambiguously?

No. These measurements distinguish stages and narrow hypotheses; they are not
a causal scheduler/network trace.

| Evidence | Candidate explanation | Remaining ambiguity |
| --- | --- | --- |
| Compressed depletion, delivery gap, then PCM shortage | Input supply starvation | Network, deliberate pause, origin pacing or downstream backpressure |
| Compressed data available, little PCM, costly/infrequent callbacks | Decoder/CPU starvation | Scheduling, locks, parser work or decoder failure |
| AAC sync/corruption events with input available | Transport/content/codec problem | Corrupt input versus framing/configuration/library issue |
| Software missing frames | PCM output could not obtain requested frames | Does not identify the upstream cause |
| ALSA XRUN with healthy software FIFO | Output scheduling/device problem | Hardware queue timing and other ALSA error branches are not fully observed |

`sync error 4096 0` still means the supplied block size and bytes unconsumed by
FDK Fill, not missing PCM frames or an error code. No AAC fix, concealment,
buffer, priority, decoder configuration or recovery change is included.

## Executed checks versus hardware work

Executed: platform native builds and baseline ABI/configuration comparison;
ARM codec tests with real FDK/libmad and a test PCM sink; real codec telemetry
through the authenticated collector/export; native output callback tests;
counter/event wrap, producer restarts/PID identity, all eight producer protocols,
interval extrema, overflow visibility, zero/stale/unsupported states, redaction,
inactive-page polling and fixture-root install/rollback tests. Existing TLS/HLS
and monitor regression checks are also exercised. See the recorded results.

The damaged AAC fixture produces six concealment warnings and six increments;
its raw FDK code is `0x4002`. MP3's normal EOF guard is excluded from error
counts. Baseline/instrumented codec frame counts match. The finite-input harness
does not assert tail drain completeness (AAC produced 86016 frames from this
fixture), and it is not continuous playback. Native callback tests measured one
shortage, 112 missing frames and recovery; their ALSA conversion is a declared
test adapter. QEMU synthesizes process start ticks, so only the emulation fixture
adapts identity from the actual host `/proc/PID/stat`; audio/counter values are
not substituted. Production PID-reuse checking remains strict.

Current host-only evidence is in `artifacts/audio-diagnostics/host/`:
`idle-overhead-v2.json` records three eight-second idle collector observations
(disabled, enabled, API polling). CPU tick resolution is too coarse to establish
small overhead, and there is no playback or actual browser rendering in that
benchmark. `retention-soak-v2.json` ran 70 seconds at 250 ms with 60 seconds of
retention: 240 samples remained after wrap, spanning 59750 ms; observed RSS was
2.50?2.75 MiB. This is a short bounded-retention smoke check, not an extended
playback or hardware memory qualification. The five-condition hardware campaign
below remains required.

Not executed: device preflight/BSP linkage, audible playback/boot recovery,
hardware CPU/RSS/available-memory measurements, scrolling/UI stress, actual
network/CPU-starvation playback and extended playback on Baby or Fab4. Host and
emulation results do not qualify hardware performance or absence of new underruns.

## Reproduce P3 and export evidence

1. Install the 9.0.2 overlay and verify all producers, zero/availability states,
   a fresh session, actual decoder id and output rate.
2. Play `https://live1.sr.se/p3-aac-320`. Note the session id and audible symptom
   time. First use a static screen; repeat with scrolling Now Playing. Keep
   volume and other settings identical. Do not tune buffers or decoder flags.
3. Export immediately after a symptom from Audio Diagnostics, or save the paired
   `/api/audio-diagnostics/report` response. Check for dropped events and log
   truncation. Save separate reports for each condition.
4. Repeat with `https://live1.sr.se/p3-mp3-96`, then the generated local fixtures.
   Compare native errors, interval buffer minima, callback work, CPU and shortages.

For a controlled origin:

```sh
python3 tests/audio/make_fixtures.py --output /tmp/audio-fixtures
python3 tools/audio-diagnostics/test_origin.py --fixtures /tmp/audio-fixtures
# Device URLs use the test computer's LAN address, not 0.0.0.0/localhost:
# http://TEST-HOST:18765/tone.aac?pause_at=30&pause_for=5
# http://TEST-HOST:18765/tone.mp3
# Add title=... with a long ICY title for scrolling versus a short static title.
```

The origin paces independently verified fixture bytes, supports an intentional
gap and exposes separately named deliberately corrupt copies. No production
route/firewall or device network configuration is changed. The bounded
`cpu_stress.sh 30` uses a low-priority load and cleans it up; run only as an
explicit test scenario, retaining SSH access. It changes no clock/RT priorities.

## Five-condition hardware campaign

Run on both boards, for each stream/UI condition, with comparable warm-up and
duration. Configure all processes and restart between disabled/enabled phases.

1. Disabled, browser closed.
2. Enabled, browser disconnected.
3. Enabled, isolated browser on Overview.
4. Enabled, isolated browser on Audio Diagnostics.
5. Enabled, export during active playback.

`tools/audio-diagnostics/hardware_collect.py` is a read-only observer for an
explicit SSH target and paired cookie file. It verifies configured mode, samples
actual procfs CPU/RSS/HWM/locked/free/available memory, and saves reports before,
during export and after playback. With `--browser`, host Playwright opens an
isolated browser and selects the actual page. It never installs/restarts devices
or selects streams. SSH host keys and TLS certificates must already be trusted;
credentials come from key files or `SB_SSH_PASSWORD`, never saved reports.

```sh
python3 tools/audio-diagnostics/hardware_collect.py \
  --host DEVICE --base-url https://DEVICE --cookie-file /private/paired-cookie \
  --mode enabled-audio-page --browser --seconds 600 --output results/BOARD/aac-ui
```

The consistent 1 Hz SSH observer itself has overhead. RSS/HWM are observed
values, not a proof of an absolute peak. Disabled counters are unavailable;
use existing native logs/listening for that baseline, not a fabricated zero.
For extended qualification use at least 24 hours, retain streamed host samples,
exercise pause/reconnect/rate changes, and verify stable memory after ring wrap.
Failure criteria include any unexplained additional underrun, monotonic/session
identity failure, hidden event loss, resource growth, crash or playback change.

## v3 additions and actual Baby integration

The Baby BusyBox build lacks `grep -x` and GNU `dirname --`. The native installer
now uses compatible forms and passed the actual BSP/Lua linkage check. The
preflight invokes the firmware loader explicitly, so the stock ZIP adapter's
non-executable payload mode does not prevent validation. Installation sets the
final native executable modes. An exact previously patched Lua file is accepted
for upgrades; unrelated source revisions remain rejected. Existing diagnostics
configuration and the startup environment hook are preserved on repeated installs.

Native producer ABI, last update and explicit file/permission/version/process
identity failure reasons appear per source. A source may be live while a codec
has not run: metric_state distinguishes those unobserved gauges from genuine
zero counters. Native peer means SqueezePlay's actual connected peer, commonly
the local sbproxy; it is not an inferred upstream address.

Total proxy response bodies and audio responses are independent histories.
Audio input counts successful audio/* MIME bodies and successful HLS media
segments (including container bytes). Audio output counts successfully sent
MIME bodies and actual HLS audio frames. Playlists and images stay in total
throughput. Multiple simultaneous audio responses are included; proxy connection
slots expose activity, generation, redacted audio URL and wrapping slot-lifetime
counters. A slot is reused, so its lifetime counters are not a single request's
byte count. No bitrate is inferred from a station's advertised bitrate.

On 2026-11-30 the live MP3 endpoint advertised `icy-br: 160`. An independent
single-connection host observation measured approximately 105.1 kbit/s over a
40-second interval after discarding its first 20 seconds. ffprobe independently
reported about 104.5 kbit/s for a short VBR excerpt. Initial bytes arrived faster
than playback duration. This demonstrates that metadata and startup bursts can
mislead; it does not prove that unrelated traffic or overlapping connections
were absent from the previously observed device chart.

The sampler observes Standalone Base's local /api/nowplaying controller once per
sample with bounded nonblocking I/O. It requires no LMS or native audio producer.
Source, generation, station and codec changes create sessions; stop records a
boundary. These are observation timestamps at sampler resolution, not fabricated
native events. Native socket sessions provide a fallback before the controller
has been observed. Session and codec boundaries are drawn on all charts.

CPU history contains separately measured Jive, output process, named native
`audio_decode` thread, Jive main/UI thread, sbproxy, Base, web backend and other
observed process CPU. Main/decoder threads are subsets of Jive total; do not sum
these series. All use actual procfs tick deltas and elapsed monotonic time.
Process discovery occurs every 5 seconds (maximum 128); relevant threads are
sampled at the configured interval (maximum 64). Process names and per-thread
measurements are included in the report. Other-process CPU is not inferred by
subtracting selected processes from system CPU.

Charts hide unavailable axes, retain gaps for missing/stale values, show current
values and distinguish a missing producer from a measured zero. HTML/JS/JSON
have explicit UTF-8 MIME charsets. Accented controller station names and chart
native-event time alignment have automated coverage.

Hardware acceptance still requires controlled overhead phases, observed playback
stability, extended runs and physical Fab4 tests. Host tests and native counters
do not replace listening or establish the AAC root cause. Decoder behaviour,
buffers, priorities, concealment and recovery remain unchanged.
