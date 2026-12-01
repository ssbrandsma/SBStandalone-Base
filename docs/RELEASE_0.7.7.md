# Standalone Base 0.7.7

This production release includes the merged ICY header correction from PR #2
and retains the local 0.7.6 product integration for Baby, Fab4 and RG35XX H.

The proxy now stops Connection-token parsing at the header line boundary,
preserves comma delimiters when trimming whitespace, and handles repeated
Connection fields. ICY metadata headers reach SqueezePlay's existing filter,
resolving the reproduced periodic P3 AAC corruption while preserving metadata.
No decoder, concealment, buffer, priority or recovery change is included.

Packaging also stamps the network profile with the release version, matching
its compatibility metadata. Release verification rejects a stale profile version.
This corrects the startup rejection found while deploying 0.7.7 to Baby.

Audio Diagnostics remains on its separate engineering archive branch. These
packages contain no diagnostics runtime, instrumented Jive/ALSA or native capture
components and use the normal Community Firmware interfaces. The pre-existing
System Performance page and its local chart assets remain unchanged.

## Build and local artifacts

The repository's main branch is named master. Its pre-existing local 0.7.6
integration commit was preserved when merging GitHub's updated master.

Normal build entry points:

- sh scripts/build-release.sh baby
- sh scripts/build-release.sh fab4
- sh scripts/build-release.sh rg35xxh

The complete distribution is in dist, with verified build output retained in
build-package/0.7.7. Matching XML metadata, manifests and checksums identify each
platform package. The version and local catalog entries are updated to 0.7.7;
other applet catalog entries are preserved. No server upload, GitHub release or
device deployment is performed by these build commands.

See the accompanying release-verification and validation summaries for actual
build and test results. Offline verification does not imply new physical hardware
qualification. The ICY change itself was tested on Baby with official native
binaries, and the user confirmed that the recurring interruptions disappeared.

## Validation results

- Baby, Fab4 and RG35XX H release builds and package verification passed.
- Host regression suite: 169 passed, 0 failed (445.75 seconds).
- RG35XX H QEMU service and TLS compatibility smoke tests passed.
- ZIP integrity, architecture/dependency checks, executable permissions, metadata,
  catalog consistency and checksums passed for all three packages.
- Production packages were scanned for archived diagnostics runtime signatures.
- Initial build verification was offline; the deployment follow-up is below.

Deployment follow-up: the corrected Baby package and the independent Radio
underrun fix (`f339664`) were installed on 192.168.1.83. All 104 Base members,
the Radio source, running service binaries, official Jive/ALSA and preserved
configuration were verified. Web and playback API smoke checks returned 200;
the boot ID was unchanged. Two SqueezePlay restarts were required because the
first exposed the stale profile version. No reboot occurred. The corrected
packages differ only in the stamped profile; their release checks and three
profile/package regression tests pass. Listening, controlled starvation and
extended playback acceptance remain outstanding.

Detailed results: dist/StandaloneBase-0.7.7-validation.json and
build-package/0.7.7/host-tests.log. SHA256 checksums are in
dist/StandaloneBase-0.7.7-SHA256SUMS.txt.
