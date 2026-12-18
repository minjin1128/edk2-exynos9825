# SPDX-License-Identifier: MIT
#Requires -RunAsAdministrator
[CmdletBinding()]
param([Parameter(Mandatory)][string]$Base,
      [Parameter(Mandatory)][string]$Packages,
      [Parameter(Mandatory)][string]$Out,
      [switch]$G76JTranslation,
      [switch]$ServiceOnly,
      [switch]$SparseFile)

if ($ServiceOnly -and $SparseFile) {throw 'Choose either -ServiceOnly or -SparseFile'}

. (Join-Path $PSScriptRoot 'Common.ps1')
Add-Type -AssemblyName System.Security

function Get-WorkBytes([long]$ImageBytes,[bool]$Limited,[bool]$Sparse=$false) {
    if ($Limited -and $Sparse) {throw 'Conflicting export modes'}
    # A working copy plus servicing headroom. Full export also needs 64 GiB.
    if ($Limited) {return $ImageBytes + 2147483648}
    if ($Sparse) {return $ImageBytes + 36507222016} # 32 GiB output and 2 GiB headroom
    return $ImageBytes + 77309411328
}

function Complete-Offline([string]$ImagePath,[string]$Directory,$Record,[bool]$Limited,[bool]$Sparse=$false) {
    if ($Limited -and $Sparse) {throw 'Conflicting export modes'}
    if ($Limited) {
        Read-Image $ImagePath $Directory $false
        foreach ($side in 'primary','backup') {
            $expected=$Record[($side+'_sha256')]
            if (!$expected -or (Hash (Join-Path $Directory ("ntfs-"+$side+".bin"))) -ne $expected) {
                throw "The serviced $side NTFS boot sector differs from the base"
            }
        }
        foreach ($name in 'USERDATA.img','servicing.json') {
            if (Test-Path -LiteralPath (Join-Path $Directory $name)) {throw "Unexpected full export file $name"}
        }
        $Record.service_only=$true
        $Record.userdata_exported=$false
        Write-Receipt (Join-Path $Directory 'preflight.json') $Record
        return
    }
    $digest=Read-Image $ImagePath $Directory $true $Sparse
    if ($digest -isnot [string] -or $digest -cnotmatch '\A[0-9a-f]{64}\z') {
        throw 'Expected exactly one USERDATA SHA-256 digest'
    }
    $Record.userdata_sha256=$digest
    if ($Sparse) {$Record.sparse_file=$true}
    $Record.bytes=68719476736
    Write-Receipt (Join-Path $Directory 'servicing.json') $Record
}

function With-Hive([string]$Hive,[scriptblock]$Action) {
    Assert-Windows $target $ImageRoot
    $name = 'N976n23H2_' + [guid]::NewGuid().ToString('N')
    $file = Join-Path $ImageRoot ('Windows\System32\config\' + $Hive)
    & reg.exe load ("HKLM\" + $name) $file | Out-Null
    if ($LASTEXITCODE -ne 0) { throw "Unable to load offline $Hive" }
    try { & $Action $name }
    finally {
        [GC]::Collect(); [GC]::WaitForPendingFinalizers()
        & reg.exe unload ("HKLM\" + $name) | Out-Null
        if ($LASTEXITCODE -ne 0) { throw "Offline hive $name still attached" }
    }
}

$Base=Local-Path $Base
$Packages=Local-Path $Packages
$source=Local-Path (Join-Path $Base 'windows.vhdx')
$info=Get-Content -LiteralPath (Join-Path $Base 'base.json') -Raw | ConvertFrom-Json
$metadata=Join-Path $Base 'bcd.json'
$bcd=Get-Content -LiteralPath $metadata -Raw | ConvertFrom-Json
if ((Get-DiskImage -ImagePath $source).Attached -or (Hash $source) -ne $info.vhdx_sha256 -or
    (Hash $metadata) -ne $info.bcd_metadata_sha256 -or (Hash (Join-Path $Base 'ntfs-primary.bin')) -ne $info.primary_sha256 -or
    (Hash (Join-Path $Base 'ntfs-backup.bin')) -ne $info.backup_sha256 -or
    (Hash (Join-Path $Base 'esp-export\EFI\Microsoft\Boot\BCD')) -ne $bcd.bcd_sha256 -or
    $bcd.device -ne "locate=\$marker" -or $bcd.osdevice -ne $bcd.device -or !$bcd.testsigning) {
    throw 'The base receipt, BCD, boot sectors or detached image no longer match'
}

$manifestPath=Local-Path (Join-Path $Packages 'packages.json')
$manifest=Get-Content -LiteralPath $manifestPath -Raw | ConvertFrom-Json
$inventory=@($manifest.sha256.PSObject.Properties | ForEach-Object {$_.Name})
if ($manifest.profile -ne 'SM-N976N-G76J-23H2' -or !$manifest.packages -or
    $inventory.Count -ne (1+3*$manifest.packages.Count) -or
    $manifest.storage_inputs_sha256 -notmatch '^[0-9a-f]{64}$') {
    throw 'Expected a complete private driver build receipt'
}
function Check-File([string]$name) {
    $path=Local-Path (Join-Path $Packages $name)
    if ((Hash $path) -ne $manifest.sha256.PSObject.Properties[$name].Value) {
        throw "Package hash mismatch for $name"
    }
}
Check-File 'N976nDevelopment.cer'
$certPath=Local-Path (Join-Path $Packages 'N976nDevelopment.cer')
$der=[IO.File]::ReadAllBytes($certPath)
$cert=[Security.Cryptography.X509Certificates.X509Certificate2]::new($der)
if ($cert.HasPrivateKey -or $cert.NotBefore.ToUniversalTime().ToString('yyyy-MM-ddTHH:mm:ssZ',[Globalization.CultureInfo]::InvariantCulture) -ne '2026-01-01T00:00:00Z' -or [Convert]::ToBase64String($cert.RawData) -cne [Convert]::ToBase64String($der)) {
    throw 'Expected only the build public certificate in DER form'
}
$idsByPackage=[ordered]@{
    storage='NNUF0078'; battery='NNBT0089'; buttons='NNBK0090'
    gpio='NNTC0091'; touch='NNTC0092'; wifi='N97W0005'; mali='N97G0004'
}
$infs=[ordered]@{}
foreach ($key in $idsByPackage.Keys) {
    $dir=Local-Path (Join-Path $Packages $key)
    if (!(Test-Path -LiteralPath $dir -PathType Container)) {continue}
    $files=@(Get-ChildItem -LiteralPath $dir -File)
    $inf=@($files | Where-Object Extension -eq '.inf')
    $cat=@($files | Where-Object Extension -eq '.cat')
    $sys=@($files | Where-Object Extension -eq '.sys')
    if ($inf.Count -ne 1 -or $cat.Count -ne 1 -or $sys.Count -ne 1 -or
        @($files | Where-Object {$_.Attributes -band [IO.FileAttributes]::ReparsePoint}).Count) {
        throw "Unexpected package contents in $key"
    }
    if ($manifest.packages -notcontains $key -or $files.Count -ne 3) {throw "Unexpected package folder $key"}
    foreach ($file in $files) {Check-File "$key/$($file.Name)"}
    $signed=[System.Security.Cryptography.Pkcs.SignedCms]::new()
    $signed.Decode([IO.File]::ReadAllBytes($cat[0].FullName))
    $signed.CheckSignature($true)
    if ($signed.SignerInfos.Count -ne 1 -or $signed.SignerInfos[0].Certificate.Thumbprint -ne $cert.Thumbprint) {
        throw "Catalog signer differs for $key"
    }
    $hw=[regex]::Matches([IO.File]::ReadAllText($inf[0].FullName),'(?im)^%[^=\r\n]+%\s*=\s*[^,\r\n]+,\s*(ACPI\\\w+)\s*$')
    if ($hw.Count -ne 1 -or $hw[0].Groups[1].Value -ine ('ACPI\'+$idsByPackage[$key])) {
        throw "Unexpected ACPI binding in $key"
    }
    $infs[$key]=$inf[0].FullName
}
if ($infs.Count -ne $manifest.packages.Count) {throw 'Missing driver packages'}
if (!$infs['storage'] -or (Split-Path $infs['storage'] -Leaf) -ine 'N976nUfs.inf') {throw 'HIDDEN1 UFS is required'}
if ($infs['touch'] -and !$infs['gpio']) {throw 'Touch requires its GPIO provider'}
$ufsHash=Hash (Join-Path $Packages 'storage\N976nUfs.sys')
$Out=New-Work $Out (Get-WorkBytes (Get-Item -LiteralPath $source).Length ([bool]$ServiceOnly) ([bool]$SparseFile))
$target=Join-Path $Out 'serviced.vhdx'
Copy-Item -LiteralPath $source -Destination $target
if ((Hash $target) -ne $info.vhdx_sha256) {throw 'Working image differs from base'}
$before=@(Get-Disk)
$result=[ordered]@{packages=@(); certificate_sha256=(Hash $certPath); base_sha256=$info.vhdx_sha256; bcd_sha256=$bcd.bcd_sha256}
Mount-DiskImage -ImagePath $target -NoDriveLetter -Access ReadWrite | Out-Null
try {
    $d=Get-OwnedDisk $target $before $capacity $false
    $part=@(Get-Partition -DiskNumber $d.Number | Where-Object {$_.Offset -eq $offset -and $_.Size -eq $volumeBytes})
    if ($part.Count -ne 1) {throw 'Missing Windows image extent'}
    $ImageRoot=Get-ImageRoot $part[0]
    Assert-Windows $target $ImageRoot
    if ((Hash (Join-Path $ImageRoot $marker)) -ne $bcd.marker_sha256) {throw 'BCD marker mismatch'}
    if ($G76JTranslation) {
        if (!$bcd.serial_kd) {throw 'The G76J translation profile expects the paired KD1 store'}
        $translators=@{
            'xtajit.dll'='0ea3b9801ddc964895f0637bdc42d222dd7cc16b1d17bd114e59df20e9c56b0b'
            'xtac.exe'='aedaceb2ffaeded1e0d01008aa07bb7c0675353c8f5a4f81b3bb5e0e08e4600a'
            'xtajit64.dll'='a501ef0796f7c9facef85422bcd13b6df15df4c779a1a2f35e2ed5f62d16ac65'
            'xtac64.exe'='06f39fa5c47355074c872b662248e42cb4ab1b83d0d8a1cb0414a4c0ea6a745b'
        }
        foreach ($leaf in $translators.Keys) {
            if ((Hash (Join-Path $ImageRoot "Windows\System32\$leaf")) -ne $translators[$leaf]) {
                throw 'Unexpected translator version'
            }
        }
    }
    foreach ($add in @($true,$false)) {
        With-Hive 'SOFTWARE' {
            param($name)
            $k=[Microsoft.Win32.Registry]::LocalMachine.OpenSubKey("$name\Microsoft\Windows NT\CurrentVersion")
            try {
                if ($k.GetValue('EditionID') -ne 'Professional' -or $k.GetValue('CurrentBuild') -ne '22631' -or
                    $k.GetValue('UBR') -ne 7714) {throw 'Offline SOFTWARE version differs'}
            } finally {if ($k) {$k.Close()}}
            if ($G76JTranslation) {
                foreach ($arch in 'x86\xtajit','amd64\xtajit64') {
                    $sub="$name\Microsoft\Wow64\$arch"
                    $key=if ($add) {[Microsoft.Win32.Registry]::LocalMachine.CreateSubKey($sub)} else {[Microsoft.Win32.Registry]::LocalMachine.OpenSubKey($sub)}
                    try {
                        if (!$key -or $key.SubKeyCount -gt 512 -or
                            @($key.GetValueNames() | Where-Object {$_ -in @('BarriersOverride','Dmb','LoadDepBarriers','BarriersOff')}).Count) {
                            throw 'Unexpected pre-existing translator policy'
                        }
                        foreach ($app in $key.GetSubKeyNames()) {
                            $entry=$key.OpenSubKey($app)
                            try {
                                $names=$entry.GetValueNames()
                                if (@($names | Where-Object {$_ -in @('BarriersOverride','Dmb','LoadDepBarriers','BarriersOff')}).Count -or
                                    ($names -contains 'LdarStlr' -and $entry.GetValue('LdarStlr') -ne 1)) {
                                    throw 'Per-app translation override conflict'
                                }
                            } finally {if ($entry) {$entry.Close()}}
                        }
                        if ($add) {
                            if ($key.GetValueNames() -contains 'LdarStlr') {throw 'Existing translation setting'}
                            $key.SetValue('LdarStlr',1,[Microsoft.Win32.RegistryValueKind]::DWord)
                        }
                        if ($key.GetValue('LdarStlr') -ne 1 -or $key.GetValueKind('LdarStlr') -ne 'DWord') {
                            throw 'The offline translation policy did not persist'
                        }
                    } finally {if ($key) {$key.Close()}}
                }
            }
            foreach ($store in 'ROOT','TrustedPublisher') {
                if (![Offline23Cert]::CheckOrAdd($name,$store,$der,$add)) {throw "Offline certificate check failed for $store"}
            }
        }
    }
    foreach ($rel in $infs.Keys) {
        Assert-Windows $target $ImageRoot
        $src=$infs[$rel]
        $leaf=Split-Path $src -Leaf
        $log=Join-Path $Out ($leaf+'.log')
        $published = @(Get-WindowsDriver -Path $ImageRoot | Where-Object { (Split-Path $_.OriginalFileName -Leaf) -ieq $leaf })
        if ($published.Count -eq 0) {
            $null = Add-WindowsDriver -Path $ImageRoot -Driver $src -LogPath $log
            $published = @(Get-WindowsDriver -Path $ImageRoot | Where-Object { (Split-Path $_.OriginalFileName -Leaf) -ieq $leaf })
        }
        if ($published.Count -ne 1 -or $published[0].Driver -notmatch '^oem[0-9]+\.inf$') { throw "Ambiguous or absent OEM publication: $leaf" }
        $oem = $published[0].Driver
        if ((Hash (Join-Path $ImageRoot "Windows\INF\$oem")) -ne (Hash $src)) { throw "Published INF changed: $oem" }
        $repo = @(Get-ChildItem -LiteralPath (Join-Path $ImageRoot 'Windows\System32\DriverStore\FileRepository') -Directory -Filter ($leaf+'_arm64_*'))
        if ($repo.Count -ne 1) { throw "Ambiguous or absent offline repository: $leaf" }
        foreach ($file in (Get-ChildItem -LiteralPath (Split-Path $src) -File | Where-Object {$_.Extension -in @('.inf','.sys','.cat')})) {
            if ((Hash (Join-Path $repo[0].FullName $file.Name)) -ne (Hash $file.FullName)) { throw "DriverStore content differs: $($file.Name)" }
        }
        $boot = $rel -eq 'storage'
        if ($boot -and !$published[0].BootCritical) { throw 'UFS not identified as boot critical by DISM' }
        $ids = @([regex]::Matches([IO.File]::ReadAllText($src),'(?im)^%[^=\r\n]+%\s*=\s*[^,\r\n]+,\s*(ACPI\\\w+)\s*$'))
        if ($ids.Count -ne 1) { throw "Expected one N976N hardware ID: $leaf" }
        $cat = @(Get-ChildItem -LiteralPath $repo[0].FullName -Filter '*.cat' -File)
        if ($cat.Count -ne 1) {throw "Missing signed catalog: $leaf"}
        $result.packages += @{inf=$leaf;published=$oem;repo=$repo[0].Name;hardware_id=$ids[0].Groups[1].Value;boot_critical=$published[0].BootCritical;version=[string]$published[0].Version;catalog_sha256=(Hash $cat[0].FullName)}
    }
    # Windows 23H2 keeps its boot-critical database in SYSTEM and the remaining
    # publications in DRIVERS. Read the database chosen by DISM for each INF.
    foreach ($databaseHive in @('SYSTEM','DRIVERS')) {
      With-Hive $databaseHive {
        param($name)
        $db = [Microsoft.Win32.Registry]::LocalMachine.OpenSubKey("$name\DriverDatabase")
        if (!$db) { throw 'Missing offline driver database' }
        try {
            foreach ($pkg in $result.packages) {
                if ([bool]$pkg.boot_critical -ne ($databaseHive -eq 'SYSTEM')) {continue}
                $id = $db.OpenSubKey('DeviceIds\'+$pkg.hardware_id)
                $inf = $db.OpenSubKey('DriverInfFiles\'+$pkg.published)
                $repoKey = $db.OpenSubKey('DriverPackages\'+$pkg.repo)
                try {
                    if (!$id -or !$inf -or !$repoKey -or $id.GetValueNames() -notcontains $pkg.published -or $inf.GetValue('Active') -ine $pkg.repo) {
                        throw "Offline ACPI binding does not select $($pkg.repo) for $($pkg.hardware_id)"
                    }
                    $pkg.binding_checked = $true
                    $pkg.database_hive = $databaseHive
                } finally {
                    if ($id) {$id.Close()}
                    if ($inf) {$inf.Close()}
                    if ($repoKey) {$repoKey.Close()}
                }
            }
        } finally { $db.Close() }
      }
    }
    With-Hive 'SYSTEM' {
        param($name)
        $w = [Microsoft.Win32.Registry]::LocalMachine.OpenSubKey($name)
        try {
            $select = $w.OpenSubKey('Select')
            try { $sets = @($select.GetValue('Current'),$select.GetValue('Default')) | Select-Object -Unique } finally { $select.Close() }
            $result.ufs_service = @()
            foreach ($n in $sets) {
                $set = 'ControlSet{0:d3}' -f [int]$n
                $s = $w.OpenSubKey("$set\Services\N976nUfs")
                if (!$s) { throw "UFS service missing: $set" }
                try {
                    if ($s.GetValue('Start',-1) -ne 0 -or $s.GetValue('Type',-1) -ne 1 -or $s.GetValue('Group') -ine 'SCSI Miniport') { throw 'UFS selected service does not support boot' }
                    $img = [string]$s.GetValue('ImagePath')
                    $path = $img -replace '^\\SystemRoot\\','Windows\' -replace '^System32\\','Windows\System32\'
                    if ($path -notmatch '^Windows\\System32\\DriverStore\\FileRepository\\n976nufs\.inf_arm64_[0-9a-f]+\\N976nUfs\.sys$' -or
                        (Hash (Join-Path $ImageRoot $path)) -ne $ufsHash) { throw "Unexpected selected UFS SYS: $img" }
                    $result.ufs_service += @{control_set=$set;start=0;type=1;group='SCSI Miniport';image=$img}
                } finally { $s.Close() }
            }
        } finally { $w.Close() }
    }
    if (@($result.packages | Where-Object {!$_.binding_checked}).Count) {throw 'An offline package binding was not verified'}
} finally { Dismount-DiskImage -ImagePath $target | Out-Null }
$result.packages_sha256=Hash $manifestPath
$result.storage_inputs_sha256=$manifest.storage_inputs_sha256
$result.marker_sha256=$bcd.marker_sha256
$result.primary_sha256=$info.primary_sha256
$result.backup_sha256=$info.backup_sha256
$result.g76j_translation=[bool]$G76JTranslation
$result.ufs_sys_sha256=$ufsHash
Complete-Offline $target $Out $result ([bool]$ServiceOnly) ([bool]$SparseFile)
