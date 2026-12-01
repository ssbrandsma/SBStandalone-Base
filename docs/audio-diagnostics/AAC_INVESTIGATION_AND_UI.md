# AAC investigation and dashboard deployment

## Deployed scope

The Baby at 192.168.1.83 runs firmware 9.0.2 r17160 and Base 0.7.6. This update
hot-reloaded **only sbwebserver** and replaced its static assets. Jive PID 821
and ALSA PID 837 were preserved. No device reboot, playback process restart,
remote-control navigation, screenshot capture or screenshot analysis was used.
The deployed collector accepts the already-running ABI 2 native producers as
well as the newly built ABI 3 producers. Missing ABI 3 counters remain
unsupported, rather than being reported as measured zero.

Baby and Fab4 installable overlay packages include the matching native builds
and opt-in capture hooks. **Those new native binaries are not activated on the
Baby during this deployment.** Their activation requires a planned producer
startup; the running native telemetry continues to work without it. Fab4 has
not been tested on physical hardware. Installation and rollback remain as
documented in [firmware qualification](FIRMWARE_AND_QUALIFICATION.md).

## Dashboard and testing

1. Open http://192.168.1.83 and refresh the page, then select Audio Diagnostics.
2. Play P3 AAC (`https://live1.sr.se/p3-aac-320`) using the usual playback controls.
3. Check the separate sync/corrupt warnings per sampling interval chart and raw
   error-code histogram. Default charts no longer draw every decoder warning.
   Optional warning overlays are density aggregated; red output shortages,
   green session boundaries and blue user marks remain distinguishable.
4. Drag any chart to zoom; cursors, tooltips and time ranges are synchronized.
   Reset zoom restores the selected history window. Compressed occupancy uses
   KiB; PCM uses ms with interval extrema shown as translucent bands. Statistics
   are the current, minimum, maximum and arithmetic sample mean in the visible
   range. Decoder rates use counter deltas only; raw events are not added again.
5. When a stutter is actually heard, press **Mark audible stutter**, then export
   the diagnostic report. Marks use the device's monotonic server receipt time;
   listening, reaction and network latency are not subtracted. They are retained
   in a fixed 256-entry ring and exported as `user_events` with an independent
   incremental cursor. Marks are not proof of an output underrun.
6. Repeat with `https://live1.sr.se/p3-mp3-96` and known-good local files. Record
   static versus scrolling Now Playing, listening observations and session IDs.

Polling is incremental and stops when the page is inactive/hidden. Eight uPlot
charts use local assets. CPU history includes process and identified thread
deltas. Free memory is a real MemFree reading; the old Baby kernel has no
MemAvailable. The separately labelled reclaimable estimate is capped
`MemFree + Buffers + Cached + SReclaimable - Shmem`, using supported fields;
it is not a kernel guarantee of allocatable memory. RSS includes shared mappings
and must not be summed as unique physical memory. History is fixed at startup
by collector configuration; choosing 60 minutes cannot recover overwritten data.

`POST /api/audio-diagnostics/mark` requires the existing authenticated writable
session and same-origin checks. `GET /api/audio-diagnostics` accepts `since_ms`,
`after_event` and `after_user_event`. The report endpoint exports the full
retained history, native events, marks, definitions, availability, configuration,
build/system information and redacted relevant logs. Payload captures are
separate private files, not silently included in an ordinary JSON report.

## Confirmed bitstream evidence

The direct P3 AAC response advertises `icy-metaint: 16384` and contains an ICY
length byte after every 16384 audio bytes, followed by 16 times that byte in
metadata bytes. Zero-length metadata still contributes one non-audio byte.
The observed upstream `icy-br` was 280 despite the station's nominal 320 label;
neither advertised figure substitutes for measured network throughput.

A separate diagnostic connection through the **running device sbproxy** returned
`Content-Type: audio/aac` but no `icy-metaint`, while its body contained this
16384-byte ICY structure. This was an additional connection, not a simultaneous
tap of the user's existing decoder ingress. Do not equate its offsets with a
different upstream connection or its errors with every audible stutter.

Replay used the device's actual `libfdk-aac.so.2.0.3` (MD5
`216d33016a66fb1b4c2996c84dda41ab`) under ARM926 QEMU. The decoder configuration
and Fill/Decode/conceal ordering match SqueezePlay. Results:

| Input | Bytes | Transport sync errors | Extra concealment calls |
| --- | ---: | ---: | ---: |
| Direct upstream body, including ICY | 868485 | 51 | 51 |
| Direct upstream after ICY removal | 868352 | 0 | 0 |
| Body through running device proxy | 786432 | 46 | 46 |
| Same proxy body after ICY removal | 786321 | 0 | 0 |

The corrected captures' complete ADTS frames also decode with FFmpeg without
errors. Finite network captures end mid-frame: only the incomplete final ADTS
frame was excluded for that check (579 and 397 bytes respectively), not interior
errors. See `artifacts/audio-diagnostics/bitstream/ffmpeg-validation.json`.

The actual native FIFO/ICY filter was compiled and exercised with 127/4096-byte
feeds and both normal and wraparound starting offsets. All four outputs were
byte-identical to independently stripped audio. The desktop FDK matrix tests
17/127/4096/8192-byte feeds and partial contiguous reads at ring boundaries;
clean audio has no sync/corrupt errors, while ICY-containing input reproduces
them. The finite-file harness does not assert complete decoder tail draining;
frame-count differences at EOF are not evidence of duplicate/lost input bytes.

This establishes a reproducible **ICY body/header mismatch** on the observed
proxy path, sufficient to reproduce the warnings independently of device CPU
or real-time scheduling. It does not yet identify the precise upstream/proxy
header-loss branch or prove all audible interruptions have this cause. Native
same-connection ingress capture and a controlled header-preservation comparison
remain required. No decoder, recovery, concealment, priorities or buffer sizes
were changed, and no speculative AAC fix is deployed.

## Decoder identity, codes and ownership

The reproducible SDK source is fdk-aac 2.0.3; its header is
`libAACdec/include/aacdecoder_lib.h`. Actual device GetLibInfo reports AAC Decoder
3.2.0, MPEG Transport 3.0.0, and SBR 3.1.0, built November 3, 2026. Package version
and module versions are different namespaces. A precise vendor source commit
cannot be proven from the installed ELF alone; the copied actual binary was
therefore replayed directly as well as building the matching SDK source.

| Code | Header symbol | Meaning |
| --- | --- | --- |
| 0x1001 | AAC_DEC_TRANSPORT_SYNC_ERROR | Transport synchronization failed; PCM invalid |
| 0x4002 | AAC_DEC_PARSE_ERROR | Bitstream parsing failed |
| 0x4004 | AAC_DEC_DECODE_FRAME_ERROR | Parsed value outside its valid range |
| 0x4006 | AAC_DEC_INVALID_CODE_BOOK | Invalid signalled codebook |
| 0x400A | AAC_DEC_UNSUPPORTED_GAIN_CONTROL_DATA | Unsupported gain control data |
| 0x400B | AAC_DEC_UNSUPPORTED_SBA | Unsupported SBA in BSAC |
| 0x400C | AAC_DEC_TNS_READ_ERROR | TNS data parsing failed |

These errors can follow non-audio bytes disrupting transport alignment; an
unsupported-feature code alone does not establish that the station really uses
that feature. `0x1002` is normal need-more-input for a partial frame.

SqueezePlay extracts at most 4096 contiguous bytes from the compressed FIFO;
wraparound may yield a shorter read. `aacDecoder_Fill` accepts bytes into its
internal transport buffer and decreases `bytesValid`. Its transport layer uses
`bufferSize - bytesValid` as the input offset, so the caller retains the base
pointer while unaccepted bytes remain. Only after `bytesValid == 0` is that
block replaced. ADTS frame boundaries need not match network/FIFO read boundaries.
`sync error 4096 0` prints the supplied block size and remaining unaccepted bytes:
FDK accepted all 4096 bytes but could not synchronize transport. It is not a
4096-frame PCM loss count or the numeric error code 4096.

Native transport uses TT_MP4_ADTS. A sync failure returns without valid PCM;
decode-class failures follow the existing additional AACDEC_CONCEAL call before
PCM conversion and queuing. This existing ordering is preserved in the harness
and instrumented build, including concealment method 0 and stereo output limit.
The native HTTP headers callback precedes body feeding; StreamPlayer's headers
handler enables the existing ICY filter when it receives `icy-metaint`.

## Opt-in bounded simultaneous capture

Capture is disabled by default. At a future planned startup, opt in with
`SB_AUDIO_CAPTURE_READY=1` for the capture-capable sbproxy and Jive binaries.
Private 0700 diagnostics directories and 0600 fixed files are required. Storage
is mapped, touched and locked during normal initialization; failure leaves the
stage unavailable. Real-time hooks only copy bounded payloads and publish records;
they do not allocate, lock a mutex, wait, or access the filesystem.

There are three stages: proxy upstream body, successfully forwarded proxy body,
and AAC ADTS decoder ingress. Each has 96 fixed records of at most 4096 payload
bytes, a 396704-byte region, and a 393216-byte payload ceiling. Three regions
plus control use 1190144 bytes of storage, shared between participating processes;
the proxy maps two regions and Jive one. Mapped/shared RSS is not additive unique
RAM. Capture stops recording at capacity or the configured maximum 30 seconds.
Header records share the upstream region's bound. Normal telemetry is separate.
HLS/MP4 decoder ingress capture is not supported by these hooks.

After activation, use a trusted SSH key/known-host entry (or SB_SSH_PASSWORD):

```sh
python tools/audio-diagnostics/capture_stream.py --host 192.168.1.83 \
  --seconds 10 --output captures/p3-aac
```

The tool checks producer PID/start identity, ABI, permissions and bounds, refuses
an already armed capture, and disarms on completion/failure. Arm before selecting
the intended stream to obtain headers and offset-zero alignment. It never
restarts producers. Missing files mean hooks are inactive, not measured-empty.
Raw `.sbcapture` files and manifest retain connection/session IDs, monotonic
timestamps, byte offsets, redacted response headers, capacity flags and hashes.
Compare aligned overlapping bytes, not independent live connections:

```sh
python tools/audio-diagnostics/compare_payloads.py --help
python tools/audio-diagnostics/replay_matrix.py --help
```

Only specify an ICY interval when established by that connection's headers and
offset-zero phase. Decoder-ingress offsets have a different origin and exclude
metadata when filtering is enabled. Captures contain broadcast audio; handle
them privately. They are not bundled in normal firmware packages or reports.

Build the desktop replay against the matching FDK library:

```sh
cc -std=c99 tests/audio/fdk_replay.c $(pkg-config --cflags --libs fdk-aac) -lm -o fdk-replay
./fdk-replay clean-adts.aac 4096
./fdk-replay clean-adts.aac 127 3145728 3145721
ffmpeg -v error -f aac -i complete-adts.aac -f null -
```

Use the SDK version, not an arbitrary installed FDK release, and retain its build
identity. See the JSON evidence for exact inputs/hashes and the source FIFO test
in `tests/audio/native_icy.c`.

## Validation and remaining qualification

Nine host suites passed: API/auth/marks, ring, frontend, integrity, installer,
redaction, proxy/control, bounded capture and legacy ABI compatibility. Native
Baby/Fab4 builds and package verification passed. Browser DOM checks on the real
Baby confirm eight charts, no JavaScript exceptions, decoder overlays off and
polling stopped after navigation; these checks take no screenshots.

Short actual-device CPU/RSS/memory/export observations are retained under
`artifacts/audio-diagnostics/baby-live/overhead-ui/`. Every phase includes the
same 1 Hz SSH observer. User browser activity was not forcibly disabled, the
station was not changed remotely, and these observations cannot isolate native
instrumentation overhead or replace an extended listening test. Diagnostics-
disabled comparison was not executed: it needs producer reinitialization, which
was excluded from this deployment. Native capture overhead on hardware is also
unmeasured because those hooks have not been activated. Fab4, CPU/network stress,
static/scrolling comparisons and extended continuous playback remain outstanding.

The recorded short observations were during MP3 playback. They include the
observer, and package-transfer activity overlapped part of the campaign. These
are observed values under that workload, **not an isolated overhead comparison**:

| Browser/export phase | Mean system CPU | Mean web process CPU | Minimum free KiB | Output underrun counter increase |
| --- | ---: | ---: | ---: | ---: |
| Disconnected | 83.16% | 8.80% | 2756 | 0 |
| Other page | 82.29% | 9.11% | 2548 | 1 |
| Diagnostics page | 90.27% | 16.38% | 1436 | 1 |
| Diagnostics page plus export | 92.16% | 21.94% | 2912 | 2 |

The measured export request took 7.62 seconds. These results do not meet a
no-new-underrun qualification criterion and do not establish which workload
caused the increments. Keep the raw samples/reports when repeating an isolated
campaign. In particular, no claim of negligible polling/export overhead is made.

Live polling no longer reads/serializes report-only build/system/log context on
every request. Full context is still collected for report export. Bounded history,
events, user marks, source/thread tables and capture limits prevent growth with
playback duration. Do not infer audible stability merely from zero output XRUNs:
decoder concealment/dropouts can occur while the PCM ring remains populated.

## Later qualification updates

Deployment status above records an earlier update. See [PCM investigation](PCM_STALL_INVESTIGATION.md) for the subsequent failed native activation and rollback/quarantine, and [periodic ICY investigation](ICY_PERIODIC_CORRUPTION.md) for confirmed offline header-loss causality and the prepared, undeployed proxy fix. No physical device was contacted during the latter investigation.
