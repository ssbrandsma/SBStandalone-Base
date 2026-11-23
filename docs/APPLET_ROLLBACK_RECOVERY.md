# Freeing a blocked experimental installer rollback slot

Use [Repair-AppletRollback.ps1](../scripts/Repair-AppletRollback.ps1) when experimental Base 0.7.5 reports “Previous rollback slot must be archived before another installation”. It is not a general storage repair or an unfinished-installation recovery tool.

## Instructions for the Radio owner

1. Enable SSH using the Radio's menu. Note the Radio's IPv4 address and SSH password.
2. Save `Repair-AppletRollback.ps1` on the Windows PC. Connect the PC to the same trusted network as the Radio.
3. Close the applet installer on the Radio and in any browser. Do not start other installations while the script runs.
4. Open Windows PowerShell in the folder containing the script and run:

   ```powershell
   powershell.exe -NoProfile -ExecutionPolicy Bypass -File .\Repair-AppletRollback.ps1
   ```

   This execution-policy setting applies only to that process. No administrator privileges are needed if Windows OpenSSH Client is already installed. If `ssh.exe` or `scp.exe` is missing, install **OpenSSH Client** through Windows Optional Features, then retry.

5. Enter the Radio's address. Type `YES` when ready. The first connection may ask you to accept an SSH host key; confirm the IP belongs to your Radio before accepting it. A changed host-key warning must be investigated, not bypassed.
6. Enter the SSH password whenever prompted. It is normal for no characters to appear while typing. The script does not store the password.
7. After the backup is verified, type `ARCHIVE` to free the older slot. Wait for `SUCCESS`, then retry installing the desired applet.

Backups are stored in `Documents\Squeezebox-Recovery` by default. The script prints the actual path. Keep this folder private; old applets may contain private configuration. It retains a second copy on the Radio in `.standalone-archive-<unique ID>`. No files are deleted and no reboot is performed. Archived files still consume Radio storage.

If the script says `STOPPED`, send the error text to the person assisting you. Do not send the backup contents, passwords, or pairing codes. Do not manually delete installer directories.

## Scope and limits

The script checks both receipts for known completed/rolled-back states, rejects unfinished staging and symlinks/special files, copies the older slot with legacy SCP, verifies every copied file's SHA-1, and verifies retained original applets against the older receipt. Before the rename it rechecks receipts and the older inventory. Host-key checking remains enabled; compatibility options permit the Radio's old SSH algorithms.

This is a one-slot maintenance operation. It does not fix 0.7.5's retention policy, prove 0.7.5 runtime safety, downgrade Base, or clear unfinished transactions. Future installations can fill the slots again. Do not use it concurrently with an installer. Use stable 0.7.3 where applicable; automatic downgrading is outside this script's scope.

Validation: Windows PowerShell syntax, receipt rejection checks, and a simulated complete recovery using mocked SSH/SCP and real local backup files were run. These are host checks, not physical Radio acceptance; no customer's Radio was modified while preparing this script.
