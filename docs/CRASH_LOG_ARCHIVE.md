# Local firmware crash reports

Standalone Base keeps firmware crash reports locally instead of forwarding them
to the retired cloud crash collector. The firmware's CrashLog meta scans only
`/root/crashlog.*`; its sender reads each complete report into the Jive VM and
retains failed uploads for later attempts. An accumulation can therefore add
startup memory and CPU pressure. Archiving addresses that retry path, rather
than assuming that all underlying crashes have the same cause.

## Startup and preservation

- The storage boot helper archives reports after Extended Storage is mounted,
  before Jive starts.
- Base's meta also installs a `crashLog` service interception before loading
  the Base runtime. AppletManager registers metas before configuring them, so
  this precedes the firmware CrashLog scan. Later automatic calls are handled
  locally too. Other services and the user's firmware `sendLog` preference are
  unchanged.
- The native helper copies with bounded buffers, verifies the bytes and stable
  source identity, flushes the archive, and only then removes the original.
  It rejects links and special files. If archiving fails, the source is retained
  and the Base interception still suppresses the cloud upload. No report body
  is loaded into Lua.

The destination is `/mnt/sbdata/crashlogs` when the validated sbdata mount is
available, otherwise `/etc/standalonebase-crashlogs`. These directories are
outside the uploader scan and outside the static web root. Archive directories
are owner-only 0700 and report files are 0600. Downloading leaves the archive
intact; there is no automatic deletion of archived reports.

## Web interface

Open **System Logs → Archived crash reports**. Each file has a download link.
The list and streaming download use the existing browser-pairing authorization:

- `GET /api/logs/crashlogs`
- `GET /api/logs/crashlogs/download?file=REPORT_NAME`

Only validated archive basenames are accepted. The server opens reports without
following links and pins the verified inode for streaming, including Range
requests. It never accepts an arbitrary filesystem path. Responses are marked
`no-store`. These read-only routes also work in read-only portal mode.

## Development Radio checkpoint, 21 November 2026

On the original development Baby, now 192.168.1.83, the firmware setting was
`sendLog=true`. One report remained in `/root`; it was archived successfully
and its MD5 was verified against the original. A backed-up, syntax-checked
`rcS.local` addition invokes a dedicated retained archive helper after the
existing storage hook and before Jive. No restart was performed for that
operation. The dedicated helper does not replace the existing storage boot
helper or change its UBI behavior.

The source adds the archive service and web interface. Native tests cover
preservation, bounded memory, permissions and symlink refusal. Integration tests
cover paired/unauthenticated access, complete and Range downloads, traversal,
NUL and hardlink refusal. Lua tests cover ordering before failed Base startup,
failed-archive upload suppression and retry debouncing; the UI test executes the
actual page code and checks its download links.

Private device proofs and build artifacts are in
`.local/crash-archive-20261121/`. The public installation feeds remain unchanged.

## Approved activation

The updated 94-file Baby package was installed on 192.168.1.83 after explicit
approval, with one controlled Jive restart. The active tree matched the prior
receipt; both that tree and the previous completed transaction were preserved
and verified on the workstation before rotating the rollback slot. Every staged
and committed file matched the new package checksums.

The paired HTTPS archive list returned 200 and downloading the retained report
returned its expected 28,313 bytes and MD5. The first UI asset check used an
incorrect `/js/logs.js` URL (the actual asset is `/logs.js`). Before the corrected
asset and unauthenticated-access checks could run, SSH to the Radio timed out
twice. No second restart was issued. Device display/network confirmation is
pending; runtime stability and those remaining live checks are not yet verified.
Private receipts and backups are under `.local/crash-archive-20261121/`.
