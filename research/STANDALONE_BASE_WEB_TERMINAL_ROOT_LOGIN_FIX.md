# Baby root login: diagnosis and replacement candidate

23 November 2026. Target inspected read-only: 192.168.1.82, Baby,
SqueezeOS 9.0.2 r17160, Linux 2.6.26.8-rt16, ARMv5.
**The replacement has not been installed. No account, shadow, SSH or login-policy
file on the device was changed.**

## Root cause

The device's existing `/etc/shadow` is root:root **0644**. The deployed adapter
calls `sbt_trusted("/etc/shadow", 1)`, whose secret-file condition rejects any
world permission: `0644 & 0007` is nonzero. It therefore rejects this valid
SqueezeOS account database **before `getspnam_r` or password verification**.
SSH succeeds because this additional confidentiality precondition is not the
device's BusyBox/Dropbear account-denial policy.

Read-only inspection confirmed trusted root-owned parent directories and
BusyBox target, `/bin/login` and `/bin/sh` symlinks to BusyBox, files-only NSS,
absent `/etc/shells` and `/etc/securetty`, and valid root aging fields
(`lastchange=13826`, `max=99999`, no account expiry). No device password hash
was printed or exported. MD5-crypt was supplied as verified target information.

The unchanged old host helper rejects matching synthetic MD5/0644 accounts.
The fixed adapter accepts them. **MD5-crypt itself is compatible with the exact
ARM/musl toolchain; it was not the verified blocker.** Real-device shell success
still needs acceptance after separately authorized replacement.

## Flow and every original generic-denial category

`terminal.c` validates HTTPS/pairing/Origin/policy/attachment, creates the private
IPC and starts the fixed helper. The first WSS message becomes an AUTH packet.
`helper.c` validates its environment; `account.c` validates the SqueezeOS profile,
account, policy, shadow and hash. Only then does the helper allocate a PTY,
establish identity and exec the shell. A CLOEXEC proof pipe precedes READY.

The old empty DENIED packet discarded these distinctions:

| Stage | Conditions that could lead to the generic denial |
| --- | --- |
| Environment | Non-root helper; invalid private socket; descriptor scrub, core limit or parent-death setup failure; unsupported BusyBox/version/passwd/PAM/NSS configuration |
| Authentication input | Timeout, cancellation/EOF, malformed/truncated AUTH packet, invalid root flag, username or credential lengths |
| Account lookup | Lookup error, missing account, oversized account fields, non-absolute home; shadow lookup error or missing shadow record |
| Account policy | Root permission/UID-0 alias denial; untrusted, non-executable or unapproved shell; non-root nologin; untrusted shadow; invalid clock, must-change/future/expired account or password; empty/locked password; unsupported hash/round count |
| Password verification | `crypt_r` error/unsupported result or password mismatch |
| PTY/session setup | Allocation/nonblocking/ownership/mode failure; securetty denial; proof pipe/fork/setsid/controlling-terminal/stdio/descriptor failures |
| Identity/shell | Supplementary group, GID, UID or identity verification failure; inaccessible home; shell exec failure; failed/timed-out exec proof |

Helper failures before the worker can send a packet, abrupt signals and
post-READY transport failures may instead produce a disconnect. They are not
evidence of a bad password. A successfully executed shell that subsequently
exits (including startup-file failure) remains an actual shell exit/status,
not an authentication rejection.

## Exact production changes

- `native/sbterminal/policy.h`: explicit observed **9.0.2 r17160** compatibility
  profile for a regular root:root shadow file with mode exactly 0644. Trusted
  supplied/canonical parents, root ownership and no group/world write access
  remain mandatory. Other profiles retain the original private-shadow rule.
  No chmod, password mutation or authentication bypass is performed.
- `native/sbterminal/diagnostic.h`: 61 stable reason codes grouped by environment,
  account, policy, hash, authentication, PTY, identity, shell and transport.
- `native/sbterminal/account.c`, `account.h`: return reason/OS-error metadata;
  retain every password, lock, expiry, root-permission and identity check; erase
  lookup buffers on negative paths too. Preserve MD5/SHA crypt verification.
- `native/sbterminal/helper.c`: a single authoritative DENIED packet carries
  reason and errno (two big-endian uint32 values). Pre-exec child failures send
  the same bounded metadata through the CLOEXEC proof pipe. Distinguish exec
  failure, identity failure, proof failure and early signal; never infer login
  from a prompt or silently start root after failure.
- `native/sbwebserver/src/terminal.c`: accepts legacy empty and new eight-byte
  denial payloads; logs metadata-only structured AUTHPRIV/NOTICE records through
  syslog; distinguishes session-setup failure in the browser. Credential/account
  failures stay generic. Setup failures do not increment the bad-password
  counter; the global attachment-rate and singleton budgets still apply.
  Launcher/abnormal-helper failures have fallback reason codes.

The readable-shadow profile recognizes an existing firmware configuration;
it does not make any file more readable, skip hash verification, or admit a
writable/untrusted database. Its pre-existing confidentiality properties are
not repaired by changing the device's login policy.

Example internal record, with no account/credential/output fields:

```json
{"event":"terminal_failure","stage":"policy","reason":"POLICY_SHADOW_TRUST","errno":0}
```

Codes include `HASH_MISMATCH`, `PTY_OPEN`, `IDENTITY_GROUPS`, `IDENTITY_UID`,
`IDENTITY_HOME`, `SHELL_EXEC` and `SHELL_PROOF_TIMEOUT`. The complete catalog is
[diagnostic-codes.json](web-terminal-root-login-fix-evidence/diagnostic-codes.json).
Only constant stage/reason names and numeric errors are logged. No password,
hash, raw AUTH frame, username, terminal input or output is included. Syslog
delivery depends on the device logger; inspect the filtered `terminal_failure`
records in System Logs/messages after replacement. No new log daemon is added.

## Test and build evidence

Tests changed/added:
`tests/terminal/test_terminal.py`, `test_account_probe.c`, `test_arm_account.py`,
`serve_browser.py`, `test_browser.py`.

- Synthetic root reproduces MD5-crypt, UID/GID 0, BusyBox symlinks, files-only NSS,
  home `/root`, no shells/securetty, the device aging fields and shadow 0644.
  Host PTY tests use Dash behind the equivalent symlink layout. ARM account
  probes use the device's public BusyBox file for trust checks, not shell exec.
  They mount proc like the Radio to exercise musl canonicalization without
  stubbing or bypassing path checks. Actual BusyBox startup on the old kernel
  remains a controlled hardware acceptance item.
- Host suite has 26 cases: ordinary has one music-only skip; music exercises
  the concurrent-stream case. New coverage tests positive MD5 login, unsupported
  0644 profiles, writable files/targets, wrong password, PTY allocation failure,
  shell exec failure, home failure and structured diagnostic redaction.
- The diagnostic log is checked for absence of synthetic password/hash sentinels
  and terminal input. Existing root/non-root, lock/expiry, timeout/rate, session
  revocation, crash and cleanup tests remain present.
- **11 account cases per ARM target** pass under QEMU arm926/arm1136, using
  production `account.c`, static musl, GCC 8.4 and the production ARM flags from
  `armv5-eabi--musl--stable-2020.02-2`. Correct MD5 succeeds; wrong password,
  missing root permission, writable/non-root-owned shadow, untrusted BusyBox,
  lock/must-change/expiry and unsupported readable-shadow profiles are denied.
  The public BusyBox executable was copied read-only for canonical-path tests.
  The probe runs synthetic accounts only and never starts a shell or PTY.
- Actual Chrome HTTPS/WSS passes with the MD5/0644 profile: bad password denied,
  fresh root login, password clearing, top/vi, paste, resize and disablement.
- Baby/Fab4 static helpers and normal/music webservers rebuild. Package
  verification covers target CPU, static linkage, member bytes, executable modes,
  disabled defaults, notices and exclusion of operational test hooks/probes.

Final regression results and package hashes are in the adjacent evidence folder.
The serial CTest run covered 163 cases: 160 passed initially, two failed and
`upnp_vpn_interface` was explicitly skipped by its environment prerequisite.
The playback case failed an idle-condition deadline; the maintenance case
missed its child-exit evidence file. Both pass isolated reruns without runtime
changes. Thus all 162 runnable cases pass across the full run and reruns;
this is not presented as a single clean run. Both 26-case terminal suites pass
(ordinary has the intentional music-only skip). The unchanged WP1 suite passes
15 integration cases and its protocol unit test.
QEMU verifies ARM ABI/musl authentication; it does not emulate the old kernel's
PTY lifecycle or establish real-device shell acceptance.

## Safe replacement plan

1. Keep the verified current package and deployment backups. Confirm device
   identity and the candidate SHA-256 from
   [release-verification.json](web-terminal-root-login-fix-evidence/release-verification.json).
   New candidates are in `.local/terminal-root-fix/dist/`, still version 0.7.5;
   the previously deployed ZIPs remain unchanged in `.local/web-terminal-wp2/dist/`.
2. Disable Terminal through HTTPS before replacement. Preserve pairing,
   certificates, VPN credentials and all account/SSH/policy files. Preserve a
   private settings backup; do not export shadow or password data into evidence.
3. Recheck free space. The Radio was low on storage at the prior deployment.
   Verify rollback archives off-device before the installer archives any older
   slot. Do not delete firmware, applets or rollback directories blindly.
4. Replace the **complete matching package**, including helper and webserver,
   through the qualified transactional installer. Never overwrite a mapped
   executable in place, or replace only one side of the changed IPC protocol.
   Obtain explicit approval for the required controlled Jive restart; no reboot,
   firmware update or password reset is needed.
5. Confirm the expected file hashes, helper root ownership/mode 0755, process
   health, TLS fingerprint continuity and disabled terminal state. Re-enable
   Terminal/root only for the controlled test. Enter the existing Linux password
   directly in HTTPS; do not paste it into logs or a support conversation.
6. Verify `id`, `pwd`, resize, disconnect and absence of residual shell/helper.
   A wrong password must still yield the generic rejection and `HASH_MISMATCH`.
   If setup fails, inspect only the structured reason records and stop testing;
   do not chmod shadow, bypass checks, or change SSH/login policy.
7. If necessary, disable Terminal and restore the verified previous full
   package/settings using the existing rollback procedure and an approved
   restart. The original device accounts and credentials remain unchanged.
