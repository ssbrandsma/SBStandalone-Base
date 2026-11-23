# Standalone Base web terminal: WP0 feasibility and architecture audit

Date: 22 November 2026. Scope: Baby (ARMv5) and Fab4 (ARMv6), existing 0.7.5 working tree.

## 1. Executive summary and decision

**CONDITIONAL GO for WP1, confined to a host-side, unprivileged prototype and target build/link checks. NO-GO for enabling a production root terminal at this stage.**

**VERIFIED:** The existing native server terminates HTTPS itself, uses Mongoose 7.17, and vendors working WebSocket protocol APIs. A separate HTTP/TLS server is unnecessary. Neither a terminal route nor application WebSocket upgrade/stream handler currently exists. The ARM SDK exports the requested PTY/process APIs. Firmware source enables Unix98 PTYs for both platforms; a locally extracted Baby image contains BusyBox `ash`, `login`, `vi`, `top`, and a glibc runtime.

**INFERRED:** The smallest maintainable design is the existing Mongoose/WSS endpoint plus a bounded native terminal transport, an on-demand authentication/PTY supervisor, and locally bundled xterm.js. No device Node.js, Python, new listening port, or additional TLS engine is needed.

**UNVERIFIED:** Live `/dev/ptmx` and mounted devpts, exact account policy, console password acceptance, privilege transitions, teardown, and playback impact on either target. The previously authorized Baby at 192.168.1.83 timed out during this audit; no commands reached it. No Fab4 was available. Historical successful Baby SSH access is not a console-login test. Compilation or symbols do not prove runtime compatibility.

**BLOCKED for production:** A shared/weak root password is not strong authentication; HTTPS does not change that. Unmodified BusyBox login can accept empty passwords, and its exact firmware policy must be checked before choosing it as the authentication boundary. The current root webserver is not privilege-separated from a root helper. Absolute cleanup of arbitrary deliberately daemonized root commands cannot be promised on these legacy kernels without stronger process containment.

Measured xterm 6.0.0 + CSS + fit addon + notices occupy **499,660 bytes (487.95 KiB)** uncompressed. That nearly exhausts 500 KiB and leaves only 340 bytes under a decimal 500 KB target. Estimated complete integrated feature: **roughly 550–700 KiB installed**, not an established sub-500 KB solution. Compressed transfer/package size is a different measurement.

No terminal implementation, compilation of terminal code, operational web shell, device configuration change, package installation, deployment, service restart, authentication experiment, password/hash inspection, or private-key inspection was performed. Existing unrelated working-tree changes were left intact. Only this report and ignored local investigation/evidence files were created.

### Answers to the completion questions

| Question | Finding |
|---|---|
| Secure interactive terminal without a separate server? | **INFERRED yes**, using the existing TLS listener and Mongoose WS APIs, with new terminal-specific gates and bounded lifecycle code. Not currently implemented or security-validated. |
| Reuse Linux login safely? | **Conditional.** Reuse system accounts and authentication primitives. Direct `/bin/login` needs policy verification and additional controls; it is not automatically equivalent to SSH or sufficient by itself. |
| Full PTY on both platforms? | **Supported in firmware source and SDK; UNVERIFIED on hardware.** No target PTY was opened. |
| Smallest sound implementation? | Integrated WSS + one bounded native supervisor + existing shell/account database + maintained xterm assets. Avoid another server and SSH stack unless account-policy investigation changes the decision. |
| New dependencies/storage? | xterm JS/CSS and optional fit addon; libc PTY/process APIs already in SDK. Exact authentication library/link requirements remain a WP1/WP2 gate. Estimate above exceeds preferred size target. |
| Critical requirements? | Explicit enablement, paired HTTPS session plus Linux authentication, strict required Origin/Host validation, bounded one-use session attachment, rate limiting, no pre-auth shell, bounded queues, revocation and cleanup. |
| What to implement in WP1? | Unprivileged host-only PTY/WS harness, protocol/backpressure/resize/teardown tests, Baby/Fab4 link checks; no production terminal route or root login yet. See section 11. |

## 2. Verified current architecture

### Incoming request path

1. `StandaloneBaseApplet.lua` supervises native Base services; the package includes ordinary and music-enabled webserver variants. `main.c` parses port/config/web-root arguments. Music builds may first rendezvous with Base over Unix IPC. This is resource-sharing IPC, not an HTTPS proxy.
2. `http_server_run()` creates one `mg_mgr`, binds ordinary HTTP on `0.0.0.0:<port>`, and calls `portal_init()` with the same application event handler and server object. Typical device ports are HTTP 80 and HTTPS 443; a non-80 HTTP test listener does not automatically get HTTPS unless configured.
3. `portal_try_start()` validates/generates the device identity and creates a second Mongoose listener in the **same process and manager**. `portal_event(MG_EV_ACCEPT)` identifies its port and invokes `mg_tls_init()` on the accepted connection. ARM production links wolfSSL statically; CMake host builds use OpenSSL. TLS decrypts into the same HTTP parsing path, retaining `c->is_tls`.
4. Mongoose parses headers/body and emits `MG_EV_HTTP_HDRS` / `MG_EV_HTTP_MSG`. `fn()` handles portal limits/Host checks, specialized streaming-upload headers/events, then calls `normal()` for ordinary routes.
5. `normal()` dispatches several explicitly special-cased handlers first, then applies the browser pairing check to `/api/*` and the enumerated protected non-API routes. Individual write handlers enforce read-only mode and Origin policy. Static HTML/JS is served separately; loading a page is not authorization to execute commands.
6. Response bytes use Mongoose send buffers on the original TLS connection. File serving can stream via `mg_http_serve_file()`; music uses bounded persistent response state. There is no nginx, socat, or HTTP back-end hop in this device request path.

```mermaid
flowchart LR
    B[Browser] -->|HTTPS :443| L[Mongoose TLS listener]
    H[LAN/native HTTP client] -->|HTTP :80| P[Plain HTTP listener]
    L --> T[wolfSSL inside sbwebserver]
    T --> E[Same Mongoose manager and event handler]
    P --> E
    E --> G[Host check and specialized header handlers]
    G --> R[normal route dispatch]
    R --> A[Pairing plus per-route authorization]
    A --> API[Native API handlers / streamed responses]
    R --> UI[Local static UI]
    I[Base resource IPC] --- API
```

### Identity, authentication and trust boundaries

**VERIFIED:** `portal.c` owns certificate/key loading/generation and in-memory TLS identity. The default configuration directory is `/mnt/storage/sbwebserver`; identity files are `tls/device.crt` and `tls/device.key`. Directory validation and no-follow, owner-only private-file checks are implemented. Device identity is self-signed P-256 with fingerprint display/pairing workflow; certificate authenticity still depends on the user's fingerprint verification. Identity rotation revokes pairings and closes TLS peers. No identity files were opened during this audit.

**VERIFIED:** Browser pairing is separate from Linux accounts. A physical/native capability-authorized flow issues a short-lived six-digit pairing code. Browser sessions use random 32-byte values; the server keeps token hashes. Eight session slots exist. Ordinary sessions last 86,400 seconds; remembered browsers have a persistent pairing policy and a one-year cookie. The secure cookie is `__Host-sb_secure`, `Path=/`, `HttpOnly`, `SameSite=Strict`, `Secure`, with no Domain attribute. The HTTP `sb_session` is separate, and session records are bound to the transport's secure flag. Pairing attempt limits already exist but do **not** rate-limit future Linux password attempts.

**VERIFIED security gap for reuse:** `auth_origin_ok()` returns true when Origin is absent. When present, it compares the scheme/Host against the connection transport. This is a shared REST compatibility policy, not a strict terminal WebSocket policy. `auth_sensitive_transport()` accepts authenticated TLS **or loopback HTTP** for existing sensitive APIs. A terminal must require actual TLS regardless of loopback; neither of these helpers alone meets the requested terminal requirements. Native internal access combines loopback source with a capability, not an ordinary browser login. No such capability should authorize terminal creation.

**VERIFIED:** Source searches found no application call to `mg_ws_upgrade()` or application `MG_EV_WS_*` handler outside vendored Mongoose. The library has upgrade, data/control events, ping/pong, send and close support. Its upgrade function changes the protocol handler and emits WS_OPEN; it does not call Base authentication, read-only, Host, or Origin policy. Therefore an upgrade placed before `normal()`'s auth check could bypass that check. After upgrading, frames no longer traverse the HTTP authorization gate. The implementation must explicitly authenticate **before** upgrade and recheck session validity/enablement during its lifetime.

### Event loop, resources and persistence

**VERIFIED:** HTTP/TLS callbacks execute in one event loop; `mg_mgr_poll()` uses a 10 ms interval with active music IPC, otherwise 100 ms. ARM builds select `poll`, disable epoll, directory listing and SSI. The music registry also creates a pthread worker. Image and firmware operations use forked workers and owned `waitpid(pid, ..., WNOHANG)` polling. This is not an entirely single-threaded process: a child forked from the music-enabled server must perform only async-signal-safe setup before `execve()`, or authentication/PTY creation must occur in a separately executed supervisor.

Mongoose grows per-connection buffers dynamically. Its generic receive cap defaults to 3 MiB; portal.c additionally closes HTTPS receive buffers over 2 MiB. Neither is an appropriate terminal frame/queue budget. Portal admission allows at most 12 accepted HTTPS peers, two simultaneous TLS handshakes, a 10-second handshake/queue timeout, and a 60-second inactivity timeout. No global application HTTP socket quota was established. The server's 24-slot portal tracking is not a terminal quota. One terminal consumes a TLS connection for its lifetime and must coexist with normal polling/upload requests.

**Required integration:** use bounded terminal buffers and a tick hook; maintain idle sessions with a bounded ping/pong mechanism compatible with the existing 60-second connection timeout. Ping traffic must not reset the shell's user-inactivity timer. Never block the manager on password hashing, PTY reads, `waitpid`, or a full browser send queue. Mongoose's `mg_wrapfd()` exists, but ordinary socket receive logic uses `recv()`; do not assume wrapping a PTY descriptor works. Prefer nonblocking PTY I/O in the supervisor with a socketpair to the web event loop, or explicit bounded PTY polling after source verification.

The current UI is a plain JS tab application, not a frontend framework/build service. Assets are copied explicitly into the flat applet package. There is no current “System” submenu. A System → Terminal entry requires a deliberate navigation addition and page-cleanup hook, with only the terminal's local assets loaded on demand. A dedicated minimal terminal document at the same HTTPS origin is preferable to loading every portal script into its sensitive context; it still shares the origin's XSS trust boundary.

## 3. Baby/Fab4 compatibility matrix

Labels describe evidence level, not a release support promise. “Unsupported” means absent in this implementation, rather than impossible on the processor.

| Capability | Baby | Fab4 |
|---|---|---|
| Target build flags | **VERIFIED source:** ARMv5TE, ARM926EJ-S, soft float | **VERIFIED source:** ARMv6, ARM1136JF-S, soft float |
| Running kernel/firmware | **Historical VERIFIED device:** 9.0.2 r17160, 2.6.26.8-rt16; not reverified today | **UNVERIFIED device**; firmware recipe uses 2.6.26 base |
| Native portal on hardware | **Historical VERIFIED:** HTTPS pairing and authenticated archive download | **UNVERIFIED** for this exact build on hardware |
| Shell/login files | **VERIFIED extracted image:** `/bin/sh`, `/bin/ash`, `/bin/login` → BusyBox | **VERIFIED shared firmware configuration**, image/hardware **UNVERIFIED** |
| BusyBox | **VERIFIED extracted image:** 1.18.5, dynamic ARM EABI5 binary | Shared distro prefers 1.18.5; actual version **UNVERIFIED** |
| `vi`, `top`, `tail`, `ps` | Image: BusyBox vi/top/tail; `ps` → `ps.procps`; execution not tested | Configuration includes top/vi; actual commands **UNVERIFIED** |
| libc for firmware login | **VERIFIED image:** glibc 2.11.1, `/lib/ld-linux.so.3`, libcrypt present | Shared external-glibc build lineage **INFERRED**; actual ABI **UNVERIFIED** |
| libc for Base binaries | **VERIFIED SDK/artifact:** static musl ARM binary | Same SDK/build profile in source; target artifact exists; runtime **UNVERIFIED** |
| Unix98 PTYs | **VERIFIED firmware config enabled**; live devices/mount **UNVERIFIED** | Same, independently checked Fab4 config |
| BSD legacy PTYs | **Unsupported in inspected config:** disabled | **Unsupported in inspected config:** disabled |
| `/dev/ptmx`, mounted `/dev/pts` | Boot script provisions them; live availability **UNVERIFIED** | Boot-script support; live availability **UNVERIFIED** |
| PTY/libc API symbols | **VERIFIED shared SDK**; no new link/runtime test | **VERIFIED shared SDK**, ISA build validation still required |
| Root console password/login policy | **UNVERIFIED**; historical SSH password success only | **UNVERIFIED** |
| Dropbear | Image has server/client multicall; string identifies 2025.89; historical device SSH success | Shared recipes provide it; installed/enabled status **UNVERIFIED** |
| Non-root login / groups / shell | API/config support; actual usable account **UNVERIFIED** | Same; no account creation authorized |
| WS terminal / authentication broker | **Unsupported currently:** not implemented | **Unsupported currently:** not implemented |
| Full-screen apps, resizing, signals | **INFERRED feasible**, no PTY experiment | **INFERRED feasible**, no PTY experiment |

The extracted image is a previous local firmware reference at `/tmp/sb075-firmware-reference`, not a fresh read of either live root filesystem. Local source checkout `C:/Projects/squeezeos` may contain later recipe changes; it is evidence of configuration intent, not proof of a particular shipped image.

## 4. Authentication findings and safe reuse

### What was actually established

**VERIFIED firmware source:** BusyBox configuration enables ASH, job control, LOGIN, shadow support, internal passwd/group/shadow handling, crypt, SUID support, and login scripts. PAM, FEATURE_SECURETTY and FEATURE_NOLOGIN are disabled; ADDUSER is disabled. Unicode support is enabled but combining/wide-character features are disabled. These settings are shared configuration, not independent live confirmation for both platforms.

The source `inittab` includes an askfirst `/bin/sh` and a tty3 getty entry. A local console can therefore have a different access path from password-checked `login`. Do not use the existence of a console shell as evidence of password authentication.

Upstream BusyBox 1.18.5 `login.c` checks account existence/locks, permits a privileged `-f` bypass, handles passwords through `correct_password`, changes identity and launches the account's shell. Its helper can accept an empty stored password without prompting. Its login flow allows three failures and has a 60-second timeout. Login scripts can be selected through `LOGIN_PRE_SUID_SCRIPT`; inherited environment is security-sensitive. These findings are from the versioned upstream implementation, **not proof that the binary has no downstream patches**. [BusyBox login](https://raw.githubusercontent.com/mirror/busybox/1_18_5/loginutils/login.c), [password helper](https://raw.githubusercontent.com/mirror/busybox/1_18_5/libbb/correct_password.c).

**UNVERIFIED:** root lock/expiry state, effective password database, supported deployed hash algorithms, NSS behavior, usable non-root accounts, PAM files on the live devices, and password equality between SSH/console. No passwd/shadow content was read, including from the extracted image. The development account supplied earlier in this conversation uses a weak shared password; its value is intentionally omitted. That is sufficient to reject production password-only enablement for that account, but not to characterize all Radios.

**VERIFIED source distinction:** Dropbear recipes can apply a passwordless-login patch under debug image policy. SSH may additionally disable root/password login, accept keys, enforce a valid shell, or use PAM depending on its build. A prior successful SSH password login proves only that particular server accepted it. Compare the exact image's Dropbear source/options and BusyBox policy before claiming equivalence. The older versioned [Dropbear password handler](https://raw.githubusercontent.com/mkj/dropbear/DROPBEAR_2012.55/svr-authpasswd.c) illustrates the different blank-password/build policy; it is not the inspected 2025.89 image's implementation.

### Recommended authentication boundary

**Design recommendation, not implementation:** Existing browser pairing is admission to the terminal feature, not OS login. Require both a paired HTTPS session and fresh Linux credentials. A small executed broker should authenticate against existing local account facilities outside the web event loop; there must be no separate Base password database. Credential input travels only in bounded encrypted message bodies and private IPC. Never pass passwords in command arguments, URLs, environment variables, logs, telemetry or browser storage.

The preferred production adapter is an explicitly audited system-account login routine in the broker: system account lookup, applicable shadow/lock/expiry checks, existing supported crypt implementation, constant-time result handling, and identity/group transition. It provides an explicit success/failure result for per-attempt rate limits. It is **not yet approved or proven equivalent to the deployed login policy**. WP2 must validate that equivalence and the weak/empty-account rejection policy. Do not substitute a bare `crypt` comparison for a full account-policy check. PAM is not an assumed dependency.

An alternative adapter can run the **existing `/bin/login` on the slave PTY** after web admission. This does expose a privileged login process before Linux authentication, as getty normally does; it must expose no shell before success and must be tightly bounded. Clear the environment; use a fixed executable and arguments; prohibit `-f`, `-p`, user-selected commands, login hooks and uncontrolled shell variables; close unrelated FDs; enforce account policy against empty/weak/shared credentials; cap attempts and pre-auth time. Never infer authentication success by parsing a shell prompt or terminal echo. A raw login stream does not give the parent a reliable typed success/failure protocol, so precise rate-limiting/state handling needs a verified adapter. Merely spawning login and piping it to an already paired browser is **not** the approved design.

Authentication/PTY work needs root-equivalent authority to read protected account information, apply credentials/groups and start root sessions. A root-owned helper may be reused behind integrated WSS or ttyd, but a public reusable “authentication success token” service must not be created. Bind success to one broker instance, one web session and one PTY; use a typed private IPC protocol. A pre-auth broker is not permission to exec `ash`.

**Privilege limitation:** Base services currently run as root on the Baby. A separate root broker in that configuration narrows parsing and lifetime responsibilities but does **not** defend against a compromised root webserver. Real privilege separation requires a dedicated unprivileged web role and a broker with independently enforced policy/peer checks, or another reviewed architecture. Dropping all webserver privileges affects framebuffer, firmware, VPN and storage features; it is outside a small WP1. Record this residual risk explicitly instead of calling separate processes a security sandbox.

### Safe validation still required

After separate authorization and device availability: inspect executable/symlink ownership, BusyBox version/list, firmware version, `/proc/mounts`, PTY device metadata, SSH service flags and libc metadata using bounded read-only commands. Have the administrator verify account/password state through an approved local workflow without transmitting hashes or credentials. Match exact firmware source/config and libc crypt support. Later perform isolated disposable-account login/denial/lock/expiry tests on an authorized test image; do not modify a production account or try password guesses. The present audit did none of these interactive tests.

## 5. PTY and WebSocket feasibility

### API and build evidence

The existing SDK is GCC 8.4.0 / Buildroot 2020.02-00011-g7ea8a52, `arm-buildroot-linux-musleabi`, used by the existing static ARM builds. Read-only `nm -g --defined-only` on its `sysroot/lib/libc.a` found all of the following:

| API | Evidence / interpretation |
|---|---|
| `openpty`, `forkpty` | **VERIFIED exported SDK symbols**; musl libc supplies them, so do not assume an extra target libutil is needed. No terminal link test performed. |
| `posix_openpt`, `grantpt`, `unlockpt`, `ptsname` | **VERIFIED exported symbols**; Unix98 path available at build level. Prefer reentrant/name-buffer-safe API where available. |
| `setsid`, `ioctl` | **VERIFIED exported symbols**; headers define TIOCSCTTY `0x540E`, TIOCSWINSZ `0x5414`. |
| `fork`, `execve`, `waitpid` | **VERIFIED symbols**; existing Base worker code uses fork/wait on deployed Baby lineage. |
| `poll`, `select` | **VERIFIED symbols**, existing server builds with poll. |
| `/dev/ptmx`, devpts | **VERIFIED configuration/boot-script support**, not a runtime observation. |

Both kernel configuration patches explicitly enable CONFIG_UNIX98_PTYS and disable CONFIG_LEGACY_PTYS. Existing devpts boot code checks filesystem support, creates `/dev/ptmx` major 5 minor 2 if necessary, then mounts devpts. Linux 2.6.26 contains Unix98 master/slave and hangup support; it is not inherently too old for a PTY terminal. Do not import modern assumptions such as pidfds, `close_range`, devpts `newinstance`, systemd scopes, or mandatory usable cgroups. [Kernel PTY source](https://raw.githubusercontent.com/torvalds/linux/v2.6.26/drivers/char/pty.c).

**INFERRED feasible:** open a master/slave, initialize termios and winsize, create a session/controlling TTY in a child, attach slave to stdin/out/err, then exec the authenticated user's fixed shell with sanitized login environment. Parent owns master and supervisor lifetime. Do not fork and run libc account lookups from the multithreaded webserver child before exec. A standalone exec'ed supervisor may safely own its own subsequent fork/PTY setup.

### Terminal semantics and lifecycle

- Byte input/output, not a line-at-a-time command runner. No `system()`, `sh -c`, arbitrary executable field or HTTP command endpoint.
- Client input goes to the PTY master. With appropriate termios, Ctrl+C generates SIGINT for the foreground process group; Ctrl+D is terminal EOF semantics, not forcibly killing every command. Raw-mode full-screen programs may interpret these bytes themselves.
- Resize messages validate numeric rows/columns and bounded ranges; TIOCSWINSZ updates the terminal and produces expected SIGWINCH behavior. Start with a conservative `TERM=xterm` and verified dimensions; do not promise 256-color terminfo support.
- `top`/`vi` need a real controlling terminal, correct TERM, raw/canonical echo transitions, signal delivery, alternate screen and cursor-key handling. Source/config makes this plausible, not demonstrated. Test `tail`/`ps`/`df`/`dmesg` availability separately per image.
- xterm handles UTF-8 byte streams across frame boundaries. Firmware locale/BusyBox wide-character limits may still cause width/rendering differences. No Unicode correctness claim for the old applications.
- EOF/EIO, child exit, browser close/logout, pairing revoke, disablement, broker death, TLS failure and server shutdown all converge on one idempotent cleanup path: stop accepting input, close master, signal owned foreground/shell process groups, bounded TERM/KILL escalation, reap owned direct children, clear state/queues and release the singleton.
- TCP disconnect is not reliably signaled by page JavaScript. Use ping/pong deadlines and server-owned inactivity/absolute timeouts, not `beforeunload` alone. No auto-reconnect to a privileged session; a new connection requires fresh authorization.
- **BLOCKED absolute guarantee:** a hostile root shell can create new sessions, double-fork, ignore signals, kill the supervisor or change system configuration. Process-group kill alone cannot guarantee every descendant dies. Define enforceable cleanup as direct children and tracked owned session groups; validate normal jobs and document the root-administrator escape case. A hard requirement to contain arbitrary root descendants needs a separately proven containment design or a narrower non-root feature.

### WebSocket transport

Use a fixed same-origin `/api/terminal/...` namespace. Validate required HTTPS, exact allowed Host and **present, single, exact same-origin HTTPS Origin**, session, administrator enablement, write authorization, method/upgrade/version/key, protocol and singleton reservation before calling `mg_ws_upgrade()`. Reject missing/null/duplicate Origin and alternative HTTP/native/internal paths. No trust in client-provided forwarding headers. Test upgrade-with-body, pipelining, duplicate headers, malformed keys/versions, unmasked/fragmented/control frames against the vendored version; do not assume the convenience upgrade helper enforces the whole RFC or application policy.

Use binary messages for PTY bytes and a tiny bounded control schema for authentication/resize/close. Avoid the xterm demo attach server. Proposed initial budgets: 8 KiB message, 32 KiB input queue, 64 KiB output high-water mark, bounded fragment aggregation, 4 KiB I/O slices and a per-tick byte/time budget. These are design choices to tune, not measured safe limits. Pause producer reads on high water; never silently drop bytes from an interactive terminal. Close an unresponsive client after a bounded drain deadline. Disable WS compression initially. Recheck authorization/expiry/revocation and independent idle/hard lifetime even after the upgrade.

## 6. Frontend and alternative implementation comparison

### Frontend choice

**Measured candidate:** `@xterm/xterm` 6.0.0 and optional `@xterm/addon-fit` 0.11.0 from their official npm release tarballs. Version pin and SHA-256 checks are required when vendoring; do not track `latest` at runtime. The audit queried registry metadata and read tar members in memory; it did not install npm packages or add production assets. Supported browser targets are current Chrome, Edge, Firefox and Safari; older embedded/mobile browsers need explicit testing. The browser runs JS; the device needs no JS runtime. [Upstream browser policy](https://github.com/xtermjs/xterm.js/blob/master/README.md#browser-support), [distribution guide](https://xtermjs.org/docs/guides/download/).

Use core JS/CSS locally with normal canvas/DOM support. Fit is useful for resize and only 1,521 bytes here, but manual `resize()` can avoid the addon. No WebGL, search, serialize, image, clipboard, link-opening, or attach addon is required. Keep scrollback modest (e.g. 500–1,000 lines); do not persist it. Feed binary output using the supported byte API; send `onData`/binary input and resize events through the reviewed protocol. Close on page cleanup and pairing logout; server remains authoritative.

A textarea/log pane is smaller but cannot correctly replace a VT terminal for vi/top, cursor movement, raw mode and alternate screen. A hand-written ANSI emulator shifts substantial correctness/security maintenance into Base. The older term.js project explicitly declares itself unmaintained. Do not choose it merely to meet a byte target. [term.js status](https://github.com/chjj/term.js).

Treat every terminal output/title/link as untrusted, never HTML. Avoid output-driven navigation, OSC clipboard handling, automatic links, downloads and custom escape handlers initially. All same-origin portal scripts can potentially access terminal input; xterm does not create an authentication or XSS boundary. Serve a minimal terminal page with local pinned scripts, a restrictive route-specific CSP, framing disabled and no third-party content; audit sibling portal XSS as part of WP5. [xterm security guidance](https://xtermjs.org/docs/guides/security/).

### Architecture options

All size/RAM figures below are **INFERRED planning ranges**, excluding existing BusyBox and base TLS. No ttyd/libssh2 build or target performance benchmark was run.

| Aspect | A: integrated Mongoose + native broker | B: ttyd 1.7.7 / mature server | C: local SSH bridge |
|---|---|---|---|
| ISA/kernel | Existing ARM profiles; legacy API validation required | Cross-build plausible; libuv/libwebsockets atomic/kernel compatibility unverified on both targets | Depends on installed server, client library/crypto and legacy algorithms; independently unverified |
| Dependencies | Existing Mongoose/TLS/libc; account/crypt adapter pending | libwebsockets >=3.2, libuv, json-c, zlib; TLS dependency if enabled | SSH client implementation/library or existing dbclient with safe private transport; optional crypto dependency |
| Extra native storage | ~50–180 KiB total with helper | ~0.6–3 MiB plus assets, build-dependent | ~0.2–1.5 MiB with library/crypto; external existing client might reduce this |
| Frontend | xterm measured ~488 KiB | Similar terminal assets; embedded/compressed assets can obscure installed accounting | Same xterm cost |
| Idle/active RAM | Disabled essentially zero new heap/children; active ~0.5–2.5 MiB excluding command | Extra server/event loop if persistent; active ~1–6 MiB estimate | WSS process plus SSH client and server session; active ~1–5 MiB estimate |
| CPU | One TLS stream, bounded PTY copy; command dominates | Additional event loop/proxy copy; not measured | TLS plus redundant local SSH encryption/handshake/copies; not measured |
| Processes | Existing server + on-demand supervisor + authenticated shell | Server + PTY child; broker still needed if system authentication is separate | Existing server + SSH client path + Dropbear session/shell |
| HTTPS integration | Native same connection | Loopback/Unix listener + new authenticated WS proxy, or invasive source adaptation | Same outer WSS; SSH is an internal connection, not raw WS-to-port forwarding |
| Authentication | Reuse system account facilities; explicitly reviewed helper | Basic/proxy authentication is not Linux account login; launching login still needs the same policy/lifecycle work | Actual SSH policy, host-key pinning and password/channel handling; does not establish console-policy equivalence |
| Privilege | Can centralize in broker, but existing root server remains a limitation | Running ttyd as root does not solve isolation | Server performs identity changes; root outer bridge still privileged and local SSH availability required |
| Attack surface/maintenance | Less new dependency code; custom security-sensitive lifecycle | Mature PTY code but another framework and proxy boundary; updates of multiple libraries | Additional SSH parser/crypto/auth protocol, server configuration and host-key lifecycle |
| Deployment | Existing package plus helper/assets; both normal/music binaries | More artifacts/service/proxy integration and rollback | Cannot silently enable SSH or alter its network binding; client/library packaging and compatibility |
| License | Existing Mongoose GPL-2.0-only/commercial; original code MIT; xterm MIT; musl MIT | ttyd 1.7.7 MIT; dependency notices/terms still required | libssh2 BSD-style; Dropbear permissive components; selected crypto and existing Mongoose obligations remain |
| Verdict | **Preferred conditional design** | Useful reference/fallback, not minimal under current constraints | Fallback only if reliable already-authorized local SSH and client path are demonstrated |

ttyd's [tagged build definition](https://github.com/tsl0922/ttyd/blob/1.7.7/CMakeLists.txt) requires the libraries listed above; its [license](https://github.com/tsl0922/ttyd/blob/1.7.7/LICENSE) is MIT. It offers Origin/client limits, but these do not automatically integrate Base pairing or implement account authentication. No claim that its current prebuilt ARM binary runs on Linux 2.6.26 is made.

For option C, WSS cannot simply tunnel terminal text to port 22: an SSH client must negotiate/authenticate, request PTY/shell channels, handle windows/resizing/signals and pin the local host key. Never expose generic TCP forwarding. Using dbclient must avoid passwords on argv/env and deal with prompts safely; no assumed askpass facility was established. Enabling Dropbear for a web feature might open an externally accessible port and therefore violates the initial architecture unless already available or separately approved. [libssh2 license](https://libssh2.org/license.html).

The common helper could own authenticated user/PTY/session lifecycle for A or a carefully adapted B. C already delegates authentication to SSH, so a second password-verifying helper normally adds no value; only shared policy/rate-limit/cleanup plumbing should be reused. Never authenticate with one mechanism and bypass another via an unrestricted root shell command.

Licensing is a distribution gate, not a claim of legal clearance: existing GPL/commercial Mongoose and wolfSSL terms already apply regardless of terminal choice. Retain xterm and addon MIT notices. Do not imply the repository's MIT original-code license relicenses vendored libraries.

## 7. Security threat model and required controls

These are **proposed requirements**, not protections the current server already supplies for a terminal.

| Threat | Webserver responsibility | Broker/system responsibility |
|---|---|---|
| Unauthenticated terminal creation / alternative route | Terminal disabled by default; explicit admin enablement; pair+TLS checks before allocating terminal resources; fixed route; reject internal capability/HTTP aliases | No shell before successful system authentication; singleton policy, typed trusted IPC |
| Brute force | Global and per-session/IP ceilings, cooldown, bounded pending connections, generic failures; existing pairing limiter is insufficient | Count each failed login with monotonic deadlines, cap pre-auth duration/attempts; reject empty/locked/expired/disallowed weak credentials; do not lock out OS accounts by rewriting them |
| Cross-site WS hijack / CSRF | Required exact Origin+Host; reject null/missing/duplicate Origin; one-use short-lived in-memory attachment nonce in a private first frame, bound to secure session; never URL credentials; no permissive CORS | Reject malformed or replayed broker requests; trust no client UID/command fields |
| Cookie/session theft | Existing secure HttpOnly cookie plus revalidation, explicit fresh OS login, revocation/expiry tick; no session resumption after disconnect | Bind one authenticated child to one channel; no transferable auth-success capability |
| TLS downgrade/proxy confusion | Actual `c->is_tls` required, including loopback; no X-Forwarded-* trust; fingerprint workflow retained | No plaintext network listener for broker; private socketpair/ownership checks |
| Password exposure | Redact bodies/frames, no HTTPTRACE content, URLs, localStorage/sessionStorage, command arguments or environment; no browser credential persistence | Bounded transient buffers, explicit clearing, core dumps disabled, no raw input/output recording, no credential-bearing diagnostics |
| Pre-auth execution / root escalation | Never accept arbitrary command, shell path, cwd/env, UID or authentication-bypass fields | Fixed program flow; authenticate fully, reject forbidden accounts, initgroups/setgid/setuid in correct order, sanitized environment; fail closed on each step |
| Escape-sequence/browser injection | xterm byte API, safe DOM text, minimal local script context, CSP/frame policy, no automatic OSC clipboard/links | Output treated as data; do not parse prompts as an authorization decision |
| Parallel sessions / resource exhaustion | Atomically reserve one slot including pending login; cap message/reassembly/queues, ping deadlines, input/output rate, per-tick work, slow-reader close | Bound FDs/children/CPU-time for auth worker, explicit PTY lifetime; avoid broad shell-wide limits that break normal commands without review |
| Tab close/logout/crash | Explicit close plus server ping timeout, auth revocation/disablement hook, idempotent shutdown; no relying on unload | Close PTY; terminate/reap owned children and groups; parent-death/control-channel EOF handling; no unrelated PID kills |
| VPN/remote-management interaction | Remain on existing endpoint only; no new forwarding/listener; fixed initial LAN policy/explicit scope; read-only mode blocks terminal; maintenance conflicts rejected | Shell can alter routing/services as the authenticated OS user: this is real administration, not a read-only feature |
| Audio starvation/watchdog | No blocking auth/PTY work on manager; enforce bounded streaming and reject overload | Lower-priority bounded supervisor; never feed/disable watchdog or restart Jive; command CPU/I/O still potentially disruptive |

The ordinary portal is reachable on all interfaces; HTTPS does not imply LAN-only access, especially with VPN interfaces/routing. The initial terminal policy should restrict approved local management interfaces/subnets and require explicit administrator enablement, ideally time-limited physical approval, with remote-over-VPN access a separate documented decision.

A guessed shared root password over encrypted WSS is still root compromise. TLS hides transport bytes; it cannot add entropy to passwords or turn a remembered browser pairing into fresh Linux authentication. Do not silently change any user's password, add accounts or enable SSH as a workaround. Without acceptable credentials/enablement policy, leave terminal unavailable.

No existing application CSP was established in the inspected routing sources. A future dedicated terminal page should adopt a route-specific policy without silently changing the current SPA's inline-script assumptions. Same-origin XSS can still invoke APIs or steal typed terminal input; audit the whole origin, not just terminal.js.

## 8. Storage, memory and performance budget

### Measured artifacts

Measurements are logical file bytes, not flash allocation, resident memory or compressed ZIP size. Existing files can be older than today's source; do not mistake their sizes for a rebuilt release.

| Artifact | Bytes | Evidence |
|---|---:|---|
| Windows workspace Baby `build-arm/baby/sbwebserver` | 332,936 | Existing artifact, SHA-256 `91a67c71218b21ec315a1cce623d5aabab5e20de20df5c8b0ff724eec3a645b0` |
| Windows workspace Fab4 `build-arm/fab4/sbwebserver` | 332,936 | Existing distinct artifact, SHA-256 `723b587f4dcab33795d4e3d2d450b507bee4319587faa7bafa813f550135527d` |
| Prior private 0.7.5 Baby ZIP, entire package | 4,470,358 | SHA-256 `fdc6685a44c4a9cb39e5b5af50156ff87894057107018fc6682b266a684e638c` |
| `sbwebserver` inside that ZIP | 870,264 | Uncompressed ZIP member; static portal TLS variant |
| `sbwebserver-network` inside that ZIP | 886,652 | Uncompressed ZIP member; music-enabled variant |
| xterm 6.0.0 `lib/xterm.js` | 488,663 | Official tar member; gzip 120,468 bytes |
| xterm CSS | 7,112 | gzip 2,502 bytes |
| fit 0.11.0 JS | 1,521 | gzip 644 bytes |
| Both upstream license notices | 2,364 | 1,261 + 1,103 bytes |
| Total selected frontend assets/notices | **499,660** | gzip members summed ~125,030 bytes, including notices; packaging overhead separate |

Primary measured distributions: [xterm 6.0.0 tarball](https://registry.npmjs.org/@xterm/xterm/-/xterm-6.0.0.tgz), [fit 0.11.0 tarball](https://registry.npmjs.org/@xterm/addon-fit/-/addon-fit-0.11.0.tgz). JS SHA-256 values: xterm `14903579ff54664cd72f8e8699e6961a6272c21863ec1c3b118cdc8af5d4a972`; fit `ba3ea256ce0620a0992a197d6c9baea64823fc93d8da07a9e366ca9943c18527`. Audit metadata/sizes are saved privately under `.local/web-terminal-wp0/assets.json`.

### Incremental budget (estimates, not benchmark results)

| Item | Installed size estimate | RAM impact estimate |
|---|---:|---|
| Browser assets | Measured ~488 KiB plus 3–10 KiB Base page/protocol wrapper | Browser memory only; bounded server file-stream buffers |
| Mongoose WebSocket routines | ~5–25 KiB retained code per linked web variant if currently GC-discarded | No terminal allocations when disabled; bounded connection state when active |
| Native transport/PTY supervisor | ~15–50 KiB, including bounded protocol/lifecycle | ~64–192 KiB queues/state plus process mappings/pages |
| Authentication/helper code | ~30–100 KiB with static runtime/crypt, uncertain until link | ~0.25–1 MiB transient worker/supervisor, password hashing may spike |
| Extra libraries | Prefer 0 beyond existing libc/TLS; chosen auth algorithm may add code | Must be measured if a new library is selected |
| Metadata/notices/config defaults | ~2–10 KiB | negligible inactive |
| Integrated total | ~550–700 KiB; two packaged web variants can duplicate retained native code | ~0.5–2.5 MiB active incremental service RSS estimate, excluding the command; disabled feature should allocate no child/PTY/terminal heap |

Installed asset compression is only a future alternative: current packaging copies raw files, and a gzip transfer number is not installed flash usage. An optional terminal asset package could save space on devices that never enable it, but adds deployment complexity and is not implemented here. Do not weaken auth, substitute an unmaintained emulator, or remove notices to reach 500 KB.

No CPU measurements were taken. Disabled operation should add at most a cheap enablement branch and no worker. Connected-idle CPU target: near zero apart from existing manager ticks and infrequent heartbeat; proposed acceptance ceiling <1% of one core under controlled measurement, not a prediction. Streaming CPU depends on byte rate, TLS and command output; evaluate 1/10/50 KiB/s workloads with enforced budgets rather than claim a fixed percentage. Commands like top/vi and arbitrary root commands have their own memory/CPU/I/O use. A shell can deliberately exhaust the device; this feature cannot promise safe arbitrary commands during playback.

The Baby historically had 61,804 KiB MemTotal and little free memory during Base/Spotify operation. The user's latest storage listing totals about 63.5 MiB across applets/cache/crashlogs/firmware, but `du` and filesystem free space are different measures. No current `df` or hardware RAM sample succeeded in this audit. Reserve staging and rollback headroom before a later package deployment; do not reclaim files in WP0.

## 9. Proposed implementation architecture

### Component boundaries

**Preferred conditional option A:** reuse the native server's HTTPS listener, add a small strict terminal route/event/tick module, and execute one on-demand supervisor with no network listener. The supervisor owns local authentication, PTY, authenticated child and cleanup. Use inherited private socketpair(s), fixed protocol/version, bounded messages and independently checked state. No globally connectable root control socket is needed. For future genuine unprivileged webserver separation, an already authorized broker startup/peer-policy design is necessary; do not add an unrestricted setuid executable.

Proposed new files (none created): `native/sbwebserver/src/terminal.c/.h`, `native/sbterminal/` for supervisor/auth adapter, `web/terminal.html`, `web/js/terminal.js`, local vendor xterm JS/CSS/notices and terminal tests. Existing integration points: `http_server.c`, `auth.c/.h` for narrowly scoped session identity/revocation access, `portal.c` connection lifetime policy, `main.c` teardown, `settings.c` disabled-default schema, CMake targets, `scripts/build-arm.sh`, `scripts/build-music-session-arm.sh`, explicit `packaging/build-package.sh` asset lists and UI navigation/cleanup.

The native service lifetime must not depend on a Lua shell loop or Jive watchdog. Diagnostics record session lifecycle/reason, bounded login failure counters, elapsed time, byte counts, child exit classification and cleanup outcome. Do not record commands, terminal output, passwords, cookies, nonce or raw credential frames. Disable core dumps in every credential-handling process (web main already does); dumpability/process-memory exposure requires separate target review.

```mermaid
flowchart TD
    UI[Local xterm page: paired HTTPS browser] -->|WSS, fixed route| TLS[Existing Mongoose + wolfSSL]
    TLS --> G[Terminal gate: enabled, TLS, session, strict Origin, limits]
    G --> WS[Bounded native WS transport and lifecycle]
    WS -->|Private typed socketpair; no listener| SUP[On-demand supervisor]
    SUP --> AUTH[System account authentication adapter]
    AUTH -->|Success only; identity transition| PTY[PTY session and controlling slave]
    PTY --> SHELL[Existing account shell / BusyBox ash]
    SHELL --> CMD[Interactive program]
    SUP --> CLEAN[Timeouts, group signals, owned-child reaping]
    WS -->|Revoke, close, shutdown| CLEAN
```

### Login, connection and teardown sequence

```mermaid
sequenceDiagram
    actor User
    participant UI as Browser / local xterm
    participant Web as Existing HTTPS webserver
    participant Broker as Private supervisor
    participant OS as System account adapter
    participant PTY as PTY / authenticated shell
    User->>UI: Open System → Terminal
    UI->>Web: HTTPS page/config with paired secure cookie
    Web-->>UI: Disabled state, or eligible login UI
    UI->>Web: WSS upgrade (cookie + exact Origin)
    Web->>Web: TLS/enablement/auth/write/quota checks
    Web-->>UI: Upgrade accepted; bounded pending-login channel
    UI->>Web: One-use attachment proof + credentials (not URL)
    Web->>Broker: Fixed private auth request, bounded fields
    Broker->>OS: Authenticate local account and policy
    alt Authentication rejected
        OS-->>Broker: Generic failure
        Broker-->>Web: Failure + attempt accounting
        Web-->>UI: Login failed / cooldown; no shell
    else Authentication accepted
        OS-->>Broker: Verified identity
        Broker->>PTY: Create session/PTY, apply UID/groups, exec fixed shell
        Broker-->>Web: Explicit authenticated-session state
        Web-->>UI: Terminal ready
        User->>UI: Type interactive command
        UI->>Web: Binary terminal input / bounded resize control
        Web->>Broker: Validated input/resize
        Broker->>PTY: PTY write / TIOCSWINSZ
        PTY-->>Broker: Output bytes
        Broker-->>Web: Bounded output
        Web-->>UI: WSS binary output; xterm renders
    end
    User->>UI: Close / logout
    UI->>Web: Close (or server detects missed heartbeat)
    Web->>Broker: End session; control-channel close
    Broker->>PTY: Close master, signal owned groups, escalate if needed
    Broker->>Broker: waitpid owned children, release FDs/state
    Web->>Web: Clear attachment, queues and singleton reservation
```

The account adapter choice, strong-credential policy, enablement scope, exact terminal timeouts and enforcement of descendant cleanup remain WP2 design gates. Initial suggested timeouts: login 60 s, user inactivity 5 min, absolute session 30 min, heartbeat/dead-peer detection comfortably below the portal's 60 s timeout. All require testing and explicit product policy; they are not current settings.

Error handling must distinguish unsupported PTY/account policy, feature disabled, authentication failure, busy singleton, revoked session and overload without exposing account-existence details. Failure to authenticate, sanitize environment, set identity, acquire TTY or guarantee broker ownership must close the channel without starting a shell. Never retry execution under root after a privilege-drop failure.

## 10. Open questions and blockers

| Priority | Question / blocker | Safe way to resolve |
|---|---|---|
| P0 | Exact Baby/Fab4 PTY device/mount and permissions unknown | Read-only metadata on each available authorized device; later approved isolated PTY test in WP4 |
| P0 | Exact account/lock/expiry/empty-password/hash policy, deployed login patches, usable non-root user | Match exact firmware source/build config; administrator-approved account validation without exporting secrets; disposable test-account fixtures |
| P0 | Weak/shared development root password | Product decision on strong credential requirement and additional physical enablement; no automatic password changes |
| P0 | Existing webserver is root | Decide whether residual root-web risk is acceptable for optional feature or fund wider privilege separation; helper alone does not solve it |
| P0 | “Guaranteed cleanup” of arbitrary root descendants | Establish enforceable scope; prove target containment if broader than owned jobs, otherwise document limitation/NO-GO for that requirement |
| P1 | Login adapter vs existing login process | Prove account-policy compatibility and explicit success/attempt accounting; do not parse terminal prompts |
| P1 | Exact PTY/crypt link size and old-kernel behavior | Non-operational cross-link checks for both ISA profiles, then approved target validation; symbol presence is insufficient |
| P1 | Mongoose upgrade/parser strictness and revocation | Malformed WS/Origin/session lifecycle tests, inspect pinned 7.17 implementation; no blind reliance on HTTP gate |
| P1 | Asset/native budget exceeds desired 500 KB | Measure complete stripped binaries plus packaged raw assets; accept larger optional package or investigate reviewed compression |
| P1 | Root command/audio/watchdog impact | Approved playback regression on both targets, capped synthetic output and explicit resource budgets |
| P2 | Terminfo/Unicode/mobile keyboard quality | Browser matrix plus vi/top resize/signal tests on target images |
| P2 | VPN interface exposure and disabled/read-only/restore conflicts | Define local management policy; enumerate routes/interfaces and test denial states without enabling a new port |

No request for a new device or password was needed to complete this audit: unavailable observations are explicitly UNVERIFIED rather than treated as blockers to writing the report. Operational terminal acceptance remains blocked on those observations.

## 11. Prioritized follow-up implementation plan (not executed)

### WP1 — Minimal unprivileged PTY/WebSocket proof of concept

- **Scope/components:** separate host-only harness against vendored Mongoose; typed bounded binary/control protocol, PTY transport/supervisor skeleton, fixed unprivileged test command. Reuse existing TLS only in isolated host test configuration. Cross-compile/link non-operational API references for both ARM profiles. Do not add an enabled production root route, account-auth bypass, package or service.
- **Acceptance:** top/vi-like terminal behavior on host with a disposable unprivileged shell; resize, Ctrl+C/D, echo/raw modes, exact byte integrity, slow-client backpressure and close cleanup; one pending/active session; malformed upgrades/Origin rejected. Enumerate SDK symbols and successful separate Baby/Fab4 links without running ARM shell binaries.
- **Tests:** loopback-only host fixtures with ephemeral pairing/session values; forced short writes/EAGAIN/EIO, frame fragmentation, PTY EOF, child exits, broker/Web death and reaping; test disabled default. No production device command execution.
- **Dependencies/risks:** decision on protocol and limits; fork-after-thread hazards and Mongoose socket-vs-PTY behavior. Authentication is a deliberately non-production stub only in isolated host fixtures, never a shipped bypass.
- **Rollback:** remove harness/build option; no device or default runtime changes exist to undo.

### WP2 — System authentication, privilege boundary and lifecycle

- **Scope/components:** `sbterminal` broker/auth adapter; secure private IPC; strict terminal-specific session/Origin/write gates, enablement schema, rate limits, account policy, revocation and lifecycle. Resolve root-server residual risk and login choice before proceeding.
- **Acceptance:** no shell before full auth; empty/locked/expired/disallowed weak accounts fail; passwords never recorded/persisted; replay/cross-session attach denied; one active/pending slot; deterministic direct-child/group teardown and documented containment limit. Fail closed when account policy cannot be established.
- **Tests:** disposable host/test-image account fixtures and invalid credentials, no real credential capture; duplicate/missing/null Origin, HTTP/native bypass attempts, session expiry/logout/revoke, quotas and crashes. Review setgroups/setgid/setuid/environment/FD/exec flow and pre-auth privileged surface.
- **Dependencies/risks:** WP1 and P0 decisions; exact libc crypt/NSS compatibility, old login policy, privileged attack surface. Do not broaden to PAM/account provisioning without a separate decision.
- **Rollback:** feature stays disabled; remove new helper/routes/config key without altering OS accounts or SSH. Preserve original service behavior and pairing files.

### WP3 — Local web UI integration

- **Scope/components:** pinned locally vendored xterm assets/notices, minimal same-origin terminal document, System navigation entry, feature/login/status/close controls, keyboard/resize support and page cleanup; explicit package asset lists/cache busting.
- **Acceptance:** no CDN, no device JS runtime, clear disabled/unsupported/auth failure states, no credential storage/URLs, no output-to-HTML interpolation, no automatic privileged reconnection; desktop/mobile resize and close behave correctly.
- **Tests:** browser automation with fake transport and disposable host broker; arbitrary output/title/links, paste/large input, navigation/logout/close, CSP/framing; measure raw/gzip/package asset sizes.
- **Dependencies/risks:** WP2 policy and protocol; same-origin XSS and mobile key handling. Keep terminal out of the broader SPA's script context where practical.
- **Rollback:** remove navigation/assets; backend disabled remains inaccessible, no account or certificate changes.

### WP4 — Baby/Fab4 deployment and performance verification

- **Scope/components:** both ISA builds, actual libc/kernel/devpts/account compatibility; private packages and operator-approved test installation. **Separate approval needed for deployment, interactive terminal tests or restarts; WP0 authorization is not that approval.**
- **Acceptance:** independently verified login, PTY ownership, resize/full-screen/signal behavior and normal disconnect cleanup on each exact firmware; no new external port; measured free-flash/rollback headroom; bounded RSS/CPU/FDs, idle/streaming responsiveness and no watchdog resets.
- **Tests:** read-only baseline first; approved controlled commands and test accounts, read-only top/ps/df/dmesg/tail availability, harmless vi scratch file only when authorized; LAN/VPN disconnects, overload and restore/firmware conflict states. Record per-platform results, not “ARM tested.”
- **Dependencies/risks:** WP1–3, physical operator and rollback path; ~64 MiB Baby RAM, old kernel/syscalls, lost connectivity.
- **Rollback:** verified previous package plus disabled terminal default; stop only owned terminal processes; no firmware, partition, password or SSH changes as part of rollback.

### WP5 — Security and playback regression qualification

- **Scope/components:** terminal gates, broker parser/privilege transitions, WS protocol, whole-origin XSS review, lifecycle containment, VPN/remote/firmware/backup interactions and audio services.
- **Acceptance:** no auth/Origin/HTTP/internal bypass; bounded failed logins and resource consumption; session/certificate revocation ends terminals; no normal-job orphans; no secret logging/core leakage; audio and UI meet measured agreed budgets on Baby/Fab4. Open critical findings block release.
- **Tests:** host fuzz/adversarial protocol tests before hardware, credential and error-path review, playback with capped output/slow clients/resize storms; disconnect/restart/crash simulations only on explicitly approved test devices. Revalidate third-party versions/licenses and package contents.
- **Dependencies/risks:** completed WP4 for both platforms; root administrative powers cannot be made harmless by the transport.
- **Rollback:** disable feature immediately, close broker-owned sessions, restore prior verified applet package if needed; retain non-secret diagnostic evidence and leave unrelated user configuration unchanged.

## 12. Source and evidence references

Line locations refer to the inspected working tree and can move with later edits. External links are primary sources. Read-only SDK/image inspection is supplementary, not release provenance.

| ID | Exact source / supporting location |
|---|---|
| S1 | `native/sbwebserver/third_party/mongoose.h:23` (7.17), `:806` (receive cap), `:2159` (WS events), `:2449` (WS API); `mongoose.c:19305` (send), `:19438` (upgrade), `:4013` (wrapfd). [Header](../native/sbwebserver/third_party/mongoose.h), [implementation](../native/sbwebserver/third_party/mongoose.c) |
| S2 | `native/sbwebserver/src/http_server.c:545` (`normal` route dispatch), `:571` (protected route selection), `:740` (event handler), `:804` onward (`http_server_run`, listener, polling). [Source](../native/sbwebserver/src/http_server.c) |
| S3 | `native/sbwebserver/src/portal.c:461` (identity), `:586` (Host), `:633` (HTTPS listener), `:660` (port selection), `:707` (TLS), `:724` (admission/timeouts), `:802` (rotation/status). `portal_tls_config.h:4` requires wolfSSL >=5.9.4. [Portal](../native/sbwebserver/src/portal.c) |
| S4 | `native/sbwebserver/src/auth.c:17` (limits), `:164` (cookies), `:214` (session), `:261` (revoke), `:312` (Origin), `:371`/`:392` (pairing limiter), `:485` (pair), `:574` (endpoints), `:638` (sensitive transport); `auth_store.inc` (remembered session persistence). [Authentication](../native/sbwebserver/src/auth.c) |
| S5 | `native/sbwebserver/src/remote.c`, `remote_internal_authorized()` (loopback + capability); `src/main.c:58` onward (no core dumps, signal lifecycle, args/music rendezvous). [Remote](../native/sbwebserver/src/remote.c), [main](../native/sbwebserver/src/main.c) |
| S6 | `native/sbwebserver/src/music_stream.c:145` (pthread worker), `music_stream_http.c:15`/`:49` onward (bounded stream state/IPC), `firmware.c:478`/`:576` (fork/wait), `image_render.c:1122`/`:1207` (worker lifecycle). [Music](../native/sbwebserver/src/music_stream.c) |
| S7 | `scripts/build-arm.sh:31` onward (musl toolchain, Baby/Fab4 flags, static wolfSSL), `native/sbwebserver/CMakeLists.txt:3` (sources), `:7` (poll), `:36` onward (host TLS); `scripts/build-music-session-arm.sh` (music variant). [ARM build](../scripts/build-arm.sh), [CMake](../native/sbwebserver/CMakeLists.txt) |
| S8 | `native/sbwebserver/web/index.html:5` (tabs), `web/js/app.js:13`/`:78` (pairing and cleanup/navigation), `packaging/build-package.sh` explicit index/CSS/JS copy statements. [UI](../native/sbwebserver/web/index.html), [packaging](../packaging/build-package.sh) |
| F1 | `C:/Projects/squeezeos/poky/meta-squeezeos/packages/busybox/files/defconfig:29–47` (Unicode/SUID/utmp), `:436–457` (shadow/login/PAM/securetty), `:357`/`:886`/`:930–932` (vi/top/ash/jobs); `conf/distro/squeezeos.conf:98` selects BusyBox 1.18.5. |
| F2 | `C:/Projects/squeezeos/src/imx25/patches/logitech/baby-config.patch:659–660` and `src/imx35/patches/logitech/fab4-dot.config.patch:737–738`: independently verified Unix98/legacy PTY settings. |
| F3 | `C:/Projects/squeezeos/poky/meta/packages/initscripts/initscripts-1.0/devpts.sh:10–26`: ptmx and devpts startup provisioning. `meta-squeezeos/packages/base-files/files/inittab:1–3`: shell/getty paths. No passwd or host-key contents were read. |
| F4 | `C:/Projects/squeezeos/poky/meta/packages/dropbear/dropbear.inc:11–39`: recipe patches/debug policy; `dropbear/allow-nopw.patch`: blank-password policy changes. These are build-source evidence, not proof of active options on a device. |
| F5 | `C:/Projects/squeezeos/poky/meta-squeezeos/packages/linux/linux-fab4_svn.bb:5–7` (2.6.26 base); `conf/distro/include/poky-external-csl2010q1.inc` (glibc provider lineage), machine `baby.conf`/`fab4.conf`. |
| E1 | Read-only image inspection: `/tmp/sb075-firmware-reference/bin/{busybox,sh,ash,login,vi}`, `usr/bin/{top,tail}`, `lib/libc.so.6`, `libcrypt-2.11.1.so`, `usr/sbin/dropbearmulti` version string. No firmware binary was executed. |
| E2 | SDK: `C:/Projects/SBHttpsProxy/build/toolchains/armv5-eabi--musl--stable-2020.02-2/arm-buildroot-linux-musleabi/sysroot/lib/libc.a`; `nm` symbols and `usr/include/asm-generic/ioctls.h:32,38`. No cross-compiled terminal or PTY experiment was run. |
| E3 | Historical device evidence: [VPN delivery](../docs/VPN_DELIVERY.md), [VPN readiness](../docs/VPN_READINESS_REVIEW.md), [crash archive activation](../docs/CRASH_LOG_ARCHIVE.md). Audit read-only SSH attempt on 192.168.1.83 timed out; no fresh observations substituted for historical ones. |
| E4 | `.local/web-terminal-wp0/assets.json`, `assets.py`, `inspect-local.sh`, `abi.sh`, `source-evidence.py`, `baseline-status.txt`: private reproducibility evidence. The report includes the key values so these ignored files are not required to understand the conclusions. |

**Recommendation:** proceed with the isolated, unprivileged WP1 described above. Keep production terminal disabled and do not deploy a shell until the account-policy, root-privilege, descendant-cleanup and per-platform hardware gates are resolved. This is a **CONDITIONAL GO**, not permission to expose root access or a claim that Baby/Fab4 terminal support has been demonstrated.
