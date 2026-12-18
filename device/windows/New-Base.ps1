# SPDX-License-Identifier: MIT
#Requires -RunAsAdministrator
[CmdletBinding()]
param([Parameter(Mandatory)][string]$InstallWim,
      [Parameter(Mandatory)][string]$Out,
      [switch]$SerialKd)

. (Join-Path $PSScriptRoot 'Common.ps1')

function New-Esp([string]$ImagePath,[string]$ImageRoot,[string]$Evidence) {
    Assert-Windows $ImagePath $ImageRoot
    $windows = Join-Path $ImageRoot 'Windows'
    $export = Join-Path $Evidence 'esp-export'
    $note = Join-Path $Evidence 'bcd-enum.txt'
    $vhd = Join-Path $Evidence 'esp.vhdx'
    $markerPath = Join-Path $ImageRoot $marker
    [IO.File]::WriteAllText($markerPath,'N976N SEC90 / 23H2 22631.7714 / Professional / CPU0-5',[Text.Encoding]::ASCII)
    $before = @(Get-Disk)
    [FreshVolume]::Create($vhd,$espDiskBytes)
    Mount-DiskImage -ImagePath $vhd -NoDriveLetter -Access ReadWrite | Out-Null
    try {
        $disk=Get-OwnedDisk $vhd $before $espDiskBytes $false
        if ($disk.PartitionStyle -ne 'RAW') {throw 'Expected empty virtual ESP disk'}
        $disk | Initialize-Disk -PartitionStyle GPT | Out-Null
        $disk=Get-OwnedDisk $vhd $before $espDiskBytes $false
        $esp=New-Partition -DiskNumber $disk.Number -Size $espBytes -GptType '{c12a7328-f81f-11d2-ba4b-00a0c93ec93b}'
        if ($esp.DiskNumber -ne $disk.Number -or $esp.Size -ne $espBytes) {throw 'Invalid scratch ESP'}
        $esp | Format-Volume -FileSystem FAT32 -AllocationUnitSize 4096 -NewFileSystemLabel 'N976ESP' -Confirm:$false | Out-Null
        $tempRoot=Get-ImageRoot $esp
        $letter=$tempRoot[0]
        & (Join-Path $windows 'System32\bcdboot.exe') $windows /l ko-KR /s "${letter}:" /f UEFI /c /offline
        if ($LASTEXITCODE) {throw "BCDBoot failed $LASTEXITCODE"}
        $store = Join-Path $tempRoot 'EFI\Microsoft\Boot\BCD'
        $bcdedit = Join-Path $windows 'System32\bcdedit.exe'
        function Edit([string[]]$Parameters) {
            $msg = & $bcdedit /store $store @Parameters
            if ($LASTEXITCODE) {throw ("BCD operation failed: " + ($msg -join ' '))}
            $msg
        }
        Edit @('/set','{bootmgr}','device','boot')
        Edit @('/set','{default}','device',"locate=\$marker")
        Edit @('/set','{default}','osdevice',"locate=\$marker")
        Edit @('/set','{default}','testsigning','on')
        $managerText = (Edit @('/enum','{bootmgr}','/v')) -join [Environment]::NewLine
        $loaderText = (Edit @('/enum','{default}','/v')) -join [Environment]::NewLine
        $pattern = '(?im)^\s*resumeobject\s+(\{[0-9a-f-]{36}\})\s*$'
        $m = [regex]::Matches($managerText,$pattern)
        $l = [regex]::Matches($loaderText,$pattern)
        if ($m.Count -ne 1 -or $l.Count -ne 1 -or $m[0].Groups[1].Value -ine $l[0].Groups[1].Value) {throw 'Unexpected resume topology'}
        $resumeId = $m[0].Groups[1].Value
        $resumeText = (Edit @('/enum',$resumeId,'/v')) -join [Environment]::NewLine
        if ($resumeText -notmatch ('(?im)^\s*device\s+partition=' + [regex]::Escape($ImageRoot.Substring(0,2)) + '\s*$') -or
            $resumeText -notmatch '(?im)^\s*path\s+\\Windows\\system32\\winresume\.efi\s*$') {throw 'Resume object is not the temporary VM disk object'}
        Edit @('/deletevalue','{bootmgr}','resumeobject')
        Edit @('/deletevalue','{default}','resumeobject')
        Edit @('/delete',$resumeId)
        if ($SerialKd) {
            $debugger = '{4636856e-540f-4170-a130-a84776f4c654}'
            Edit @('/set','{default}','nocrashautoreboot','on')
            Edit @('/set',$debugger,'debugtype','Serial')
            Edit @('/set',$debugger,'debugport','1')
            Edit @('/set',$debugger,'baudrate','115200')
            Edit @('/debug','{default}','on')
        }
        $loader = (Edit @('/enum','{default}','/v')) -join "`n"
        if (($loader -split [regex]::Escape("locate=\$marker")).Count -ne 3 -or
            $loader -notmatch '(?i)\\Windows\\system32\\winload\.efi' -or $loader -notmatch '(?i)testsigning' -or
            $loader -match '(?im)^\s*(numproc|nointegritychecks)\s+') {throw 'Reopened loader policy differs'}
        $all = Edit @('/enum','all','/v')
        $allText = $all -join [Environment]::NewLine
        if ($allText -match [regex]::Escape($resumeId) -or $allText -match '(?im)^\s*resumeobject\s+|partition=[a-z]:') {throw 'Temporary VM resume or drive binding remains'}
        $all | Out-File -LiteralPath $note -Encoding utf8
        if ((Hash (Join-Path $tempRoot 'EFI\Microsoft\Boot\bootmgfw.efi')) -ne $managerHash) {throw 'BCDBoot manager identity differs'}
        if ((Hash (Join-Path $tempRoot 'EFI\Boot\bootaa64.efi')) -ne $managerHash -or
            (Hash (Join-Path $tempRoot 'EFI\Microsoft\Boot\bootmgr.efi')) -ne (Hash (Join-Path $windows 'Boot\EFI\bootmgr.efi'))) {throw 'BCDBoot fallback or bootmgr differs'}
        New-Item -ItemType Directory -Path $export | Out-Null
        & robocopy (Join-Path $tempRoot 'EFI') (Join-Path $export 'EFI') /E /COPY:DAT /DCOPY:T /R:1 /W:1 /XJ /XF BCD.LOG BCD.LOG1 BCD.LOG2 | Out-Null
        if ($LASTEXITCODE -ge 8) {throw 'ESP export incomplete'}
        $exportBcd = Join-Path $export 'EFI\Microsoft\Boot\BCD'
        if ((Hash $exportBcd) -ne (Hash $store)) {throw 'Exported BCD differs'}
        Write-Receipt (Join-Path $Evidence 'bcd.json') ([ordered]@{
            boot_manager_sha256=$managerHash; bcd_sha256=(Hash $exportBcd); marker=$marker
            marker_sha256=(Hash $markerPath); osdevice="locate=\$marker"; device="locate=\$marker"
            index=3; locale='ko-KR'; testsigning=$true; serial_kd=[bool]$SerialKd
            offline_mode=$true; bootex=$false
        })
    } finally {Dismount-DiskImage -ImagePath $vhd}
}

$InstallWim=Local-Path $InstallWim
$policy=Get-Content -LiteralPath (Join-Path $PSScriptRoot '..\profile.json') -Raw | ConvertFrom-Json
$wimHash=Hash $InstallWim
if ($wimHash -ne $policy.install_wim) {throw 'The install.wim hash is outside this tested media profile'}
$index=Get-WindowsImage -ImagePath $InstallWim -Index 3
if ($index.EditionId -ne 'Professional' -or $index.Architecture -notin @(12,'Arm64') -or
    $index.Languages -notcontains 'ko-KR') {throw 'Expected 23H2 ARM64 Korean Pro at index 3'}
$Out=New-Work $Out 42949672960
$path=Join-Path $Out 'windows.vhdx'
$before=@(Get-Disk)
[FreshVolume]::Create($path,$capacity)
Mount-DiskImage -ImagePath $path -NoDriveLetter -Access ReadWrite | Out-Null
try {
    $d=Get-OwnedDisk $path $before $capacity $false
    if ($d.PartitionStyle -ne 'RAW') {throw 'Expected empty virtual Windows disk'}
    $d | Initialize-Disk -PartitionStyle GPT | Out-Null
    $d=Get-OwnedDisk $path $before $capacity $false
    $part=New-Partition -DiskNumber $d.Number -Offset $offset -Size $volumeBytes -Alignment 4096 -GptType '{ebd0a0a2-b9e5-4433-87c0-68b6b72699c7}'
    $d=Get-OwnedDisk $path $before $capacity $false
    if ($part.DiskNumber -ne $d.Number -or $part.Offset -ne $offset -or $part.Size -ne $volumeBytes) {
        throw 'Unexpected scratch NTFS partition'
    }
    $part | Format-Volume -FileSystem NTFS -AllocationUnitSize 4096 -NewFileSystemLabel 'N976N23H2' -Confirm:$false | Out-Null
    $root=Get-ImageRoot $part
    $vol=$part | Get-Volume
    if ($vol.FileSystemType -ne 'NTFS' -or $vol.AllocationUnitSize -ne 4096 -or $vol.SizeRemaining -lt 64424509440) {
        throw 'Unexpected scratch volume'
    }
    $scratch=(New-Item -ItemType Directory -Path (Join-Path $Out 'scratch')).FullName
    $log=Join-Path $Out 'apply.log'
    & dism.exe /English /Apply-Image ("/ImageFile:"+$InstallWim) /Index:3 ("/ApplyDir:"+$root) /CheckIntegrity /Verify ("/ScratchDir:"+$scratch) ("/LogPath:"+$log)
    if ($LASTEXITCODE) {throw 'DISM /Apply-Image failed'}
    Assert-Windows $path $root
    New-Esp $path $root $Out
} finally {Dismount-DiskImage -ImagePath $path}

Read-Image $path $Out $false
Write-Receipt (Join-Path $Out 'base.json') ([ordered]@{
    wim_sha256=$wimHash; vhdx_sha256=(Hash $path); bcd_metadata_sha256=(Hash (Join-Path $Out 'bcd.json'))
    primary_sha256=(Hash (Join-Path $Out 'ntfs-primary.bin')); backup_sha256=(Hash (Join-Path $Out 'ntfs-backup.bin'))
    offset=$offset; bytes=$volumeBytes; sector=4096; index=3
})
