# Standalone Base web terminal WP1: working host proof of concept

Date: 22 November 2026. Baseline: [WP0 audit](STANDALONE_BASE_WEB_TERMINAL_FEASIBILITY.md).

## 1. Outcome and WP2 decision

**GO for WP2 development, conditional on resolving the authentication and privilege-policy gates below. NO-GO for production terminal enablement or device deployment from this PoC.**

**VERIFIED:** A real unprivileged interactive shell works through the locally bundled xterm.js page in Chrome and through the vendored Mongoose 7.17 WebSocket transport. The final host suite passed **15 integration tests**, **one protocol unit test**, a real-browser acceptance script, root-refusal checks and the missing-build-guard check. Independent Baby and Fab4 static compile/link checks passed with `-Wall -Wextra -Werror -Wpedantic`, with zero compiler warnings. No ARM executable was run.

The PoC is a separate project under [`tools/web-terminal-poc`](../tools/web-terminal-poc/README.md). No production route, authentication adapter, web UI navigation, applet package or service configuration was added. No Squeezebox was contacted, modified, restarted or used to run a terminal in WP1. Existing uncommitted changes from earlier tasks were preserved.

**This is an implementation, not another feasibility-only result.** It allocates a PTY, starts `/bin/sh -i` as an existing non-root host identity, drives actual top/vi, transports binary data, handles signals/resizes, and tears down owned jobs. It does not claim to authenticate Linux users or isolate a production root administrator.

## 2. Components and actual execution path

| Component | Implemented responsibility |
|---|---|
| [`harness.c`](../tools/web-terminal-poc/harness.c) | Dedicated loopback Mongoose listener; fixture admission; strict upgrade/Origin/header checks; frame guard; one pending/active slot; bounded IPC/WS queues, timeouts and connection lifecycle |
| [`supervisor.c`](../tools/web-terminal-poc/supervisor.c) | No listener; inherited private IPC validation; real PTY allocation; session/controlling TTY; fixed unprivileged shell/environment; nonblocking PTY I/O; resize; job cleanup/reaping |
| [`protocol.h`](../tools/web-terminal-poc/protocol.h) | Versioned bounded private datagrams, endian helpers, truncation detection, non-root checks and inherited-FD scrubbing |
| [`lifecycle.h`](../tools/web-terminal-poc/lifecycle.h) | Kernel-confirmed terminal-session membership for normal foreground/background group cleanup; no global process kill |
| [`web/index.html`](../tools/web-terminal-poc/web/index.html), [`web/terminal.js`](../tools/web-terminal-poc/web/terminal.js) | Actual xterm display, keyboard/binary input, fit/resize, status, explicit disconnect and page-hide close |
| `web/vendor/` and [`fetch-assets.py`](../tools/web-terminal-poc/fetch-assets.py) | Pinned xterm 6.0.0 / fit 0.11.0, local CSS/JS, both MIT notices, SHA-256-verified reproducible fetching; no CDN or npm runtime |
| [`run.py`](../tools/web-terminal-poc/run.py) | Disposable host launcher, owner-only random fixture file, inherited token FD, bounded run lifetime and token removal |
| [`CMakeLists.txt`](../tools/web-terminal-poc/CMakeLists.txt), [`cross-check.sh`](../tools/web-terminal-poc/cross-check.sh) | Standalone host build/test and independent non-operational ARM link checks; absent from production build graph |

```mermaid
flowchart LR
    B[Local Chrome / xterm] -->|HTTP / WS, 127.0.0.1 only| M[Vendored Mongoose 7.17 harness]
    M --> G[Strict fixture + Origin + frame gates]
    G --> Q[Bounded nonblocking queues]
    Q -->|Private Unix SOCK_SEQPACKET| S[Executed unprivileged supervisor]
    S --> P[PTY master / controlling slave]
    P --> A[Fixed /bin/sh -i]
    A --> C[Actual top / vi / commands]
    L[Launcher thread: spawn and wait] --> S
```

### No blocking supervisor work in the Mongoose loop

The launcher thread owns socketpair creation, fork/exec, blocking `waitpid`, crash recovery and adopted-child reaping. Immediately after its multithreaded fork, the child performs only descriptor setup/close and `execve` into the fixed supervisor. Authentication, PTY setup and shell spawning do not happen in that fork child or in the Mongoose loop.

The separately executed, single-threaded supervisor validates its Unix seqpacket channel, scrubs inherited descriptors, disables core dumps, and waits for a versioned START. Only after admission/slot reservation does it allocate master/slave using `openpty`, fork, call `setsid`, acquire the slave with `TIOCSCTTY`, attach fd 0/1/2 and exec fixed `/bin/sh -i`. There is no `system`, `popen`, constructed command string, browser-provided executable, UID, environment or `sh -c` API. Interactive bytes naturally become shell input after the fixed shell starts.

The fixed environment supplies PATH, TERM=xterm, LANG=C.UTF-8, HOME=. and a fixture prompt. The shell keeps the already unprivileged host UID/GID; there is no setuid executable, root account login or credentials check. Both fixture processes require host `PR_SET_NO_NEW_PRIVS`, inherited by the shell, to block setuid/file-capability elevation. The validated host used existing UID/GID 65534 with supplementary groups cleared, without creating or modifying any account.

## 3. Protocol, limits and admission

### Private IPC

Each Unix `SOCK_SEQPACKET` datagram contains `SBT1`, an opcode, zero flags and a big-endian 16-bit payload length, followed by at most 4,096 bytes. Opcodes cover START, INPUT, RESIZE, CLOSE, OUTPUT, READY and foreground GROUP. RESIZE has exactly two big-endian 16-bit dimensions. Receivers reject truncated datagrams (`MSG_TRUNC`), wrong versions/flags, invalid types/lengths and excessive sizes. The supervisor has no TCP/Unix listening socket.

The input queue is 32 KiB in the harness and 32 KiB in the supervisor. The supervisor retains at most one pending output packet; it stops reading the PTY when IPC cannot drain. IPC socket send budgets are explicitly bounded. The event loop sends/receives at most four 4 KiB packets per tick. No PTY master is wrapped as a Mongoose socket or passed through `recv()`.

### WebSocket framing

HTTP admission requires exact Host, a present single same-origin Origin, fixed `/terminal` route, GET/HTTP1.1, no query/body, correct upgrade/version/key, a fixed subprotocol and the disposable cookie. Duplicate headers and transfer encodings are rejected. The fixture token is 32 random bytes encoded as 64 hex characters; it is supplied through an inherited FD and a local owner-only file, not argv, URLs or a log. A same-origin POST exchanges it for an HttpOnly SameSite=Strict fixture cookie. It is **not Linux authentication**, not reusable production authorization, and not shipped in any Base build.

WP1's transport is deliberately **HTTP/WS on loopback only**, not production HTTPS/WSS. That exception is confined to this separate fixture. WP2 must require actual TLS and existing paired secure sessions; it must not copy the fixture gate into production.

A protocol wrapper checks raw frames before the original Mongoose WS decoder unmasks/reassembles them. It requires FIN, masking, no RSV bits, permitted opcodes, canonical short lengths and at most 8,192 bytes. Fragmentation, 64-bit lengths, unknown opcodes and malformed controls are rejected. This is a deliberately restricted PoC protocol, not a complete generic WebSocket endpoint.

Chrome offers `permessage-deflate; client_max_window_bits` automatically. The fixture accepts that exact offer but **does not negotiate or enable compression**. RSV-marked/compressed frames still fail. Unknown extension offers fail. Initial testing caught the distinction between rejecting an offer and declining negotiation; the real browser test verified the corrected behavior.

Binary messages carry terminal bytes. Text controls are exactly `Rrrrccc` (decimal rows/columns, bounded to 2–300 / 2–500) or `close`. JSON command/UID/environment messages are invalid. Browser input is chunked at 4 KiB; terminal output is fed to xterm's byte API, never HTML. No terminal data or credentials are logged. Browser-side pending render/input queues also have caps and close on overload.

### Resource and lifetime policy

| Limit | Implemented value / behavior |
|---|---|
| Pending/active terminal | One total, held until process cleanup finishes |
| Accepted HTTP peers | Eight maximum, loopback IPv4 only |
| Open descriptors | 256 hard limit; unrelated inherited descriptors scrubbed before threads/exec |
| HTTP/header body policy | 4 KiB headers; only 0/64-byte fixture bodies; 5 s incomplete-request deadline |
| Mongoose receive allocation cap | 12 KiB with 1 KiB growth granularity |
| WS send high water | 64 KiB; reserve space before adding another packet |
| Input backpressure | Pause socket reads at 8 KiB queued; resume below 4 KiB; absolute queue cap 32 KiB |
| Output backpressure | Pause IPC reads, which backs up the supervisor and PTY; close after 2 s blocked |
| Blocked input | Close after 5 s |
| Socket buffers | Requested 16 KiB send/receive limits for accepted TCP peers, bounded IPC send buffers; kernels may double/account these values |
| Heartbeat/dead peer | Ping every 5 s; 15 s without pong closes |
| User inactivity / hard lifetime | 60 s / 5 min; pongs do not extend user inactivity |
| Stalled supervisor | Close private channel; force-kill owned supervisor after 2 s if necessary |

Excessive valid input already coalesced into a single network read can still hit the absolute queue cap and cause a fail-closed disconnect. The fixture does not silently discard terminal bytes.

## 4. Cleanup and ownership: what was proven

Normal shutdown stops input, closes the master/control channel, sends HUP/TERM to owned groups, escalates after 250 ms, and reaps owned children. `/proc/<pid>/stat` session IDs identify ordinary background groups as well as the foreground job, so a normal `sleep &` is included. Cleanup never uses shell-built kill commands, a global process-name match, or an arbitrary client PID.

The host harness and supervisor use Linux child-subreaper support to recover children after forced supervisor/server death. The supervisor also sets a parent-death signal and checks the parent race. The event loop does not block while cleanup runs. A stopped supervisor is force-killed after a deadline, and its known terminal session is cleaned by the launcher thread before the singleton is released.

**VERIFIED on the development host:** direct shell, foreground sleep, normal background sleep, killed supervisor, stopped supervisor and killed harness all released the tested processes; twenty reconnect cycles returned to the same descriptor count with no child/zombie leak. The FD assertion waits for the last `/stats` HTTP connection to close, rather than counting a transient diagnostics connection as a leaked descriptor.

**NOT GUARANTEED:** a malicious process that calls `setsid`, deliberately daemonizes outside the owned terminal session or otherwise abuses its OS user authority. WP1 does not provide a container or a root-shell sandbox. Host `no_new_privs` blocks setuid/file-capability elevation, but does not confine same-user filesystem/network access. The host's newer no-new-privileges/subreaper requirements and parent-death behavior must not be presented as proof of availability or equivalent orphan reaping on Baby/Fab4 Linux 2.6.26. The deliberate-root-detachment limitation from WP0 remains a production design gate.

## 5. Automated and browser acceptance results

Final host invocation: **15 tests passed in 26.963 s**, plus the protocol unit test. All ran with unprivileged shell/supervisor/harness processes. Compiler warnings are fatal in the standalone build.

| Acceptance | Test / result |
|---|---|
| Actual PTY, echo/pwd/ls, unchanged UID, controlling tty | `test_01_commands_and_controlling_terminal`: passed, `/proc` TTY field and fd checks included |
| Resize, foreground Ctrl+C, canonical Ctrl+D in cat and at shell prompt | `test_02_resize_interrupt_and_eof`: passed; `stty size` reported 37 × 111 |
| Full-screen applications | `test_03_fullscreen_top_and_vi`: actual top screen; vi alternate screen and verified scratch-file contents |
| One pending and one active admission limit | `test_04_singleton_and_disconnect_job_cleanup`: second request 409 in both states |
| Reconnect FD/child stability | `test_05_repeated_cycles`: twenty cycles, descriptor baseline restored, no owned children left |
| Ordinary background job | `test_05b_background_job_cleanup`: same-session processes gone after disconnect |
| Upgrade security | `test_06_upgrade_security`: absent/null/foreign/duplicate Origin, foreign Host, key/version/protocol errors, extension/body/transfer errors and missing cookie rejected |
| Malformed WS | `test_07_bad_frames`: unmasked, fragmented, unknown opcode, excessive declared sizes, invalid resize and command-shaped text rejected |
| Supervisor failure / stopped supervisor | `test_08_supervisor_crash`, `test_08b_stalled_supervisor_cleanup_deadline`: no tested children remain; slot reusable |
| Slow browser / bounded memory | `test_09_slow_browser_is_bounded`: producer blocked, bounded queues, timeout cleanup, bounded observed RSS growth |
| Controlled output | `test_10_rate_measurements`: exact expected byte counts at approximately 1/10/50 KiB/s |
| Binary input | `test_10b_binary_input_throughput`: all byte values transported in raw mode, 64 KiB digest verified |
| Harness crash | `test_11_harness_crash`: parent-death cleanup and host adopted-child reaping passed |
| Private IPC rejection | `test_12_private_ipc_validation`: wrong magic/flags/length and truncated/oversized START rejected without starting a PTY |
| Unit test | `private_protocol_unit`: header roundtrip, wrong version/flags/length, empty control and endian checks passed |
| Root / accidental production compilation | Both executables returned 77 as root; compiling harness without `SB_TERMINAL_HOST_POC` failed at explicit `#error` |

**Real browser:** Windows Chrome through WSL localhost forwarding loaded the actual local pinned xterm assets, entered a disposable fixture token, typed commands, displayed actual top, interrupted it with Ctrl+C, resized the viewport, edited/saved a scratch file in vi, and disconnected. The editor file contents were verified independently. No CSP bypass was used and no page-script errors occurred. This is not a mocked terminal/DOM-only test.

Sources: [`tests/test_poc.py`](../tools/web-terminal-poc/tests/test_poc.py), [`tests/test_protocol.c`](../tools/web-terminal-poc/tests/test_protocol.c), [`tests/test_browser.py`](../tools/web-terminal-poc/tests/test_browser.py). Browser screenshots and detailed local execution evidence are under `.local/web-terminal-wp1/`; the portable numeric snapshot is [WP1 measurements](STANDALONE_BASE_WEB_TERMINAL_WP1_MEASUREMENTS.json).

## 6. Independent Baby and Fab4 build/link results

SDK: existing `armv5-eabi--musl--stable-2020.02-2`, GCC 8.4.0 / Buildroot 2020.02. Each platform was compiled independently with static linking, soft float, `-marm`, `-Os`, section GC and warnings-as-errors.

| Artifact / check | Baby | Fab4 |
|---|---:|---:|
| ISA flags | `-march=armv5te -mtune=arm926ej-s` | `-march=armv6 -mtune=arm1136jf-s` |
| ELF CPU attributes | v5TEJ / 5TEJ | v6 / 6 |
| Stripped harness | 136,268 bytes | 136,268 bytes |
| Stripped supervisor | 54,036 bytes | 54,036 bytes |
| Minimal non-operational Mongoose HTTP baseline | 37,808 bytes | 37,808 bytes |
| Separate PTY/process ABI probe | 25,360 bytes | 25,360 bytes |
| Harness + supervisor − baseline | **152,496 bytes** | **152,496 bytes** |
| Extra dynamic libraries / interpreter | None; no DT_NEEDED or INTERP | None; no DT_NEEDED or INTERP |
| Compiler warnings | 0 | 0 |
| Target execution / deployment | **Not performed** | **Not performed** |

Equal lengths do not imply identical machine code: SHA-256 values differ by target. Harness hashes: Baby `98222d88fa4834aa0b6daff91d05c1c4bca128be26d298ae18e4b720e7e3c884`; Fab4 `59adfc12bad876b0dcae4af87f983ead84c8ac78f20b33160c9e17a48d523ea6`. The measurement JSON includes helper/probe hashes too.

`abi-check.c` retains real references to `openpty`, `forkpty`, `posix_openpt`, `grantpt`, `unlockpt`, `ptsname`, `setsid`, `ioctl`, `fork`, `execve`, `waitpid`, `poll` and `select`. Symbol checks verified all were linked. TTY ioctl constants were available. No new target libutil, SSH, PAM, crypto or HTTP framework was required; musl supplies these PTY functions. The existing host CMake may link its available libutil, but host `ldd` showed only libc and the normal dynamic loader for both native fixture executables.

**Structural safety:** cross-check builds define `SB_TERMINAL_POC_LINK_CHECK`; ARM executable mains immediately return 77. The actual implementation functions are retained by linker `-u` options for honest code-size/API checks. They are not production packages or ARM operational shell proofs. `baseline.c` and `abi-check.c` also have non-operational mains.

**Still UNVERIFIED on each platform:** mounted devpts/device permissions; old-kernel socket/PTY behavior; production musl/glibc account interaction; host-only no-new-privileges/subreaper guards and legacy alternatives; non-root identity availability; terminal application/Unicode behavior; performance and watchdog/audio impact. Compile success cannot resolve these.

## 7. Performance and storage measurements

Host: **Linux 6.6.87.2-microsoft-standard-WSL2, x86-64**, host GCC 13.3.0, dynamically linked glibc, non-root UID/GID 65534. Measurements below are **host results, not Baby/Fab4 performance estimates**. `/proc` CPU ticks were sampled at 100 Hz over short controlled windows; treat sub-percent differences as coarse results, not precise latency guarantees. Workload generator CPU and browser rendering CPU are not included in the three-process transport/shell CPU sum.

### Output and input

| Requested output | Verified payload | Elapsed | Payload throughput | Harness + supervisor + shell CPU |
|---|---:|---:|---:|---:|
| ~1 KiB/s | 2,040 bytes | 1.9995 s | ~1,020 B/s | 1 tick(s), ~0.50% of one host core |
| 10 KiB/s | 20,480 bytes | 1.9978 s | ~10,251 B/s | 2 tick(s), ~1.00% of one host core |
| 50 KiB/s | 102,400 bytes | 1.9995 s | ~51,214 B/s | 3 tick(s), ~1.50% of one host core |

The 1 KiB/s generator emits `floor(1024/10)` bytes per 100 ms; its exact two-second payload is 2,040, not 2,048. Each payload was counted and verified, not inferred from a configured rate.

Binary input: **65,536 bytes in 0.09823 s**, approximately **667,202 B/s**, intentionally paced in 4 KiB frames. The payload contains all 256 byte values, with the PTY in raw/no-echo mode; the receiver's SHA-256 matched. This is a paced functional throughput measurement, not a peak-device benchmark.

### CPU, memory and queues

- Connected-idle: **3 CPU ticks over 3.0049 s**, approximately **1.00% of one host core**, summed across harness/supervisor/shell. This uses the fixture's 5 ms manager tick and 20 ms supervisor poll; future production integration can reuse its existing tick schedule.
- Connected RSS snapshots: **2,176 KiB harness + 1,664 KiB supervisor + 1,792 KiB shell = 5,632 KiB** absolute host RSS. These include dynamic libc mappings/shared pages; RSS summation is not PSS or incremental private memory. Compared with the same harness without a terminal, the extra helper/shell RSS sum is about 3,456 KiB, not a measured target-device delta.
- Output worst high-water observation: **61,486 bytes** in the Mongoose send queue; configured cap 65,536. Slow-reader growth stayed under the test's 2 MiB RSS allowance, and the slow-reader session timed out and released its supervisor/shell.
- Receive queue observed peak: **4,096 bytes** during the binary-input test; configured receive cap 12,288. Input queue observed peak **4,104 bytes**, including private framing, below the 32 KiB cap.
- Twenty reconnect cycles restored the descriptor baseline after HTTP connections settled, and no owned child processes remained.
- Disabled production impact is **zero from WP1**, because production does not build, load or call this project. This does not measure the overhead of a future disabled production terminal module.

### Installed/storage accounting

| Component | Measured bytes |
|---|---:|
| Host harness, unstripped CMake executable | 110,904 |
| Host supervisor, unstripped CMake executable | 26,704 |
| ARM harness + helper, stripped | 190,304 per target |
| ARM incremental fixture over minimal HTTP baseline | 152,496 per target |
| Pinned vendor JS/CSS/notices | 499,660 |
| Complete local browser page + wrapper + vendor files | 503,124 |
| ARM full fixture binaries + browser assets | 693,428 |
| Baseline-subtracted native + browser assets | 655,620 |

The ABI probe/baseline are measurement artifacts, not runtime dependencies, and are excluded from those totals. No target BusyBox/shell size is counted as new storage. Asset hashes/versions match WP0; assets are raw local files, not CDN downloads at runtime. Compressed transfer/package sizes must not be substituted for installed logical file sizes or flash allocation.

**Deviation from WP0:** native size is within WP0's broad 50–180 KiB estimate but the supervisor is slightly above its narrower 15–50 KiB component estimate. Session-aware cleanup and standard libc directory/stdio parsing add retained code. Host active RSS is above WP0's planning estimate; dynamic x86-64 RSS includes shared libraries and must not be extrapolated to static ARM. The under-500 KB preference is **not achieved**. Production account authentication, TLS integration glue and any stronger containment may add further code; the baseline subtraction is an illustrative fixture measurement, not a promised exact `sbwebserver` binary delta.

## 8. Exact reproduction commands

Run these in a Linux/WSL POSIX shell from the repository root. The tested repository path was `/mnt/c/Projects/SBStandaloneBase/StandaloneBase`. No command below connects to a Radio/Touch.

```sh
repo=$PWD
python3 tools/web-terminal-poc/fetch-assets.py
cmake -S tools/web-terminal-poc -B /tmp/sb-terminal-wp1-build
cmake --build /tmp/sb-terminal-wp1-build -j2
ctest --test-dir /tmp/sb-terminal-wp1-build --output-on-failure
```

The host already had cc/cmake/Python/top. Because it had no vi, an editor was downloaded/extracted into a disposable host directory, without installing it:

```sh
mkdir -p /tmp/sb-terminal-wp1-host-tools
(cd /tmp/sb-terminal-wp1-host-tools && apt-get download vim-tiny && \
 dpkg-deb -x vim-tiny*.deb extracted)
```

Use an already installed host vi instead when available. Tests must run as a non-root identity. For this root-default WSL distribution, the existing nobody identity was used with supplementary groups cleared:

```sh
mkdir -p /tmp/sb-terminal-wp1-results
chown 65534:65534 /tmp/sb-terminal-wp1-results
setpriv --reuid=65534 --regid=65534 --clear-groups \
  python3 "$repo/tools/web-terminal-poc/tests/test_poc.py" \
  --build /tmp/sb-terminal-wp1-build \
  --web "$repo/tools/web-terminal-poc/web" \
  --vi /tmp/sb-terminal-wp1-host-tools/extracted/usr/bin/vim.tiny \
  --results /tmp/sb-terminal-wp1-results/tests.json
```

Independent target build/link checks:

```sh
ARM_TOOLCHAIN_DIR=/mnt/c/Projects/SBHttpsProxy/build/toolchains/armv5-eabi--musl--stable-2020.02-2 \
  sh tools/web-terminal-poc/cross-check.sh /tmp/sb-terminal-wp1-arm
```

For an actual browser session, keep this launcher running in another development shell with a fresh state directory:

```sh
setpriv --reuid=65534 --regid=65534 --clear-groups \
  python3 "$repo/tools/web-terminal-poc/run.py" \
  --build /tmp/sb-terminal-wp1-build \
  --state-dir /tmp/my-fresh-wp1-demo --port 19088 --seconds 300
```

Open the printed `http://127.0.0.1:19088/` locally and enter the owner-only fixture token from `/tmp/my-fresh-wp1-demo/fixture.token`; never enter a Linux password. Its value is intentionally absent from this report. The launcher removes it on exit. Chrome/Playwright is development-host tooling only. The actual Windows browser command, from the Windows repository root, is:

```powershell
python tools/web-terminal-poc/tests/test_browser.py `
  --url http://127.0.0.1:19088/ `
  --token-file \\wsl.localhost\SBVPNValidation\tmp\my-fresh-wp1-demo\fixture.token `
  --state-dir \\wsl.localhost\SBVPNValidation\tmp\my-fresh-wp1-demo `
  --output .local/web-terminal-wp1/browser --channel chrome
```

This requires existing development-host Python Playwright and Chrome. On Linux, supply ordinary Linux token/state paths and the installed browser channel. The validated final demo used a fresh directory and port 19089 to avoid reusing another fixture listener. All disposable listeners were shut down after acceptance.

## 9. Smallest future production integration proposal — NOT implemented

1. **Register the route after admission, not before it.** Add a terminal module to `native/sbwebserver/src/http_server.c` normal `/api/terminal/...` routing after the existing browser pairing gate. Header-stage handling for upgrades must independently repeat all required admission checks before any protocol switch; do not rely on the later gate if early hooks are used.
2. **Require HTTPS and strict Origin.** Require `c->is_tls` even for loopback; validate the secure paired session and exact present Origin/Host before `mg_ws_upgrade`. The current `auth_origin_ok` missing-Origin allowance and `auth_sensitive_transport` loopback exception are insufficient. Never accept HTTP/native-capability/fake fixture aliases. Reuse existing TLS termination/identity; add no listener or HTTP proxy.
3. **WP2 authentication boundary.** Replace fixture admission entirely with a reviewed local-account adapter and explicit auth-success result. A paired browser is not an authenticated OS user. Decide the existing-login vs system-account adapter, reject unacceptable empty/weak/shared account policy, and resolve the root-webserver privilege limitation. Do not ship `SB_TERMINAL_HOST_POC` or its token logic.
4. **Bind/revoke the session throughout its life.** Bind one pending/active terminal to one secure pairing identity plus one fresh OS authentication. Expose narrow auth identity/revocation state from `auth.c`, and end the connection on logout, revoke, expiry, certificate reset, feature disable, or maintenance policy conflict. WS frames do not pass through HTTP auth again.
5. **Execute the supervisor safely.** A small shared launcher can perform asynchronous fixed-path exec and targeted reaping outside the event loop. Preserve the fixed private protocol and FD allowlist; production must not inherit the PoC's fixed unprivileged-shell admission shortcut. Do not fork and run account lookup inside the music-enabled server's multithreaded child.
6. **Tick/event integration.** Add bounded WS/IPC drain and timeout hooks beside existing `mg_mgr_poll` work; use connection-owned state instead of fixture globals. Add explicit close/shutdown ownership hooks in `main.c`/server teardown. Retain pause/read high-water behavior and separate user-idle/heartbeat clocks. Revisit the portal's 60-second idle timeout for a real WSS session.
7. **Both server variants.** Add reviewed transport sources to ordinary and music-enabled CMake targets and both ARM build paths; the helper should be a shared artifact. Preserve music IPC rendezvous/reader-thread ownership and resource budgets. Do not duplicate an entire HTTP server inside the terminal helper.
8. **Disabled default and separate UI work.** Add an explicit disabled-default admin policy in settings; allocate no helper, PTY, queues or new thread while disabled. WP3 can add a minimal same-origin terminal document/navigation with local assets and a restrictive CSP. Explicitly add only approved assets/helper to package manifests after security gates pass; current WP1 paths remain excluded.

These changes are a proposal, not edits to production files. The PoC global singleton and fixture-owned subreaper strategy must not be pasted wholesale into a service that already owns firmware/image/music worker processes. In production, each owner must reap only its recorded children and avoid stealing another module's `waitpid` result.

## 10. Remaining blockers, limitations and rollback

- **P0 — authentication:** no Linux authentication is implemented. Exact firmware login/shadow/lock/expiry/hash policy and strong-credential requirements remain unresolved. No real credentials or password hashes were used in WP1.
- **P0 — privilege boundary:** a root Base webserver plus a root helper is not genuine privilege separation. Agree a reviewed boundary or explicitly accepted residual risk before production root access.
- **P0 — cleanup contract:** ordinary same-session jobs were proven on the host; deliberately detached/malicious root descendants cannot be guaranteed contained. Linux 2.6.26 subreaper absence/fallback and reaping by the device's init need a separate design and hardware test.
- **P1 — hardware:** all PTY, app and performance results are host-only. Independently validate devpts, account identity, signals, resize, fallback syscalls, audio and watchdog behavior on authorized Baby/Fab4 test devices later. Compilation is not hardware acceptance.
- **P1 — protocol/security qualification:** fragmentation is deliberately rejected; malformed-frame cases are tested but this is not a complete fuzz/security audit. Final protocol/session replay/rate limits and full Origin/TLS denial matrix belong to WP2/WP5.
- **P1 — budget:** native/browser footprint exceeds 500 KB before production auth; review an optional package or accept the budget. No security protection was removed to reduce size.
- **P1 — service ownership:** fixture-wide globals/subreaping must become explicit per-session/per-module ownership in production, preserving other worker lifecycles. Root commands can disrupt playback despite a bounded transport.
- **P2 — browsers/terminal fidelity:** actual acceptance used Chrome only; other supported browsers, mobile keys, UTF-8 width, paste and accessibility still need qualification. No guarantee of every application/terminfo combination.

Rollback is removal of the isolated `tools/web-terminal-poc` project and its local build/demo directories after owned processes stop. Production behavior, passwords, SSH, firmware and applet packages require no rollback because WP1 did not change them. Pinned third-party notices are retained. The root project's CMake, production source/build/package files and device services do not reference this fixture.

**Decision: GO to implement WP2 under the above gates; keep production terminal disabled and do not deploy the WP1 executables to a Squeezebox.**
