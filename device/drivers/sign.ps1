# SPDX-License-Identifier: MIT
# Internal step of build.py. Use Windows PowerShell with a private build account.
[CmdletBinding()]
param(
    [Parameter(Mandatory)][string]$Packages,
    [Parameter(Mandatory)][ValidateSet('arm64','x64')][string]$HostArch
)
$ErrorActionPreference = 'Stop'
$ProgressPreference = 'SilentlyContinue'
if (![Environment]::Is64BitProcess -or $PSVersionTable.PSEdition -ne 'Desktop') {
    throw 'Use 64-bit Windows PowerShell 5.1'
}
$kit = (Get-ItemProperty 'HKLM:\SOFTWARE\Microsoft\Windows Kits\Installed Roots').KitsRoot10
function Find-KitTool($tree,$file) {
    foreach ($platform in @($HostArch,'x64','x86')) {
        $path = Join-Path $kit "$tree\10.0.28000.0\$platform\$file"
        if (Test-Path -LiteralPath $path -PathType Leaf) { return $path }
    }
    throw "Missing WDK 10.0.28000.0 tool $file"
}
function Invoke-KitTool($tool, $arguments) {
    & $tool @arguments
    if ($LASTEXITCODE -ne 0) { throw "$tool returned $LASTEXITCODE" }
}
function Export-EmbeddedCms($sys,$destination) {
    $file = [IO.File]::ReadAllBytes($sys)
    $pe = [BitConverter]::ToUInt32($file, 60)
    $entry = $pe + 24 + 144
    $offset = [BitConverter]::ToUInt32($file,$entry)
    $size = [BitConverter]::ToUInt32($file,$entry+4)
    $start = $offset + 8
    if ($offset % 8 -or $offset + $size -ne $file.Length -or $file[$start] -ne 48) {
        throw 'Invalid PE certificate directory'
    }
    $count = $file[$start+1] -band 127
    if (!(($file[$start+1] -band 128) -and $count -ge 1 -and $count -le 4)) {
        throw 'Invalid CMS length'
    }
    $length = 0
    for ($i=0; $i -lt $count; $i++) { $length = 256*$length + $file[$start+2+$i] }
    $length += 2 + $count
    if ($length -gt $size - 8) { throw 'Truncated CMS' }
    [IO.File]::WriteAllBytes($destination, [byte[]]$file[$start..($start+$length-1)])
}

$sign = Find-KitTool bin signtool.exe
$cat = Find-KitTool bin Inf2Cat.exe
$check = Find-KitTool Tools InfVerif.exe
Add-Type -ReferencedAssemblies System.Security -TypeDefinition ([IO.File]::ReadAllText((Join-Path $PSScriptRoot 'SignatureReadOnly.cs')))
$packagesToSign = @(Get-ChildItem -LiteralPath $Packages -Directory)
if (!$packagesToSign.Count) { throw 'Missing driver inputs' }
foreach ($item in $packagesToSign) {
    $inf = @(Get-ChildItem -LiteralPath $item.FullName -Filter '*.inf' -File)
    if ($inf.Count -ne 1) { throw "Missing unique INF in $item" }
    Invoke-KitTool $check @('/w',$inf[0].FullName)
}

# One short-lived key for this package set. No enrollment or trust-store writes.
$start = [DateTimeOffset]::new(2026,1,1,0,0,0,[TimeSpan]::Zero)
$pfx = Join-Path (Split-Path -Parent $Packages) 'Ephemeral.pfx'
$pass = [Guid]::NewGuid().ToString('N') + [Guid]::NewGuid().ToString('N')
$rsa = [Security.Cryptography.RSACng]::new(3072)
try {
    $name = 'CN=N976N Local Development ' + [Guid]::NewGuid().ToString('N')
    $request = [Security.Cryptography.X509Certificates.CertificateRequest]::new(
        $name, $rsa, [Security.Cryptography.HashAlgorithmName]::SHA256,
        [Security.Cryptography.RSASignaturePadding]::Pkcs1)
    $oids = [Security.Cryptography.OidCollection]::new()
    $null = $oids.Add([Security.Cryptography.Oid]::new('1.3.6.1.5.5.7.3.3'))
    $eku = [Security.Cryptography.X509Certificates.X509EnhancedKeyUsageExtension]::new($oids,$false)
    $usage = [Security.Cryptography.X509Certificates.X509KeyUsageFlags]::DigitalSignature
    $keyUsage = [Security.Cryptography.X509Certificates.X509KeyUsageExtension]::new($usage,$true)
    $null = $request.CertificateExtensions.Add($eku)
    $null = $request.CertificateExtensions.Add($keyUsage)
    $certificate = $request.CreateSelfSigned($start,[DateTimeOffset]::UtcNow.AddYears(3))
    $thumb = $certificate.Thumbprint
    if (!$certificate.HasPrivateKey -or $certificate.NotBefore.ToUniversalTime().Ticks -ne $start.UtcDateTime.Ticks) {
        throw 'Invalid developer certificate or unexpected UTC NotBefore'
    }
    $format = [Security.Cryptography.X509Certificates.X509ContentType]::Pfx
    [IO.File]::WriteAllBytes($pfx,$certificate.Export($format,$pass))
    $cer = Join-Path $Packages 'N976nDevelopment.cer'
    [IO.File]::WriteAllBytes($cer,$certificate.RawData)
    $leaf = [Security.Cryptography.X509Certificates.X509Certificate2]::new($cer)
    if ($leaf.HasPrivateKey -or $leaf.Thumbprint -ne $thumb) { throw 'Public certificate mismatch' }
    foreach ($item in $packagesToSign) {
        $dir = $item.FullName
        $inf = (Get-ChildItem -LiteralPath $dir -Filter '*.inf' -File).FullName
        $sys = [IO.Path]::ChangeExtension($inf,'sys')
        $catalog = [IO.Path]::ChangeExtension($inf,'cat')
        Invoke-KitTool $sign @('sign','/f',$pfx,'/p',$pass,'/fd','SHA256',$sys)
        Invoke-KitTool $cat @("/driver:$dir",'/os:10_VB_ARM64','/uselocaltime')
        Invoke-KitTool $sign @('sign','/f',$pfx,'/p',$pass,'/fd','SHA256',$catalog)
        $cms = Join-Path (Split-Path -Parent $Packages) ($item.Name + '.cms')
        Export-EmbeddedCms $sys $cms
        $null = [SignatureReadOnly]::CheckCms($catalog,$thumb,'1.3.6.1.4.1.311.10.1')
        $embedded = [SignatureReadOnly]::CheckEmbedded($cms,$sys,$thumb)
        $sysMember = [SignatureReadOnly]::VerifyMember($catalog,$sys,'1.3.6.1.4.1.311.2.1.15')
        $null = [SignatureReadOnly]::VerifyMember($catalog,$inf,'1.3.6.1.4.1.311.2.1.25')
        if ($sysMember.MemberDigest -ne $embedded) { throw "Image and catalog disagree for $sys" }
        Write-Output "PASS $($item.Name) signed image and catalog members"
    }
} finally {
    if ($leaf) { $leaf.Dispose() }
    if ($certificate) { $certificate.Dispose() }
    $rsa.Dispose()
    if (Test-Path -LiteralPath $pfx) { Remove-Item -LiteralPath $pfx -Force }
    $pass = $null
}
