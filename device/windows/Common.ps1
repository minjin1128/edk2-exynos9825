# SPDX-License-Identifier: MIT
# Helpers for a dedicated, offline Windows ARM64 image-building environment.
$ErrorActionPreference = 'Stop'
$ProgressPreference = 'SilentlyContinue'
$volumeBytes = [int64]68719476736
$espDiskBytes = [int64]1140850688
$espBytes = [int64]1073741824
$offset = [uint64]9162457088
$capacity = $offset + $volumeBytes + 33554432
$managerHash = 'e2ce0a473287e57b0b473ba31a2eb6bb181c4727736a6dae94601b80f163897d'
$kernelHash = 'fe51c6d16a9a877e17538fd7bb77947c5ffbfdc46c4ba262cb22bf77097e7de2'
$marker = 'N976N23H2.ID'
if ($env:PROCESSOR_ARCHITECTURE -ne 'ARM64' -or $PSVersionTable.PSEdition -ne 'Desktop') {
    throw 'Use native ARM64 Windows PowerShell 5.1'
}
if (!('FreshVolume' -as [type])) { Add-Type -Path (Join-Path $PSScriptRoot 'VirtualImage.cs') }

function Hash($p) { (Get-FileHash -LiteralPath $p -Algorithm SHA256).Hash.ToLowerInvariant() }
function Write-Receipt($p,$data) {
    [IO.File]::WriteAllText($p,($data | ConvertTo-Json -Depth 8),[Text.UTF8Encoding]::new($false))
}
function Local-Path([string]$path) {
    $p = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($path)
    if ($p -notmatch '^[a-z]:\\[^:*?"<>|\[\]]+$' -or $p -match '[. ]$' -or
        [IO.DriveInfo]::new($p.Substring(0,3)).DriveType -notin @('Fixed','CDRom')) {
        throw "Expected a plain local file or directory path: $path"
    }
    for ($item=$p; $item; $item=Split-Path -Parent $item) {
        if ((Test-Path -LiteralPath $item) -and
            ((Get-Item -Force -LiteralPath $item).Attributes -band [IO.FileAttributes]::ReparsePoint)) {
            throw "Refusing reparse point $item"
        }
        if ($item.Length -le 3) {break}
    }
    return $p
}
function New-Work([string]$dir,[int64]$required) {
    $dir=Local-Path $dir
    $checkout=[IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..\..')).TrimEnd('\')+'\'
    if ($dir.StartsWith($checkout,[StringComparison]::OrdinalIgnoreCase)) {
        throw 'Keep generated images outside the checkout'
    }
    $drive=[IO.DriveInfo]::new($dir.Substring(0,3))
    if ($drive.DriveFormat -ne 'NTFS' -or $drive.AvailableFreeSpace -lt $required -or
        (Test-Path -LiteralPath $dir) -or !(Test-Path -LiteralPath (Split-Path $dir) -PathType Container)) {
        throw "Use a fresh directory on local NTFS with at least $required bytes free"
    }
    (New-Item -ItemType Directory -Path $dir).FullName
}
function Get-OwnedDisk($path,$before,$size,[bool]$readOnly) {
    $disks=@(Get-DiskImage -ImagePath $path | Get-Disk)
    if ($disks.Count -ne 1) {throw 'Expected one file-backed disk'}
    $d=$disks[0]
    if ($d.IsBoot -or $d.IsSystem -or $d.IsReadOnly -ne $readOnly -or
        $d.BusType -ne 'File Backed Virtual' -or $d.Size -ne $size -or
        $d.LogicalSectorSize -ne 4096 -or $d.PhysicalSectorSize -ne 4096 -or
        $before.Number -contains $d.Number -or @(Get-Disk).Count -ne $before.Count+1) {
        throw 'Disk identity, topology or 4Kn geometry changed'
    }
    $d
}
function Get-ImageRoot($part) {
    $letter=($part | Get-Volume).DriveLetter
    if (!$letter) {
        $letter=[char[]](90..71) | Where-Object {
            !(Get-PSDrive $_ -ErrorAction SilentlyContinue) -and
            !(Get-Partition -DriveLetter $_ -ErrorAction SilentlyContinue)
        } | Select-Object -First 1
        if (!$letter) {throw 'No free image drive letter'}
        $part | Set-Partition -NewDriveLetter $letter | Out-Null
    }
    $current=Get-Partition -DriveLetter $letter
    if ($current.Guid -ine $part.Guid -or $current.DiskNumber -ne $part.DiskNumber) {
        throw 'Mounted path no longer selects the new virtual partition'
    }
    return "$($letter):\"
}
function Assert-Windows($path,$root) {
    $disk=Get-DiskImage -ImagePath $path | Get-Disk
    $p=Get-Partition -DriveLetter $root[0]
    $kernel=Join-Path $root 'Windows\System32\ntoskrnl.exe'
    if (!$disk -or $disk.IsBoot -or $disk.IsSystem -or $disk.BusType -ne 'File Backed Virtual' -or
        $disk.Number -ne $p.DiskNumber -or $p.Size -ne $volumeBytes -or $p.Offset -ne $offset -or
        ($p | Get-Volume).Path -ine (Get-Volume -FilePath $kernel).Path -or
        (Hash $kernel) -ne $kernelHash -or (Hash (Join-Path $root 'Windows\Boot\EFI\bootmgfw.efi')) -ne $managerHash) {
        throw 'Unexpected Windows partition or image version'
    }
}
function Read-Image([string]$path,[string]$dir,[bool]$export,[bool]$sparse=$false) {
    if ($sparse -and !$export) {throw 'Sparse output requires a full export'}
    $before=@(Get-Disk)
    Mount-DiskImage -ImagePath $path -Access ReadOnly -NoDriveLetter | Out-Null
    try {
        $d=Get-OwnedDisk $path $before $capacity $true
        $parts=@(Get-Partition -DiskNumber $d.Number | Where-Object {$_.Offset -eq $offset -and $_.Size -eq $volumeBytes})
        if ($parts.Count -ne 1) {throw 'Missing 64 GiB candidate partition'}
        $root=Get-ImageRoot $parts[0]
        Assert-Windows $path $root
        & chkdsk.exe $root.Substring(0,2) | Out-File (Join-Path $dir 'chkdsk.txt')
        if ($LASTEXITCODE) {throw 'Read-only CHKDSK failed'}
        $d=Get-OwnedDisk $path $before $capacity $true
        [void][ServicedPartitionExport]::Copy($d.Number,$dir,$true)
        if ((Hash (Join-Path $dir 'ntfs-primary.bin')) -ne (Hash (Join-Path $dir 'ntfs-backup.bin'))) {
            throw 'Fresh 4Kn primary and backup boot records differ'
        }
        if ($export) {
            foreach ($leaf in 'ntfs-primary.bin','ntfs-backup.bin') {
                if ((Hash (Join-Path $dir $leaf)) -ne (Hash (Join-Path $Base $leaf))) {
                    throw 'The serviced NTFS boot sectors differ from the storage build inputs'
                }
            }
            $img=Join-Path $dir 'USERDATA.img'
            $digest=[ServicedPartitionExport]::Copy($d.Number,$img,$false,$sparse)
            if ($sparse -and !((Get-Item -LiteralPath $img).Attributes -band [IO.FileAttributes]::SparseFile)) {
                throw 'USERDATA output lost the NTFS sparse attribute'
            }
            if ((Get-Item -LiteralPath $img).Length -ne $volumeBytes -or (Hash $img) -ne $digest) {
                throw 'USERDATA readback failed'
            }
            return $digest
        }
    } finally {
        # The success stream is the return value of Read-Image. Keep CIM objects out.
        Dismount-DiskImage -ImagePath $path | Out-Null
    }
}
