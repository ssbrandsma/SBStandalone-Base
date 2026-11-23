#requires -Version 5.1
<#
Run in Windows PowerShell:
  powershell.exe -NoProfile -ExecutionPolicy Bypass -File .\Repair-AppletRollback.ps1
Requires Windows OpenSSH Client (ssh.exe and scp.exe). No Python or modules.
Only archives an occupied older rollback slot; never deletes applets or backups.
#>
[CmdletBinding()]
param(
    [string]$RadioAddress,
    [string]$BackupDirectory = (Join-Path ([Environment]::GetFolderPath('MyDocuments')) 'Squeezebox-Recovery')
)
$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest
try {
    if (-not $RadioAddress) { $RadioAddress = Read-Host 'Radio IP address' }
    $parsedAddress = $null
    if (-not [Net.IPAddress]::TryParse($RadioAddress, [ref]$parsedAddress) -or
        $parsedAddress.AddressFamily -ne [Net.Sockets.AddressFamily]::InterNetwork) {
        throw 'Enter an IPv4 address, for example 192.168.1.50.'
    }
    $ssh = (Get-Command ssh.exe -ErrorAction Stop).Source
    $scp = (Get-Command scp.exe -ErrorAction Stop).Source
    $connection = "root@$RadioAddress"
    # Compatibility with the Radio's old Dropbear. Host-key checking stays on.
    $sshOptions = @('-o','StrictHostKeyChecking=ask','-o','ConnectTimeout=15',
        '-o','HostKeyAlgorithms=+ssh-rsa','-o','PubkeyAcceptedAlgorithms=+ssh-rsa',
        '-o','KexAlgorithms=+diffie-hellman-group1-sha1')
    $parent = '/usr/share/jive/applets'
    $previous = "$parent/.standalone-previous"
    $current = "$parent/.standalone-install"
    function Invoke-Radio([string]$Command) {
        # A unique marker is required even if old Dropbear reports an odd exit code.
        $marker = 'SB_OK_' + [Guid]::NewGuid().ToString('N')
        $result = @(& $ssh @sshOptions $connection ("set -eu; " + $Command + "; echo " + $marker))
        if ($result.Count -eq 0 -or $result[-1] -cne $marker) {
            throw 'Radio command did not complete. Nothing further will be changed.'
        }
        return ((($result | Select-Object -SkipLast 1) -join "`n").Replace("`r`n", "`n"))
    }
    function Read-Receipt([string]$Text) {
        $r = $Text | ConvertFrom-Json
        if ($r.schema -cne 'SB_APPLET_INSTALL_1' -or $r.parent -cne $parent -or
            $r.state -cnotin @('COMMITTED_ON_DISK','ROLLED_BACK')) {
            throw 'Unfinished or unknown installation receipt. Expert recovery is required.'
        }
        $rows = @($r.applets.PSObject.Properties)
        if ($rows.Count -lt 1 -or $rows.Count -gt 32) { throw 'Invalid applet receipt.' }
        foreach ($row in $rows) {
            if ($row.Name -cnotmatch '^[A-Za-z0-9_]{1,64}$') { throw 'Unsafe applet name.' }
            if ($row.Value.existed -isnot [bool]) { throw 'Invalid receipt existence flag.' }
            foreach ($item in @($row.Value.old.PSObject.Properties)) {
                if ($item.Name -cnotmatch '^[A-Za-z0-9_. /-]+$' -or
                    $item.Name -match '(^|/)\.\.?(/|$)' -or $item.Name.StartsWith('/') -or
                    $item.Value -cnotmatch '^[a-fA-F0-9]{40}$') { throw 'Unsafe receipt inventory.' }
            }
        }
        return $r
    }
    Write-Host 'Close the applet installer on the Radio and in any browser. Do not install anything during this repair.'
    Write-Host 'SSH may ask for the password several times. Typing it shows no characters.'
    Write-Host 'On first connection, accept the SSH host key only after confirming the IP belongs to your Radio.'
    if ((Read-Host 'Ready? Type YES') -cne 'YES') { throw 'Cancelled.' }
    $guard = "test -d '$previous'; test ! -L '$previous'; test -d '$current'; test ! -L '$current'; test ! -e '$previous/receipt.json.new'; test ! -e '$current/receipt.json.new'"
    # Reject symlinks/special files and unexplained staging content.
    $null = Invoke-Radio "$guard; test -z `"`$(find '$previous' ! -type d ! -type f -print)`"; test -z `"`$(find '$current' ! -type d ! -type f -print)`"; test -d '$previous/new'; test -d '$current/new'; test -z `"`$(find '$previous/new' '$current/new' -type f -print)`""
    $olderText = Invoke-Radio "cat '$previous/receipt.json'"
    $older = Read-Receipt $olderText
    $latestText = Invoke-Radio "cat '$current/receipt.json'"
    $null = Read-Receipt $latestText
    $receiptHashes = Invoke-Radio "sha1sum '$current/receipt.json' '$previous/receipt.json'"
    $hashes = @($receiptHashes -split "`n" | ForEach-Object { ($_ -split ' ')[0] })
    if ($hashes.Count -ne 2 -or @($hashes | Where-Object { $_ -cnotmatch '^[a-fA-F0-9]{40}$' }).Count) { throw 'Cannot attest receipts.' }
    $manifestCommand = "cd '$previous'; find . -type f -exec sha1sum '{}' ';'"
    $manifest = Invoke-Radio $manifestCommand
    $expected = @{}
    foreach ($line in ($manifest -split "`n")) {
        if ($line -cnotmatch '^([a-fA-F0-9]{40})  \./([A-Za-z0-9_. /-]+)$') { throw 'Unsafe or unsupported backup filename.' }
        $relative = $Matches[2]
        if ($relative -match '(^|/)\.\.?(/|$)' -or $expected.ContainsKey($relative)) { throw 'Invalid backup inventory.' }
        $expected[$relative] = $Matches[1].ToLowerInvariant()
    }
    if (-not $expected.ContainsKey('receipt.json') -or $expected.Count -gt 8193) { throw 'Invalid backup inventory size.' }
    if ($expected['receipt.json'] -cne $hashes[1].ToLowerInvariant()) { throw 'Older receipt changed during inspection.' }
    $destination = [IO.Path]::GetFullPath((Join-Path $BackupDirectory ($RadioAddress + '-' + (Get-Date -Format 'yyyyMMdd-HHmmss') + '-' + [Guid]::NewGuid().ToString('N').Substring(0,8))))
    $null = New-Item -ItemType Directory -Path $destination
    # Restrict potentially private rollback files to the current Windows account.
    $principal = [Security.Principal.WindowsIdentity]::GetCurrent().Name
    & icacls.exe $destination /inheritance:r /grant:r "$($principal):(OI)(CI)F" | Out-Null
    if ($LASTEXITCODE -ne 0) { throw 'Cannot protect the local backup folder.' }
    [IO.File]::WriteAllText((Join-Path $destination 'remote-sha1.txt'), $manifest)
    [IO.File]::WriteAllText((Join-Path $destination 'latest-receipt.json'), $latestText)
    Write-Host "Saving backup to $destination"
    # -O selects legacy SCP: old Radio firmware has no SFTP server.
    & $scp @sshOptions -O -r "${connection}:$previous" $destination
    if ($LASTEXITCODE -ne 0) { throw 'Backup transfer failed. The Radio backup was not moved.' }
    $copy = Join-Path $destination '.standalone-previous'
    $localFiles = @(Get-ChildItem -LiteralPath $copy -Recurse -File -Force)
    if ($localFiles.Count -ne $expected.Count) { throw 'Backup file count differs. Stopping.' }
    foreach ($file in $localFiles) {
        $relative = $file.FullName.Substring($copy.Length + 1).Replace('\','/')
        if (-not $expected.ContainsKey($relative) -or
            (Get-FileHash -LiteralPath $file.FullName -Algorithm SHA1).Hash.ToLowerInvariant() -cne $expected[$relative]) {
            throw "Backup verification failed: $relative"
        }
    }
    # Verify retained old applets against their original transaction inventories.
    $recordedOld = @{}
    foreach ($row in @($older.applets.PSObject.Properties)) {
        if ($older.state -ceq 'COMMITTED_ON_DISK' -and $row.Value.existed) {
            foreach ($item in @($row.Value.old.PSObject.Properties)) {
                $recordedOld['old/' + $row.Name + '/' + $item.Name] = $item.Value.ToLowerInvariant()
            }
        }
    }
    foreach ($name in @($expected.Keys | Where-Object { $_.StartsWith('old/') })) {
        if (-not $recordedOld.ContainsKey($name) -or $recordedOld[$name] -cne $expected[$name]) { throw 'Rollback files do not match the receipt.' }
    }
    foreach ($name in $recordedOld.Keys) {
        if (-not $expected.ContainsKey($name)) { throw 'A rollback file is missing.' }
    }
    Write-Host 'PC backup and rollback inventory verified. No applet or backup will be deleted.'
    if ((Read-Host 'Type ARCHIVE to free the older rollback slot') -cne 'ARCHIVE') { throw 'Cancelled; verified PC backup retained.' }
    # Recheck both receipts and the complete older inventory immediately before rename.
    if ((Invoke-Radio "cat '$current/receipt.json'") -cne $latestText -or
        (Invoke-Radio "cat '$previous/receipt.json'") -cne $olderText -or
        (Invoke-Radio $manifestCommand) -cne $manifest) { throw 'Installation state changed. Stopping.' }
    $archive = "$parent/.standalone-archive-" + [Guid]::NewGuid().ToString('N')
    $null = Invoke-Radio "$guard; test `"`$(sha1sum '$current/receipt.json' | cut -d' ' -f1)`" = '$($hashes[0])'; test `"`$(sha1sum '$previous/receipt.json' | cut -d' ' -f1)`" = '$($hashes[1])'; test ! -e '$archive'; mv '$previous' '$archive'; sync; test ! -e '$previous'; test -f '$archive/receipt.json'"
    [IO.File]::WriteAllText((Join-Path $destination 'repair-result.txt'), "Archived on Radio: $archive`r`nVerified PC backup: $copy`r`n")
    Write-Host "SUCCESS. Older backup preserved on the Radio at $archive"
    Write-Host "PC backup: $destination"
    Write-Host 'Retry the applet installation. No reboot is required for this repair.'
    Write-Host 'This frees one rollback slot; it does not fix the experimental installer permanently.'
    Write-Host 'The archived backup still uses Radio storage. Keep it until a supported cleanup is available.'
} catch {
    Write-Host ("STOPPED: " + $_.Exception.Message) -ForegroundColor Red
    Write-Host 'Do not delete installer folders manually. Keep any backup and contact the person assisting you.'
    exit 1
}
