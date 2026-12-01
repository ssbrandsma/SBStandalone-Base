# Periodic AAC corruption: ICY investigation

## Conclusion and scope

**The 16,384-byte ICY mechanism is confirmed offline for the captured SR AAC
stream and the saved executable deployed on Baby.** The header parser drops
`icy-metaint`; the unchanged body then reaches AAC decoding without the required
ICY filter. Replaying that exact body through the actual device FDK library and
unchanged native AAC callback reproduces corruption followed by transport sync
errors at successive ICY boundaries. Preserving the header and using the existing
native ICY filter eliminates both, with identical PCM to an independently stripped
control. Encoded-media error cadence averages **409.530 ms**.

This explains the reported approximately 407 ms warning cadence without requiring
PCM underruns. FDK's existing concealment can supply PCM while corrupted encoded
input produces audible interruptions. It does **not** prove that every interruption
in the supplied hardware export has that cause: no same-connection capture from
the physical decoder ingress was obtained in this task, and no controlled listening
comparison was performed. The supplied 438/409 counts and wall-clock quantiles
are user-provided evidence, not numbers independently remeasured here.

**Neither device was contacted or changed. No deployment, service reload, reboot,
screenshot or playback control was performed.** In particular 192.168.1.230 was
untouched. All proxy executions and decoder/filter tests ran on the host/QEMU.
The current native quarantine remains in effect.

## Actual requests and response headers

Three parallel 1,048,576-byte captures were made from
`https://edge1.sr.se/p3-aac-320`, with the playback user agent, using verified host
TLS. `actual-response-headers.json` retains the full ordered response headers and
request headers, capture hashes, request mode and byte counts.

| Request | Status | Content-Type | icy-metaint | ICY body |
| --- | --- | --- | --- | --- |
| Header omitted | 200 | audio/aac | absent | none; clean ADTS |
| Icy-MetaData: 0 | 200 | audio/aac | absent | none; clean ADTS |
| Icy-MetaData: 1 | 200 | audio/aac | 16384 | present, 63 metadata blocks |

All responses advertised `icy-br: 280` and 48,000 Hz stereo. Parsing complete ADTS
frames measures **319,958.37 bit/s**, demonstrating why the advertised 280 must
not substitute for actual throughput. The metadata-enabled capture contains
1,048,576 HTTP body bytes and 1,048,417 audio bytes: 96 metadata bytes in its first
block and 63 length bytes. Even an empty metadata block inserts a non-audio byte.

Relevant actual order (other headers omitted here, retained in the JSON):

```http
Content-Type: audio/aac
icy-br: 280
Connection: Close
icy-metaint: 16384
Cache-Control: max-age=0, no-cache, no-store
Access-Control-Expose-Headers: Content-Type, icy-metaint, icy-br, ice-audio-info, icy-description, icy-genre, icy-name, icy-samplerate, icy-url
Connection: close
```

The observed live edge responses were **not chunked**. Captured raw HTTP wire
body bytes equal the HTTP library's returned body exactly. The clean stripped
stream consists of 1,228 complete ADTS frames plus a 660-byte incomplete final
frame; there is no interior framing discontinuity.

A separate short capture of `https://live1.sr.se/p3-aac-320` observed real 302
redirects to edge1 or edge2. The metadata request was retained, and the final
response included 16384 only when requested. Direct edge1 returned 200 without
a redirect. No offsets are compared across different live connections.

## Requests, forwarding and the exact defect

The saved deployed `StreamPlayer.active.lua` builds `Icy-MetaData: 1` into the
SqueezePlay HTTP request. sbproxy does not independently manufacture that header;
its ordinary compatibility path forwards the client's request headers. libcurl
follows redirects. The native/stock response callback runs before StandaloneRadio
examines the final headers. On a positive `icy-metaint`, StandaloneRadio calls
`Stream:icyMetaInterval(interval)`. Native streambuf then strips ICY before
`decode_aac.c` receives compressed bytes, including AAC despite an old comment
mentioning MP3. Starting a new stream resets its filter selection; a missing
positive interval leaves the normal byte path in place.

`connection_tokens()` returns a pointer into the complete stored HTTP header
block just after the first `Connection:`. The old `token_contains()` stops each
token at CR/LF, then advances **past** that boundary and continues into subsequent
headers. It reaches the comma-separated CORS expose list and falsely identifies
`icy-metaint` (and `icy-br` etc.) as hop-by-hop fields. `emit_headers()` consequently
removes those fields while forwarding the body unchanged. This is demonstrated
with the **actual saved deployed ARM executable**, MD5
`ce3c5a81cc1cbbfa7c918a851d21c224`, not just a model of its source.

The minimal patch terminates scanning at the Connection line boundary and keeps
the delimiter pointer separate from whitespace trimming. It changes no AAC,
concealment, buffering, playback priority or recovery code. A correctly stripped
body is not produced inside the proxy: the fix preserves enough information for
SqueezePlay's existing filter to do so.

## Exact aligned offsets and periodicity

The captured body begins at HTTP body offset zero. Offsets below are zero-based.
`FDK numTotalBytes` is a consumed-byte position reported by the real decoder after
an error, **not an exact offending-byte address**. It differs from the native
input read-end because FDK buffers input internally.

| ICY index | Raw length-byte offset | Audio bytes preceding | Corrupt return / FDK position | Sync return / FDK position |
| --- | ---: | ---: | --- | --- |
| 0 | 16,384 | 16,384 | 0x400C / 16,981 | 0x1001 / 16,982 |
| 1 | 32,865 | 32,768 | 0x4004 / 33,245 | 0x1001 / 33,246 |
| 2 | 49,250 | 49,152 | 0x4004 / 49,448 | 0x1001 / 49,449 |
| 3 | 65,635 | 65,536 | 0x4002 / 65,750 | 0x1001 / 65,751 |

All 62 corruption/sync pairs in the 4096-byte profile map one-to-one to ICY
boundaries 0 through 61. Sync-return positions lie 26?859 bytes after the
associated length byte. The final captured boundary is still buffered at finite
EOF in that profile; the harness deliberately preserves the native callback's
EOF handling rather than inventing tail output. Smaller feed profiles observe
63 pairs. Complete event lists and all boundary mappings are exported.

Parsed ADTS-frame media timestamps of the affected boundaries give a mean cadence
409.530 ms, median 405.333 ms, range 405.333?426.667 ms. The decoded PCM frame-counter
timeline gives the same cadence. These are **offline media timelines**, not QEMU
execution timing or reproduced hardware event wall-clock quantiles. The nominal
calculation is 409.6 ms; using the supplied measured 321.06 kbps gives 408.248 ms.
The supplied 8.57 ms warning-to-sync wall interval was not reproduced as a timing
measurement. The offline native callback does reproduce their order: corruption,
existing concealment call, then sync error.

The errors persist under 17-, 127- and 4096-byte extraction and both ordinary and
wraparound contiguous FIFO reads. Correctly stripped audio has zero sync/corrupt
errors in every profile and identical common PCM prefixes. This rules out a
necessary 4096-byte decoder-input boundary defect for this reproduction.

## Offline A/B results

The test uses the saved actual device `libfdk-aac.so.2`, MD5
`216d33016a66fb1b4c2996c84dda41ab`, under `qemu-arm -cpu arm926`. Module GetLibInfo
identifies AAC Decoder 3.2.0, MPEG Transport 3.0.0, SBR 3.1.0; package/SONAME
version is 2.0.3. The exact vendor source commit cannot be proven from its ELF.
Replaying the actual copied binary avoids substituting a desktop decoder.

The native AAC callback is included unchanged from matching revision
`031ea8c9d75d2230355df5c3317088ea85874611`; source hashes are checked before building.
Its real ADTS configuration, max stereo channels, concealment method 0,
Fill/Decode/additional-conceal ordering and output conversion are preserved.
Only error tracing, a file-based test input and a PCM test sink surround it.
The FIFO/ICY filter also compiles actual baseline code.

| Input chain, 4096-byte decoder extraction | Sync | Corrupt | PCM frames |
| --- | ---: | ---: | ---: |
| Direct upstream raw ICY body | 62 | 62 | 1,219,584 |
| Independently stripped same body | 0 | 0 | 1,220,608 |
| Metadata request omitted | 0 | 0 | 1,220,608 |
| Metadata request 0 | 0 | 0 | 1,220,608 |
| Deployed proxy ? native path, header lost | 62 | 62 | 1,219,584 |
| Corrected proxy ? existing native ICY filter | 0 | 0 | 1,220,608 |
| Corrected proxy body without required stripping, negative control | 62 | 62 | 1,219,584 |

The corrected ingress is byte-identical to independently stripped audio; their
full generated PCM hashes match. Deployed ingress is byte-identical to raw ICY;
its PCM and counts match the direct raw replay. The full PCM differs between the
raw and corrected paths. Cross-profile frame-count differences at finite EOF
are not interpreted as real playback frame loss: the harness does not force
tail draining, and a larger last input block leaves more FDK-buffered audio.

The proxy matrix ran 24 cases: both actual ARM proxy executables, request absent/
0/1, direct/redirected, plain/chunked. Every output body equalled the same upstream
fixture byte-for-byte; the old proxy lost the interval, the corrected proxy
preserved it. Chunked fixtures include arbitrary chunk boundaries, extensions and
a trailer. libcurl removed all transfer framing; Transfer-Encoding and Trailer
were not forwarded. Thus chunked framing is neither present on the measured live
response nor needed to reproduce the corruption. Eight actual native FIFO/filter
feed/wrap cases and 15 native decoder profiles passed. All 18 diagnostics, TLS,
HLS and artwork regression suites passed; see `regression-results.txt`.

## Fix candidate, deployment boundary and alternative

`artifacts/audio-diagnostics/icy-periodicity/sbproxy-icy-header-only.patch` is the
small independent source fix. An ARMv5 static proxy test candidate and its hashes
are alongside it. **Neither has been deployed.** The executable was built from
the current diagnostics tree; it is not asserted to differ from the saved deployed
executable only by the minimal patch. Before approving a physical replacement,
review that complete source/build provenance and the intended proxy-only update.
No quarantined Jive/ALSA payload is needed for this fix.

Omitting `Icy-MetaData` or requesting 0 is supported by this endpoint and gives
clean audio, but applying that globally would remove existing station metadata.
Preserving the header is the smaller generic behavior correction and retains
metadata functionality. No request-mode change has been made.

Any future deployment requires explicit approval. It should replace only
sbproxy after validating the approved payload/hash and preserving its known-good
backup. A proxy restart necessarily interrupts its current network stream;
it does not require rebooting or replacing Jive/ALSA. Roll back by restoring that
exact backup and restarting only the proxy. This procedure was **not executed**.
After approval, the remaining qualification is a controlled P3 AAC comparison,
new authenticated report, warning/PCM checks, listening and extended playback.
Do not infer physical-device stability or overhead qualification from QEMU tests.

## Reproduction

All commands below operate on the host. Programme bytes and PCM remain in
`.local/icy-periodicity`; content-free headers, hashes, events and summaries are
in `artifacts/audio-diagnostics/icy-periodicity`. No credentials are needed.

```sh
python3 tools/audio-diagnostics/icy_capture.py \
  --url https://edge1.sr.se/p3-aac-320 \
  --output .local/icy-periodicity/edge --bytes 1048576

# Requires matching SDK; SB_SQUEEZE_SDK_ENV and SB_ICY_BASELINE_TREE override paths.
bash tests/audio/build_icy_replay.sh

# Build only a host test candidate with the existing static ARM TLS profile.
bash tools/audio-diagnostics/build_icy_proxy_candidate.sh
# Retain a separate saved deployed executable; never overwrite it with the build.
python3 tests/audio/icy_proxy_replay.py \
  --captures .local/icy-periodicity/edge \
  --deployed-proxy .local/pcm-stall-deploy/sbproxy.before \
  --corrected-proxy .local/icy-periodicity/sbproxy-corrected-arm \
  --output .local/icy-periodicity/proxy-replay

python3 tools/audio-diagnostics/icy_replay.py \
  --captures .local/icy-periodicity/edge \
  --proxy-replay .local/icy-periodicity/proxy-replay \
  --decoder .local/icy-periodicity/icy-decoder-replay-arm \
  --icy-filter .local/icy-periodicity/native-icy-arm \
  --sysroot /home/sjoerd/squeeze_userbuild/sysroot \
  --device-lib .local/aac-investigation/device-lib \
  --output .local/icy-periodicity/decoder-replay

python3 tools/audio-diagnostics/icy_analyze.py \
  --capture .local/icy-periodicity/edge/metadata-1 \
  --decoder .local/icy-periodicity/decoder-replay \
  --output artifacts/audio-diagnostics/icy-periodicity
```

The analyzer checks sequential one-to-one metadata/error mapping. A newly captured
programme window can yield different error codes/counts, so inspect its new event
map rather than claiming the old counts. Saved manifests identify the exact tested
bytes and executables.
