# Engineering archive: audio diagnostics

This branch is an engineering tool, not a production firmware dependency.
Production baseline: 517858370a70846e7f43ca75f898be587e9b9c0f (0.7.6).
All diagnostics development was uncommitted on that baseline. No intervening
product commits need cherry-picking. Existing unrelated 0.7.6 work is preserved.

Complete exact working files, generated candidates, quarantined payloads and
private fixtures are preserved outside Git at:
`C:/Projects/SBStandaloneBase/engineering-archives/audio-diagnostics-20261201`.
`base-files.json` inventories original byte hashes. Private captures, ELF files,
firmware images, package ZIPs, cookies, credentials and generated build outputs
are not committed. `.local` working fixtures remain at the original location.
Do not treat that private archive as a publishable source tree.

Native upstream used: squeezeplay 031ea8c9d75d2230355df5c3317088ea85874611.
The newer C:/Projects/squeezeos-squeezeplay public/9.0 checkout was inventoried;
it was not the SDK build source. All native experiments used independent baseline
and instrumented copies under /home/sjoerd/squeeze_userbuild in Ubuntu-24.04 WSL.
The SDK env is C:/Projects/squeeze_userbuild/env.sh; it selects GCC4.4 arm-2010q1,
the matching sysroot and source revision. Base static ARM toolchain/dependencies
are in C:/Projects/SBHttpsProxy and the existing build-proxy-tls/build-image-arm/
build-portal-tls prefixes. Their source and package hashes are recorded in build
manifests. No diagnostics branch is needed by a production build.

Reconstruction: check out this branch, follow scripts/build-audio-firmware.sh
and docs/audio-diagnostics/FIRMWARE_AND_QUALIFICATION.md, then run the native
callback/FIFO tests and tests/audio/build_icy_replay.sh. The periodic ICY report
contains exact capture/replay commands. Private fixtures are copied back from
the private archive only when replaying the historical exact bytes; fresh SR
captures are an alternative. Offline builds are not hardware qualification.

Failed native activation triggered watchdog reboots. Pre-update native binaries
were restored; current saved legacy ABI2 binaries still contain diagnostics.
Native Flow candidates remain quarantined. No automatic native installation or
watchdog changes are authorized by retaining this branch. The native quarantine
and platform staging gate must remain intact. Historical deployment receipts
are evidence, not a claim that the device is now pristine.

The recovery-latch defect is reproduced but unfixed. No recovery change belongs
in the clean ICY production fix. Audio Diagnostics includes 14 charts, bounded
history and events, process/thread counters, PCM/ALSA flow, capture/replay tools,
SlimProto and session hooks. All are excluded from the clean production branch.
The pre-existing regular System Performance page and its uPlot dependency are
production functionality and must be retained.
