# PCM consumption and telemetry investigation

## Deployment status and failed native activation

The new native Flow payload is **not qualified and must not be installed**.
Activation on Baby triggered watchdog reboots despite the no-reboot constraint.
The known-working Jive/ALSA and Base files were restored. Only the subsequent
collector and 14-chart web hotfix is active on 192.168.1.83; that hotfix did not
restart Jive/ALSA or reboot the device. Native Flow counters and three-stage
capture remain unavailable, explicitly labelled in the UI. No screenshots were
taken. 192.168.1.230 was not updated in this investigation. Fab4 has no hardware
qualification. Native packages are quarantined and staging is blocked.

## Findings from actual Baby observations

The read-only shared-memory probe (`tools/audio-diagnostics/fifo_snapshot.c`)
validates the matching FIFO ABI and owner, attaches SHM_RDONLY and makes bounded
stable reads. It neither changes playback nor supplies cumulative flow counters.
During P3 AAC, 30 observations over 29.030 seconds had identical read/write
positions (2,277,376 / 2,247,360), occupancy 3,497,984 bytes, and music elapsed
284,672 frames. State was 2 (UNDERRUN), with RUNNING and AUTOSTART clear.
The ALSA hardware pointer independently advanced at 48,000 frames/s. This confirms
software music FIFO consumption stopped while the hardware clock continued;
it does not establish audible output. NPO2 observations had advancing music
positions and elapsed clock even when occupancy was nearly full.

Stock Playback.lua pauses audio on output underrun. The deployed StreamPlayer
recovery function has a one-shot `audioUnderrunRecovered` latch. If another
underrun occurs before the recovery timer observes a healthy interval, the latch
suppresses subsequent resume attempts. An executable fixture of the **unchanged
actual deployed function** reproduces this control-flow defect under matching
vendor Lua/QEMU. This fixture is not a hardware measurement. Actual logs show
one resume, subsequent underruns with no resume, then watchdog reconnect.
The watchdog tracks incoming bytes; downstream backpressure eventually stops
those bytes and reconnect flushes/restarts the buffers without a station change.
No recovery logic was changed. A complete native caller trace remains required
before attributing every hardware stall to this latch.

Raw procfs CPU counters also exhibit impossible jumps: output PID/TID 836
advanced 3,535 ticks over 1,300 ms with CLK_TCK=100 on one CPU. Both process and
thread procfs views show the anomaly. `/proc/836/schedstat` is absent. The new
collector records the raw pair and marks utilization unavailable, without
clamping. Fixing elapsed-time accounting alone cannot repair kernel counter data.

## ICY response-header defect

The actual SR upstream reports `icy-metaint: 16384`, `icy-br: 280` and a CORS
expose-header list containing both names after `Connection: close`.
The proxy Connection-token parser traversed subsequent header lines and could
mistake CORS list entries for hop-by-hop fields, dropping ICY headers while
forwarding their interleaved body bytes. The source fix stops parsing at the
Connection line boundary and preserves the actual comma delimiter when trimming
whitespace. A regression fixture uses this header order and exact body comparison.
**This playback-affecting proxy fix is not deployed**. Earlier replay of the
actual device FDK library showed 46 sync errors on the captured proxy body and
zero after ICY removal. Same-connection native ingress capture and a controlled
hardware comparison remain outstanding; audible stutter is not fully qualified.

## Executed tests and outstanding qualification

Short KINK, NPO2 and P3 AAC hardware observations and self-contained reports are
under `artifacts/audio-diagnostics/pcm-stall/`. P3 MP3, controlled starvation,
CPU stress, static/scrolling UI comparison, the five-condition overhead campaign,
listening and extended playback were not completed in this pass. Independent
native counters passed controlled FIFO/callback tests, not hardware qualification.
Do not treat restored legacy telemetry as proof that the new Flow producers work.

To reproduce safely, select P3 AAC normally, open Audio Diagnostics, observe
compressed/PCM occupancy and output CPU, mark a stutter and export the report.
Run the read-only FIFO probe separately if pointer progression is needed; the
merged retained report includes its measurements and provenance. Do not install
the quarantined native payload. Use NPO2 or another working station to resume
normal listening. No reboot is required for the deployed collector/UI update.


## Confirmed defects and limits of the earlier evidence

The saved Baby report contains process CPU values exceeding one CPU, including
450% samples. Those are invalid measurements, not real utilization. The old
collector divided process/thread tick deltas by the interval between sampler
starts, although procfs observations occurred later, after variable native/event
collection work. There was no physical-capacity validation. Each observation now
has its own monotonic timestamp; PID/TID start ticks must match, regressions and
intervals below 50 ms are rejected, and impossible deltas become unavailable.
No values are clamped. The documented allowance is two ticks of quantization
plus 10% timing tolerance. A bounded 64-entry invalid-pair log exports the actual
tick/time pairs and reason; `invalid_cpu_sample_total` exposes overwrites.

The sampler also checks condition-variable clock selection and cannot collect
again before its monotonic deadline, including after spurious wakeups or a
condition-clock fallback. This prevents short catch-up samples. Aggregate CPU
samples with inconsistent total/idle deltas are unavailable. A measured zero
remains zero; it does not prove that ALSA is progressing. Decoder thread identity
is obtained from the native execution producer as well as its thread name.

The report's adjacent AAC sessions at 39857 and 39860 differ in codec spelling
(`AAC` versus `aac`) during station transition/acknowledgement. Codec comparison
is now case-insensitive, late codec discovery does not split a session, and
controller generation acknowledgement alone does not split it. A real codec
change or stop/new play still establishes a boundary.

The Lua SlimProto hook missed the real `NetworkThread` reason **inactivity
timeout**. It now counts that reason and socket `timeout`, distinguishing them
with decoder-source events 2301 and 2302. The separate `slimproto` source counts
Standalone Base transport startup/buffering/recovery/drain deadline failures,
including deadline arithmetic rejection. These are different timeout domains;
neither is a count of lost audio packets or every network disconnect. Existing
native-independent operation remains free of an LMS runtime dependency.

The earlier PCM occupancy is an observation at an instrumentation point. A live
output producer is not proof of a fresh FIFO snapshot, FIFO consumption or ALSA
acceptance. The new flow telemetry publishes a separate FIFO observation time.
When that snapshot is stale, current occupancy and its chart band are unavailable
even if the output loop still reports live state/recovery activity.

The 3497984-byte plateau leaves 30015 bytes free in the 3528000-byte allocation.
That is consistent with the decoder's existing output-space predicate refusing
another full output batch. This explains why error events and decoder CPU may
stop under backpressure; it does **not** establish why the consumer stopped, or
whether the plateau was still freshly observed. Absence of decoder errors during
that interval must not be interpreted as successful decoding.

## Independent measurements

Native telemetry ABI 3 remains readable alongside ABI 2. A separate version-1
flow region is added to each of `pcm`, `output`, `decoder`, `stream` and `mp3`.
The shared audio FIFO structure, buffer sizes, formats, thresholds, priorities,
FDK/libmad configuration, concealment and recovery branches are unchanged.

| Producer | Independent observations |
| --- | --- |
| PCM | Frames actually advanced through both normal and transition write paths; discarded frames; flush/rewind generation; locked FIFO positions, occupancy and native state |
| Output | FIFO frames consumed; explicit skip/discard frames; callbacks; planned silence; missing-PCM silence; locked positions/state/elapsed frame clock; observed producer totals and generation |
| ALSA output loop | Requested frames before each mmap commit/writei; actual positive return frames accepted; raw signed return; call duration; existing ALSA state, available/delay observations; open/recovery/lock/wait/write stage |
| Decoder | Actual worker TID, callbacks, execution/input-wait/PCM-backpressure/lock-wait state and restart generation |
| Stream | Body input and compressed FIFO consumption bytes; actual FIFO positions and flush/reconnect events |
| MP3 | Raw libmad recoverable/fatal return codes; warning/fatal/input/callback counters; ordinary ID3 and EOF guard handling remain excluded as before |

ALSA submitted/accepted frames include planned silence and the existing UI effects
mix, so they must not be equated with music FIFO consumption or audible content.
Recoverable libmad events (1100) and fatal events (1101) are separate from FDK
codes (1000). A libmad warning is not converted into a fabricated lost-frame count.

Under the existing FIFO lock, the consumer observes the producer's counters from
its separate read-only flow mapping. Between coherent consumer snapshots with
the same producer identity and FIFO generation, the checked identity is:

```
delta occupied frames = delta produced - delta consumed - delta explicit discarded
```

The API exposes `accounting_residual_frames`; zero means this identity balanced
for that observation pair. It is null on startup, generation/identity changes,
missing peer observations or stale FIFO snapshots. It is not a hardware clock
or an underrun assertion. Generations invalidate comparisons across flushes and
crossfade rewinds, rather than disguising them as normal consumption.

Existing callbacks are observed without allocating, taking a new lock, waiting,
performing file operations or issuing extra ALSA status queries. Regions are
created, mapped, touched and locked before real-time work. The native flow file
is 184 bytes per producer, occupying one locked page per region on these boards;
the output observer maps the same PCM page, not another copy. Publication has a
bounded sequence-protected snapshot and wrapping uint32 counters, extended by
the normal-priority collector per process identity. TID discovery occurs once
at the first runtime observation; the decoder publishes its actual worker TID.

The normal-priority sampler separately reads real `/proc/asound` playback status,
including hardware/application pointers, state, delay and available frames. It
discovers at most four playback subdevices within cards 0â€“3, PCM devices 0â€“3 and
subdevices 0â€“1. Missing kernel fields/devices remain unavailable. History's
hardware clock uses the first enumerated path, which is identified in the
report. Regressing hardware pointers invalidate the rate; wrap/reset is not
guessed. No real-time filesystem reads are introduced.

## Events and charts

The existing native event ring retains exact monotonic timestamps and producer
identity. New event meanings are:

| Code | Component/reason |
| --- | --- |
| 2101 / 2102 | PCM output end / flush |
| 2103 / 2104 | Transition skip rewind / crossfade rewind |
| 2110 / 2200 | Decoder restart generation / selected native codec |
| 2120 / 2221 | Compressed FIFO flush / stream connection generation |
| 2230 / 2231 | ALSA open/reinitialization / existing recovery action |
| 2240 / 2241 | Native playback state change / AAC decoder instance start |
| 2250 | Output observed a changed FIFO generation |
| 2301 / 2302 | Lua SlimProto inactivity / socket receive timeout |

`playback_generation` in native events is scoped to the originating component;
PCM and output share the observed PCM generation. Stream connections, decoder
instances and logical controller sessions have separate identities. A source
event-ring overwrite may lose a prior generation announcement, which is exposed
through the existing drop/overwrite counters. Do not equate unrelated generation
numbers across components.

Six synchronized charts extend the existing eight: PCM/ALSA/hardware frame rates,
compressed input/consumption rates, decoder/output execution stages, native
playback state bits, playback/hardware clock versus monotonic wall time, and
ALSA delay/available frames. Clock chart offsets are relative to the first
retained valid observation in each generation; raw counters remain in exports.
Reset/recovery/state events are overlaid without enabling dense decoder warnings.
The detailed table includes resets and separate raw FDK/libmad codes.

`pipeline_flow` exposes each metric's valid/stale/unavailable/unsupported state,
producer identity, snapshot freshness and failure reason. CPU entries also expose
observation time and failure reason. Negative historical values are unavailable,
not measured zero. Old native producers cannot supply the new flow fields.

The collector still samples at 1 Hz with 900 samples by default (15 nominal
minutes). Flow history adds 22 fixed numeric fields per sample. Client polling
is incremental at no faster than two seconds and stops on inactive/hidden pages;
sampling continues without the browser. History, producer/process/thread tables,
events, invalid CPU pairs and report buffers have fixed bounds. Payload capture
is opt-in and separate from ordinary reports.

## AAC capture and replay

The previous same-device-library replay proves that ICY bytes in the captured
P3 body can reproduce the synchronization/corruption warnings outside the device
and real-time scheduling. It does not establish a PCM-output stall. See
[the earlier bitstream evidence](AAC_INVESTIGATION_AND_UI.md).

The bounded capture now records redacted upstream response headers and the
headers actually forwarded, as well as independent proxy input/output body bytes
and native AAC decoder ingress. This makes the suspected ICY header mismatch
testable on the same connection. Audio MIME classification accepts HTTP optional
whitespace rather than requiring exactly one space after Content-Type.

Capture is off unless explicitly enabled at producer startup with
`SB_AUDIO_CAPTURE_READY=1`; it remains unarmed until the trusted SSH tool arms it.
Diagnostics-disabled initialization also disables capture. Native hooks enforce
the 30-second ceiling independently of the CLI. Each stage has 96 fixed records
and at most 393216 payload bytes; header records share that bound. The three
regions plus control total 1190144 file bytes, rounded to locked pages by the
kernel. No filesystem operations occur in decoder capture callbacks.

```sh
python tools/audio-diagnostics/capture_stream.py --host 192.168.1.83 \
  --seconds 10 --output captures/p3-aac
python tools/audio-diagnostics/compare_payloads.py upstream-body.bin proxy-body.bin
python tools/audio-diagnostics/compare_payloads.py proxy-body.bin decoder-ingress.bin \
  --icy-metaint 16384
```

Use the actual manifest group filenames. Specify ICY removal only when that
connection's headers and offset-zero phase establish the interval. Independent
live connections are not assumed byte-identical. Header records reduce the
available payload-record count. Payload captures remain private and are not
included automatically in firmware packages or normal JSON exports.

## Reproducible validation

Host suites cover identity/wrap/stale states, coherent independent FIFO accounting,
CPU invalid-pair rejection, minimum sampling intervals, codec-case session
deduplication, authentication/redaction, MIME accounting and capture/header bounds.
Native ARM tests exercise the actual producer and playback callback on Baby and
Fab4 builds, including normal/transition writes, wraparound, flush/end generations,
consumption, missing PCM and planned silence. Those controlled FIFO tests are not
ALSA hardware timing or listening qualification.

The read-only observer can select an **existing** preset without requesting any
framebuffer image. It never rewrites presets, restarts services or reboots:

```sh
python tools/audio-diagnostics/observe_pipeline.py --base-url http://192.168.1.83 \
  --cookie-file private-cookie.txt --preset 1 --expected-name KINK \
  --seconds 30 --output results/kink
```

On the inspected Baby, presets 1, 2 and 3 are KINK MP3, NPO 2 MP3 and P3 AAC.
P3 MP3 is not assigned to a preset. Select it normally, or assign an unused preset
yourself, then run the same observer. Existing preset selection uses the normal
authenticated input API with framebuffer mode `fb0` and never calls the frame
endpoint or requests BMP capture. Audible stability still requires listening.

For each stream, compare actual consumed/submitted/accepted/hardware frames per
second with the configured output rate after startup. Check residuals, generations,
planned/missing silence and raw decoder errors. For a stall, compare hardware
pointer progression, ALSA acceptance, FIFO consumption, decoder wait state and
native playback bits; the application-level word `playing` is insufficient.
Mark a real audible stutter and export immediately. Preserve logs, retained
history, CPU invalid-pair details and the capture manifest.

An isolated diagnostics-disabled baseline, physical Fab4 tests, listening tests,
CPU/network stress and extended playback remain separate qualification tasks.
Do not claim no diagnostics-induced underruns from host tests or short observations.
The older Baby at 192.168.1.230 runs 7.7.2 r9663: the 9.0.2 native payload must not
be installed there; its dashboard reports unsupported native measurements honestly.

## Follow-up: ICY mechanism confirmed offline

The later [periodic ICY investigation](ICY_PERIODIC_CORRUPTION.md) confirms the header-loss branch with the saved deployed ARM executable, reproduces 62 boundary-aligned error pairs using the actual device FDK library, and eliminates them with preserved headers plus the existing native ICY filter. Physical same-connection decoder-ingress capture and listening qualification remain outstanding. Neither device was contacted in that follow-up; no fix has been deployed.
