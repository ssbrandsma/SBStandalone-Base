# Web Terminal WP2 + WP3: production integration

Implementation and host validation: 22 November 2026. Version remains 0.7.5.
This is a private validation candidate, not a published release. No physical device
was contacted, installed, rebooted, or reconfigured for this task.

## 1. Architecture

The existing Mongoose 7.17 server owns the terminal routes on its existing
HTTPS listener and wolfSSL identity. There is no additional listener or daemon.
Both ordinary and Network Music webserver variants use the same module.
`System → Terminal` opens a dedicated local xterm page.

After paired HTTPS authorization, the browser obtains a five-second single-use
attachment nonce. Its WSS subprotocol carries the nonce, never credentials or a
query-string token. The first WSS message supplies fresh Linux credentials.
The server creates one inherited AF_UNIX SOCK_SEQPACKET channel and one temporary
launcher thread. The thread starts the fixed sibling `sb-terminal-helper` and
waits for that specific child. Authentication and PTY operations run outside
the Mongoose thread. The helper has no listening socket or setuid bit.

The WP1 framing, PTY loop, backpressure and session cleanup are adapted directly,
not replaced by a second transport design. Production private framing uses
SBT2 to distinguish the authentication/control additions. WP1 remains intact.

## 2. Changed files

Production additions:

- `native/sbterminal/{CMakeLists.txt,account.c,account.h,helper.c,lifecycle.h,policy.h,protocol.h}`
- `native/sbwebserver/src/{terminal.c,terminal.h}`
- `native/sbwebserver/web/{terminal.html,terminal.js,terminal.css,terminal-xterm.js,terminal-xterm.css,terminal-fit.js,XTERM-LICENSE,XTERM-FIT-LICENSE}`

Integration changes:

- `CMakeLists.txt`, `native/sbwebserver/CMakeLists.txt`, `tests/CMakeLists.txt`
- `native/sbwebserver/src/{auth.c,auth.h,settings.c,settings.h,firmware.c,firmware.h,http_server.c,portal.c}`
- `native/sbwebserver/web/index.html`, `web/css/style.css`, `web/js/secure.js`
- `applet/InstallerTransaction.lua`, `applet/StandaloneBaseApplet.lua`
- `scripts/{build-arm.sh,build-music-session-arm.sh,verify-arm.sh,verify-release.py,deploy_dist.py}`
- `packaging/build-package.sh`

Tests: `tests/terminal/{test_terminal.py,run_isolated.py,measure.py,artifact_sizes.py,test_browser.py,serve_browser.py}`.
Regression fixture updates: `tests/music/test_music_idle_fence.lua`,
`tests/music/test_firmware_ownership.py`, `tests/upnp/test_network_profile.lua`
add the current firmware logging and `/proc` directory stubs; no production
Spotify or UPnP behavior is changed by those fixture updates.
Evidence: this report, the adjacent WP2/WP3 measurements JSON and evidence folder.
Other pre-existing working-tree changes are not attributed to this task.

`portal.c` and pairing TTL overrides are guarded by `SB_TERMINAL_TESTING` and
exist solely to constrain host fixtures to loopback and test expiry. Production
packages are checked for absence of every `SB_TERMINAL_TEST_` marker.

## 3. Linux authentication

The adapter implements the verified SqueezeOS local-files login policy. The
firmware inspection from WP0/WP1 established BusyBox login, local passwd/group/
shadow databases, and no PAM login policy. Reusing interactive BusyBox `login`
would lack a reliable explicit success/identity channel and invite prompt
parsing; the native adapter instead reports successful exec through a CLOEXEC
pipe. It never treats prompt output as proof.

Availability requires a root-controlled SqueezeOS version file, passwd file,
BusyBox login symlink, and a compatible files-only NSS policy. PAM hosts and
other NSS policies fail closed. Missing NSS configuration uses the SqueezeOS
local-files default. Unsupported device policies must remain disabled.

`getpwnam_r`, optional `getspnam_r`, and `crypt_r` check the existing account.
The adapter rejects unknown, empty, locked, expired, password-expired and
must-change accounts. It supports the musl DES, MD5-crypt, SHA256-crypt and
SHA512-crypt forms; explicit SHA rounds are limited to 1,000–100,000. Unsupported
hashes fail closed. No hashes or credentials are returned to the browser.
Non-root login obeys `/etc/nologin`. The approved executable shell must be
root-owned, executable, not group/world writable, and listed in a trusted
`/etc/shells` when that file exists. Without it, only `/bin/sh` or `/bin/ash`
is accepted. Root login additionally obeys an existing `/etc/securetty` list
for the allocated PTY. No system policy file is edited.

Each helper accepts one credential packet, with username ≤64 and password
≤512 bytes, waits at most 15 seconds, and bounds crypt computation by alarm.
Passwords travel only inside TLS and the inherited private IPC, not argv,
environment, URL, log or persistent storage. Credential buffers are erased.
Five failed logins trigger a 60-second global cooldown; attachment attempts
are also limited to 30 per minute. Generic denials avoid explicit disclosure
of account existence; lookup/crypt failure timing is not uniform across account
classes and remains an audit consideration.

## 4. Root and identity

Root is disabled independently by default. When explicitly permitted, account
`root` with valid credentials obtains UID/GID 0 and the account-approved shell
(BusyBox ash through `/bin/sh` on the target). Other UID-0 names are rejected.
Pairing never substitutes for the password.

Non-root sessions call `initgroups`, `setgid`, `setuid`, verify real/effective
IDs, and enter the account home directory before exec. Failures never report
Connected or fall back to root. Environment is limited to account identity,
home, shell, fixed PATH, TERM=xterm, LANG=C, HISTFILE=/dev/null and HISTSIZE=0.
User startup files may intentionally override shell history behavior; Base
does not record terminal input/output. Existing su/sudo may operate according
to device policy. No sudo, account, password or SSH changes are installed.

`sbwebserver` still runs as root. The helper narrows process management but
does **not** provide full privilege isolation from a compromised webserver.

## 5. HTTPS/WSS and exposure

Terminal assets, APIs and aliases require actual TLS, including loopback.
Forwarding headers and internal capabilities do not bypass this check.
Secure pairing serials, expiry and revocation use the existing session store.
No raw cookie is retained by terminal session state.

Writes and upgrades require a unique exact HTTPS Origin matching the validated
Host. Null, missing, duplicate, malformed and foreign Origins are rejected.
Upgrade validation includes GET, HTTP/1.1, Connection/Upgrade, version 13,
16-byte decoded key, no body, expected subprotocols and no query string.
Compression is never negotiated; the ordinary Chrome offer is accepted but
declined. Headers/body/frames have explicit limits. HTTP receives 426.

Default access is limited to TLS loopback and direct active Ethernet/Wi-Fi
subnets. VPN and other routed peers are not implicitly included. Enabling
`allow_remote` permits access through all reachable HTTPS management interfaces
subject to the same pairing and Linux authentication. It does not change
firewall rules. This subnet check is not a replacement for network isolation.

The existing paired writable-administrator convention governs policy changes;
Base has no separate role database. Maintenance, backup, read-only management
and firmware preparation/handoff block admission and revoke an active shell.
Settings names now reject CR/LF, preventing settings-file injection through
the older generic settings route.

## 6. PTY, limits and lifecycle

The helper guardian owns an inner session supervisor and one authenticated
shell. It creates a real PTY, sets controlling terminal/session and slave
ownership/mode, then starts the account shell. READY follows confirmed exec.
The transport carries binary/UTF-8 bytes, explicit resize and actual exit status.

Limits are one pending/active session, 32 KiB private input queue, 4 KiB IPC
payload, 8 KiB accepted WebSocket message, 12 KiB receive guard, and 64 KiB
WebSocket output high-water mark plus one bounded packet. Four output packets
are processed per event tick. Input pauses at 8 KiB and resumes below 4 KiB;
stalled input/output deadlines are five/two seconds. Browser scrollback is
500 lines; display pending output is capped at 256 KiB. There is no output file.

Pre-auth is 15 seconds; idle defaults to 300 seconds and can be set to 30–900.
Hard lifetime is 30 minutes. Ping every five seconds requires pong within 15.
Session/policy revalidation is bounded to 250 ms. Disable, logout, revoke,
socket loss and shutdown terminate the private session and release resources.
UI retry waits for supervisor cleanup, preventing a false busy error immediately
after denied authentication. There is no reconnect/reattach to an old shell.

Cleanup signals only recorded terminal process groups and kernel-confirmed
session members. The leader is held unreaped while identifying its session,
then children are reaped. Guardian and worker use parent-death signals;
subreaping is optional on newer kernels, not a required legacy-kernel feature.
The global webserver never installs a process-wide subreaper or wait(-1).

Deliberately daemonized/detached commands, especially root commands, cannot be
perfectly contained by a legacy 2.6 kernel. This feature is an administrative
shell, not a sandbox. Device init behavior and abrupt-crash cleanup need hardware
confirmation; hostile root can also deliberately defeat supervision.

## 7. Browser evidence

Pinned local xterm.js 6.0.0 and fit addon 0.11.0 retain their MIT notices.
The dedicated page has a self-only script CSP, no framing, no CDN and no HTML
interpretation of terminal output. OSC title, hyperlink and clipboard handlers
0/1/2/8/52 are disabled. No link/clipboard addon is loaded.

Actual Chrome against the production HTTPS/WSS handler passed disabled-state,
denied password, password clearing, root login, top, vi editing, Ctrl+C,
viewport resize, paste, System navigation and disablement disconnect, without
page exceptions.
Synthetic accounts are supplied through an anonymous subprocess pipe only.
Screenshots and browser result JSON are in `web-terminal-wp2-wp3-evidence/`.
[Disabled page](web-terminal-wp2-wp3-evidence/terminal-disabled.png),
[authenticated root/top](web-terminal-wp2-wp3-evidence/terminal-root-top.png),
[vi](web-terminal-wp2-wp3-evidence/terminal-vi.png).
The test's unverified TLS context is only for its synthetic self-signed host
fixture; device acceptance must verify the complete fingerprint physically.

## 8. Builds and packaging

Private artifacts are under `.local/web-terminal-wp2/dist/`:
`StandaloneBase-0.7.5-baby.zip` and `StandaloneBase-0.7.5-fab4.zip`, with their
target XML and manifests. They are not uploaded to public feeds.
See the adjacent measurements/evidence for final hashes and verification.

| Target | ZIP bytes | Added terminal members + native growth | Compressed growth excluding ZIP headers |
| --- | ---: | ---: | ---: |
| Baby | 4,676,012 | 641,320 | 203,853 |
| Fab4 | 4,569,221 | 649,512 | 206,555 |

Exact hashes and component sizes are in
[release verification](web-terminal-wp2-wp3-evidence/release-verification.json)
and [artifact measurements](web-terminal-wp2-wp3-evidence/artifact-sizes.json).
The Baby whole ZIP grows 205,654 bytes against the saved previous crash-archive
candidate; this whole-package comparison also includes other accumulated work.

Builds use GCC 8.4 static musl, Baby ARMv5TE/ARM926 soft-float and Fab4
ARMv6/ARM1136 soft-float, with the existing wolfSSL portal library. Both normal
and music variants are built. The helper is installed mode 0755, never setuid.
Installer executable precreation, optional ELF qualification and startup chmod
include the helper while preserving compatibility with older packages.
The package includes frontend assets, notices and `terminal-defaults.json`.
Compiled persistent defaults are disabled/root false/remote false/idle 300;
the informational defaults file never overwrites existing settings.

Native helper compilation uses warnings-as-errors. Existing portal/yxml/common
warnings in the larger web build are recorded separately; they are not described
as a warning-free whole-repository build. Release verification checks ELF CPU,
static linkage, member bytes, modes, notices, defaults and test-hook exclusion.
WP1 fixture binaries are not packaged.

## 9. Automated validation

`tests/terminal/test_terminal.py` contains 18 integration cases. It uses root
only inside a private mount namespace, with synthetic chroot passwd/shadow,
groups, shell and application binaries. Real host accounts are unchanged.
The ordinary run excludes the music-only case; the music run exercises all 18.
Coverage includes wrong/unknown/empty/locked/expired/must-change/hash-policy
accounts, root permission, non-root groups/home, transition failure, rate limits,
pre-auth timeout/cancel, pairing expiry/revoke, Origin/upgrades/replay/singleton,
bad frames, Ctrl+C/D, UTF-8, resize, top/vi, exit status, worker crash, shutdown,
repeat cleanup and a 4 MiB music stream surviving terminal revocation.
An additional negative test makes shell and policy parent directories writable
and verifies denial. Parent-directory trust is checked for both the supplied
and canonical paths, not just the executable/file leaf.

`measure.py` additionally exercises a non-draining browser, an input flood of
up to 4 MiB against a stalled raw-mode PTY, its cleanup deadline, and abrupt
webserver death. The unchanged WP1
15 integration cases and private-protocol unit test pass.

CMake registers `terminal_normal` and `terminal_music`. The wrapper returns an
explicit skip (77) without root/private mount namespaces. Optional vi coverage
requires `--vi /path/to/vi`; it was supplied for the dedicated acceptance run
and actual Chrome test. Do not count unavailable vi as an automated success.

The broad run executed 163 CTest cases: 151 passed, 11 failed and one skipped.
Eight failures passed serial reruns (shared fixed ports/timing). The other three
were missing test-fixture log/lfs stubs and pass with those fixtures updated.
Thus all 162 runnable cases pass across the full run and targeted reruns; this
is not represented as a single clean parallel run. `upnp_vpn_interface` was
explicitly skipped by its existing environment prerequisite. HTTPS pairing,
VPN CRUD/telemetry, Radio, music resource ownership, firmware, backups, UPnP,
installer and terminal tests are covered. Logs are retained with the evidence.
Do not interpret passing terminal tests as hardware playback acceptance.

Reproduce on a Linux TLS test build:

```sh
cmake --build BUILD --target sb-terminal-helper-test sbwebserver_catalog_test sbwebserver_music_test
sudo python3 tests/terminal/run_isolated.py \
  --web BUILD/tests/sbwebserver_catalog_test \
  --helper BUILD/native/sbterminal/sb-terminal-helper-test \
  --assets "$PWD/native/sbwebserver/web" --vi /usr/bin/vi \
  --music BUILD/native/sbwebserver/sbwebserver_music_test
```

## 10. Measurements

`STANDALONE_BASE_WEB_TERMINAL_WP2_WP3_MEASUREMENTS.json` contains measured host
RSS, CPU, FDs, tree sizes, request timings and 1/10/50 KiB/s output runs.
RSS is Linux `/proc` RSS, not unique physical memory: summed tree RSS double
counts shared pages. CPU is webserver user+system ticks over wall time and
includes ordinary request work. Short concurrent-build samples are indicative,
not target performance guarantees.

The final host disabled fixture used 7,808 KiB RSS, one thread, five FDs and no
child. Active idle used 7,936 KiB web RSS, two threads, seven FDs and four
processes including helper/shell (13,056 KiB summed RSS). Active idle CPU was
about 2% of one host core. At 1/10/50 KiB/s, web CPU was 3.5/4.0/3.4%; concurrent
HTTPS request maxima were 9.9/7.8/7.4 ms. Slow-reader RSS went from 8,064 to
8,192 KiB while the worker closed; stalled-input RSS stayed 8,192 KiB and its
deadline released the session. That input attempt stopped at 1,871,872 bytes
due to backpressure. After cleanup there was one process/thread and five FDs;
RSS was 8,192 KiB, including retained allocator high-water memory. These are absolute
fixture measurements, not a pre/post baseline or predicted ARM memory usage.

The Baby helper is 95,000 bytes; ordinary web adds 20,484 bytes over its saved
pre-terminal binary and music web adds 16,384. The local frontend/notices total
approximately 498 KiB uncompressed; xterm dominates it. Whole-package and Fab4
sizes and compression deltas are in the artifact evidence. The expanded feature
is within the accepted approximate 550–700 KiB range. Compressed delivery costs
substantially less. There is no allocation of the 32 KiB session state or
launcher stack while disabled/inactive; existing 100 ms inactive polling stays
unchanged. ARM ELF section comparison measures 8,452 bytes of additional writable data/BSS in the ordinary build (8,448 BSS + 4 initialized data); this is distinct from resident-memory measurements. A separately built pre-terminal host RSS baseline was not measured.

## 11. Security controls

Essential controls are implemented now: disabled defaults; independent root/
remote policies; TLS-only routes; paired session plus fresh Linux account auth;
strict Origin/Host and attachment nonce; session lifetime/revoke; safe identity
transition and explicit exec acknowledgement; fixed helper path with owner/mode
checks; inherited IPC only; descriptor and core-dump hygiene; bounded buffers,
attempts and worker count; local assets/CSP; erased credential buffers; no
server recording, account changes or SSH/firewall changes.

This is not a completed independent security audit. Browser memory cannot
promise forensic erasure of JavaScript strings, root shells can intentionally
write secrets/history, and compromised root can bypass local file controls.

## 12. Remaining hardware questions

No target terminal session has been executed for WP2/WP3. Confirm on each exact
firmware: supported account policy and hash implementation, BusyBox ash login
behavior, supplementary groups, securetty absence/compatibility, devpts and
PTY ownership, old-kernel socket/pipe fallback, guardian cleanup/init reaping,
low-memory behavior, latency and simultaneous audio playback. ARM cross-builds
and host chroot tests do not establish these facts. Unsupported policy must
remain disabled rather than weaken authentication.

## 13. Controlled installation and rollback preparation

Separate authorization is required before device installation or restart.
Keep an SSH recovery path and verified previous complete package. Do not change
device passwords for this feature. Use a development Baby first, then Fab4.

Read-only prerequisites (do not print shadow/hash contents):

```sh
uname -a
cat /etc/squeezeos.version
readlink /bin/login
ls -l /bin/busybox /bin/sh /bin/ash /etc/passwd /etc/shadow /etc/group
test ! -e /etc/pam.d/login && test ! -e /etc/pam.conf
test ! -e /etc/nsswitch.conf || cat /etc/nsswitch.conf
test ! -e /etc/shells || cat /etc/shells
test ! -e /etc/securetty || cat /etc/securetty
mount | grep devpts
ls -ld /dev/pts /dev/ptmx
df -k
free
```

Confirm target from device metadata, CPU/kernel, readable local databases,
root-controlled binaries/configuration, mounted devpts and adequate free space.
Do not mount or modify anything during this inspection. Existing 9.0.x firmware
is the intended policy family; unrecognized firmware requires review.

Before install: verify candidate SHA-256 against evidence; securely back up
existing applet, settings, certificates and credentials without exporting them
to a public artifact. Retain previous installer rollback slot according to
the existing installer procedure. Install the correct Baby/Fab4 ZIP through the
qualified applet installer; activate only with separately approved restart.
Inspect ZIP and installed `sb-terminal-helper` mode 0755/root ownership.

Initial use: verify device HTTPS SHA-256 fingerprint physically, pair browser,
open System → Terminal and confirm disabled state. Enable while root and remote
remain unchecked. Test a pre-existing valid non-root account if available;
otherwise obtain explicit root-access approval and enable root. Enter the
existing Linux password directly into HTTPS, never a support conversation.
Check `id`, `pwd`, `stty size`, top/vi, Ctrl+C/D, disable/revoke and reconnect.
Test ordinary Radio, Spotify, Network Music and VPN concurrently, recording
memory/latency/audio observations. Keep remote access disabled initially.

Recovery: disable from a second paired HTTPS browser; that terminates the shell.
If UI is unavailable, use the existing approved SSH recovery path to set
`web_terminal_enabled=0`, `web_terminal_allow_root=0`, and
`web_terminal_allow_remote=0` in Base's existing settings file, preserving its
other entries/permissions, then restart the service only with approval.
For a binary failure, restore the verified previous full applet/package and
saved settings using the established installer rollback procedure, then perform
an approved restart. Do not delete credentials/certificates or format storage.
Device-specific paths and service commands must be established read-only first;
no unverified universal reboot or filesystem repair command is prescribed here.

## 14. Subsequent audit preparation

Review auth.c serial semantics; terminal.c routing, nonce/Origin and event-loop
ordering; helper/account policy and preexec failure paths; legacy process-group
identity races; input/output bounds; TLS/library pinning; xterm escape handlers;
installer mode/ELF checks; and root-controlled helper/shell path trust.
Fuzz HTTP upgrades, WS frames and private SBT2 packets; independently inspect
all production/test macro separation and assert no capability-only login path.
Repeat cleanup under PID reuse, low RAM and old kernel failure injection.
Threat-model a hostile paired browser, hostile output, remote peers and a
compromised root webserver separately. Preserve the explicit root-server and
detached-process limitations in any release assessment.
