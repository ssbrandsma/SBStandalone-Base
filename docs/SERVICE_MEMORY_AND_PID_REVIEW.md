# Radio service status and Spotify startup review

20 November 2026, development Baby at 192.168.1.78, firmware 9.0.2 r17160,
recovered Base 0.7.3. This review does not qualify the experimental 0.7.5 runtime.

## Observed failure

Base, webserver, proxy and VPN manager remained running, but their RAM PID files
were absent. The installed status code treats a missing PID file as stopped.
It also forks a shell/grep for each liveness check. Jive's resident memory was
about 36 MB after almost four days of uptime. Logs repeatedly recorded shell
DNS probes failing with `Cannot allocate memory`. Base health and the portal
continued to respond successfully.

Spotify was in Manual mode with saved credentials. After the owner tried to
start it, the UI reported `Required runtime files are unavailable`. All five
installed helpers existed with executable permissions. Its RAM runtime directory
did not exist and /dev had ample free space. Installed prepareRuntime() starts
a shell from Jive to remove/create the runtime directory, copy helpers and
chmod them. Memory-sensitive shell creation is the leading explanation; no
syscall trace of the failed attempt was captured, so this is not a proven
missing-file or copy failure.

An explicitly approved Jive restart succeeded. Jive changed from PID1616 to
PID11535; free RAM increased from roughly 2 MB to 22 MB, and Base remained
healthy at 0.7.3. The old native processes survived and the PID files remained
absent. Subsequent SSH and network checks could not reach the Radio, so a
verified Spotify retry and on-device PID reconciliation could not complete.
No subsequent restart, package deployment or sysctl change was performed.

## Base source correction

StandaloneBaseApplet now reads bounded /proc cmdline files directly instead of
forking a shell for liveness. It checks the complete executable and expected
arguments, recovers a unique matching process when a PID is missing or stale,
and atomically restores its PID record when possible. A PID write failure does
not turn a healthy process into a stopped service. Multiple untracked matches
block another launch and require review. Stop uses the same verified identity.

Six host regression cases exercise the actual helpers with shell execution
disabled: valid PID, missing PID, stale/reused PID, wrong executable/arguments,
ambiguous duplicates, and failed PID-file writes. This correction is in source;
it has not been deployed to the Radio or incorporated into a rebuilt package.

## Spotify follow-up

The separate SBSpotifyConnect working tree already contains unrelated pending
changes; none were overwritten during this review. Its installed runtime
preparation has a generic error that masks shell-start, mkdir, copy and chmod
failures. The next correction should distinguish missing/non-executable source
helpers from resource failures and verify preparation through explicit results,
not shell exit status alone. Recoverable low-memory errors should preserve
credentials and avoid an unbounded retry loop on the Jive UI thread.

A durable startup design should use a small native process manager for runtime
preparation and child spawning, avoiding a fork of an expanded Jive address
space. Diagnose Jive memory growth separately; do not change overcommit policy,
drop caches, restart healthy native processes, or assume the Spotify error has
been fixed merely because the UI message is improved.

Private inspection evidence is in ignored .local/service-check-20261120/.

## Reconnection checkpoint

The owner subsequently confirmed Spotify works without a Last error and supplied
192.168.1.83. Reconnection used the previously trusted RSA key and verified the
same board serial before considering any writes. Uptime was about ten minutes,
showing a full boot occurred after the earlier Jive-only restart. Spotify's
supervisor, librespot and bridge were running; Base health remained 0.7.3.
All four Base PID records were already present and matched their processes.
No PID repair writes, service restarts or code deployment were needed. Recovery
supports a resource-sensitive failure, but does not prove the precise failed
syscall or why the original PID files disappeared.
