# WP1 host-only terminal fixture

This is a separate CMake project, **not part of any Base service or package**.
It refuses UID/GID 0 and root supplementary groups, and requires host
`PR_SET_NO_NEW_PRIVS` so setuid/file capabilities cannot elevate the fixture.
It uses disposable fixture
tokens, never Linux credentials. HTTP/WS is permitted only on `127.0.0.1` for
this development fixture. This is not production authentication or a sandbox.

See [the WP1 report](../../research/STANDALONE_BASE_WEB_TERMINAL_WP1.md) for
measurements, limitations and the WP2 integration proposal.

## Build and test on Linux / WSL

From the repository root, in a POSIX shell:

```sh
python3 tools/web-terminal-poc/fetch-assets.py
cmake -S tools/web-terminal-poc -B /tmp/sb-terminal-wp1-build
cmake --build /tmp/sb-terminal-wp1-build -j2
ctest --test-dir /tmp/sb-terminal-wp1-build --output-on-failure
```

The pinned vendor files and notices are included; fetching is only necessary to
reproduce/verify them. No npm install or Node.js runtime is needed.

Run the integration tests **as an existing non-root user** with `top`, Python 3,
and vi available on the host:

```sh
python3 tools/web-terminal-poc/tests/test_poc.py \
  --build /tmp/sb-terminal-wp1-build \
  --web "$PWD/tools/web-terminal-poc/web" \
  --vi /usr/bin/vi --results /tmp/wp1-host-results.json
```

If the WSL development shell is root, the validated alternative uses the existing
`nobody` identity without changing any account:

```sh
mkdir -p /tmp/sb-terminal-wp1-results
chown 65534:65534 /tmp/sb-terminal-wp1-results
setpriv --reuid=65534 --regid=65534 --clear-groups \
  python3 "$PWD/tools/web-terminal-poc/tests/test_poc.py" \
  --build /tmp/sb-terminal-wp1-build \
  --web "$PWD/tools/web-terminal-poc/web" \
  --vi /tmp/sb-terminal-wp1-host-tools/extracted/usr/bin/vim.tiny \
  --results /tmp/sb-terminal-wp1-results/tests.json
```

That vi path is the optional host-only package extraction used in validation:

```sh
mkdir -p /tmp/sb-terminal-wp1-host-tools
(cd /tmp/sb-terminal-wp1-host-tools && apt-get download vim-tiny && \
 dpkg-deb -x vim-tiny*.deb extracted)
```

It extracts an Ubuntu development-host editor; it does not install a package,
change accounts, or run anything on a Radio/Touch. Prefer an already installed
host vi if present. These commands assume the validated Ubuntu x86-64 host;
other Linux distributions should use their own existing vi executable.

## Open the actual browser terminal

Use a fresh state-directory path; the launcher refuses to reuse an existing one:

```sh
python3 tools/web-terminal-poc/run.py --build /tmp/sb-terminal-wp1-build \
  --state-dir /tmp/my-fresh-wp1-demo --port 19088 --seconds 300
```

Run this as a non-root user, or prefix it with the `setpriv` command above.
Open `http://127.0.0.1:19088/`, read the disposable token from the owner-only
`/tmp/my-fresh-wp1-demo/fixture.token` locally, and enter it into the fixture form.
Do not enter an OS password. The field clears immediately. Use Disconnect when
finished. The launcher stops after five minutes by default, removes the token,
and terminates its harness cleanly. Scratch files remain in the state directory.

Browser automation requires development-host Python Playwright and a browser;
these are not dependencies of the C fixture or of the device:

```sh
python3 tools/web-terminal-poc/tests/test_browser.py \
  --url http://127.0.0.1:19088/ \
  --token-file /tmp/my-fresh-wp1-demo/fixture.token \
  --state-dir /tmp/my-fresh-wp1-demo \
  --vi /usr/bin/vi --channel chrome --output /tmp/wp1-browser-proof
```

The browser test was run from Windows Chrome against WSL localhost forwarding.
Windows token/state paths can be supplied as
`\\wsl.localhost\SBVPNValidation\tmp\my-fresh-wp1-demo\...`. No browser CSP
bypass is used. The editor path is a Linux path because it is typed into the
unprivileged host shell.

## Independent target link checks

```sh
ARM_TOOLCHAIN_DIR=/mnt/c/Projects/SBHttpsProxy/build/toolchains/armv5-eabi--musl--stable-2020.02-2 \
  sh tools/web-terminal-poc/cross-check.sh /tmp/sb-terminal-wp1-arm
```

Both ARM mains return 77 immediately. Their actual supervisor/harness functions
are deliberately retained by the linker for size/symbol verification. **Do not
deploy or execute these link-check artifacts on devices.** They are not applet
packages. No production build file references this directory.

## Protocol and ownership

The private Unix `SOCK_SEQPACKET` channel uses an eight-byte header: ASCII
`SBT1`, one-byte message type, zero flags, big-endian two-byte payload length.
Payloads are capped at 4,096 bytes. Types are input, resize (two big-endian
16-bit dimensions), close, output, ready shell PID, foreground group and start.
Truncated/oversized datagrams, invalid versions/flags/types/sizes are fatal.
The supervisor has no listener and starts no PTY until START arrives over the
validated inherited channel.

WebSocket binary frames contain PTY bytes, at most 8,192 bytes per message.
Text controls are exactly `Rrrrccc` (three decimal digits for each dimension) or
`close`. Client UID, command, environment and shell fields do not exist.
The shell is fixed `/bin/sh -i` with a fixed minimal environment. Input is
interactive terminal data, not concatenated into a shell command or `sh -c`.

WS framing requires masking, FIN, no reserved bits and allowed opcodes. WP1
rejects fragmentation rather than implementing generic fragmented reassembly.
Chrome's compression offer is accepted only as an **unnegotiated offer**;
the server never enables compression and rejects RSV-marked frames.

The launcher thread owns blocking spawn/wait/reaping. The event loop owns
nonblocking, bounded IPC and WS queues. The supervisor owns PTY I/O, controlling
TTY, termios and normal foreground/background job cleanup. It signals only
kernel-confirmed members of its own terminal session, not unrelated processes.
Host subreaping and parent-death handling cover forced-crash tests. Legacy
kernel availability of those enhancements still requires WP4 validation.

The limits are deliberate fixture policy: one pending/active session, eight
HTTP peers, 256 descriptors, 12 KiB receive cap, 32 KiB input queue, 64 KiB WS
send high water, bounded IPC socket buffers, 4 KiB/4-packet I/O slices, 2 s
slow-output close, 5 s blocked-input close, 5 s pings/15 s dead-peer timeout,
60 s user inactivity and 5 min session lifetime. Pongs do not extend user idle.

This does **not** contain a malicious user who deliberately detaches sessions
or starts a resource-exhausting command. In particular it
does not solve containment of an arbitrary root shell on legacy Linux. WP2
authentication, privilege policy and production HTTPS/session integration are
explicitly absent.

The required host `no_new_privs` and subreaper guards are newer than the device
kernel. They are deliberate fixture requirements, not runtime compatibility
claims for Linux 2.6.26. ARM mains are link-check-only; WP2/WP4 must define the
actual legacy-kernel privilege/lifecycle policy separately.
