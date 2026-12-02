# Standalone Base 0.7.8

Catalog updates now notify both supported backend profiles. Earlier versions
updated the saved config but only looked for `sbbase.pid`; installations running
`sbbase-network` could keep serving old Applet Installer entries until a later
backend restart. This affected automatic GitHub checks, including the six-hour
refresh, as well as manual catalog updates.

The notifier checks both PID files and verifies the default target process's
first command-line argument before sending the existing SIGHUP catalog-reload
signal. Missing, malformed and stale unrelated PID files are ignored. An explicit
`SBBASE_PID_FILE` override retains its existing caller-selected behavior. The
backend, SqueezePlay and playback are not restarted by a catalog refresh.

This release retains the 0.7.7 ICY and stamped network-profile corrections.
Radio remains at 0.9.21. No audio decoder, output buffer, priority or recovery
behavior changes are included, and Audio Diagnostics is not part of production.

## Updating an affected older installation

Publishing a new release cannot reload the old backend's existing in-memory
catalog. To make the first upgrade visible without SSH:

1. In the device's web interface, open Applets and check for updates.
2. Wait for a successful refresh and confirm that Base 0.7.8 appears there.
3. Reboot after the refresh has completed, then reopen Applet Installer and
   install Base 0.7.8 using the normal installer.

A reboot before the download completes can reload the old saved catalog again.
Waiting six hours without reloading the old backend does not resolve its stale
in-memory listing. Once 0.7.8 is installed, subsequent successful catalog updates
automatically reach the running backend in either profile.

## Regression coverage

`catalog_reload_profiles` starts a real backend, merges new release metadata
through the production native merge code, and queries the live `jiveapplets`
protocol. It covers the standard and network process names, explicit PID-file
overrides, unrelated stale PID files and missing/invalid PID files. The process
must keep running and show the new version without any test-sent reload signal.

The original implementation fails the network-profile case: the saved catalog
contains 0.7.8 while the live installer continues returning 0.7.7. The corrected
implementation passes all three profile/override cases. This is a controlled
host regression, not hardware audio qualification.

## Release validation

- Baby, Fab4 and RG35XX H static builds passed architecture, dependency,
  permissions, source/member consistency, version/profile and QEMU core checks.
- The 170-test host run passed 169 tests. Its publication fixture still assumed
  two platforms; updating it to include RG35XX H restored that test. All seven
  catalog, installer-protocol and publication tests passed the targeted rerun.
- All four public package downloads matched their recorded hashes. XML checksum
  sidecars, public JSON and the bootstrap service's mounted config were verified.
- Six live installer queries across the three targets and stock four-part
  firmware version strings returned Base 0.7.8 and Radio 0.9.21.
- No physical Squeezebox deployment, service restart or reboot was performed
  for this release. The remote bootstrap service was reloaded for publication.
