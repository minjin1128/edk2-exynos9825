# SPDX-License-Identifier: MIT
# Parse the public scripts without invoking servicing or requesting elevation.
$ErrorActionPreference='Stop'
foreach ($file in 'Common.ps1','New-Base.ps1','Install-Offline.ps1') {
    $tokens=$null
    $errors=$null
    $tree=[Management.Automation.Language.Parser]::ParseFile(
        (Join-Path $PSScriptRoot $file),[ref]$tokens,[ref]$errors)
    if ($errors.Count) {throw ($errors | Out-String)}
}
# Only these two pure routing helpers are loaded. The image reader and receipt
# writer below are in-memory stand-ins. No Windows module or disk is opened.
$definitions=@($tree.FindAll({
    param($node)
    $node -is [Management.Automation.Language.FunctionDefinitionAst] -and
        $node.Name -in @('Get-WorkBytes','Complete-Offline')
},$true))
if ($definitions.Count -ne 2) {throw 'Could not isolate the service-boundary helpers'}
foreach ($definition in $definitions) {
    . ([scriptblock]::Create($definition.Extent.Text))
}
function Read-Image([string]$ImagePath,[string]$Directory,[bool]$Export,[bool]$Sparse=$false) {
    $script:usedSparse=$Sparse
    $script:reads++
    $script:exported=$Export
    if ($Export) {
        if ($script:badDigest -eq 'short') {return 'bad'}
        $script:sampleDigest
        if ($script:badDigest -eq 'cim') {[pscustomobject]@{Attached=$false}}
    }
}
function Hash([string]$Path) {
    $name=[IO.Path]::GetFileName($Path)
    if ($name -eq $script:damaged) {return 'wrong'}
    return $name
}
function Write-Receipt([string]$Path,$Data) {
    if ($script:receiptName) {throw 'Unexpected second receipt'}
    $script:receiptName=[IO.Path]::GetFileName($Path)
}
function Test-Path([string]$LiteralPath) {
    return [IO.Path]::GetFileName($LiteralPath) -eq $script:unexpected
}
function Reset-Test {
    $script:reads=0
    $script:sampleDigest='ab' * 32
    $script:badDigest=''
    $script:damaged=''
    $script:unexpected=''
    $script:receiptName=''
    $script:exported=$null
    $script:usedSparse=$null
    $script:row=[ordered]@{primary_sha256='ntfs-primary.bin';backup_sha256='ntfs-backup.bin'}
}
if ((Get-WorkBytes 1 $true) -ne 2147483649 -or (Get-WorkBytes 1 $false) -ne 77309411329 -or
    (Get-WorkBytes 1 $false $true) -ne 36507222017) {
    throw 'Work-space requirements changed'
}
Reset-Test
Complete-Offline 'image' $PSScriptRoot $row $true
if ($reads -ne 1 -or $exported -ne $false -or $receiptName -ne 'preflight.json' -or
    !$row.service_only -or $row.userdata_exported -ne $false -or
    $row.Contains('userdata_sha256') -or $row.Contains('bytes')) {throw 'Preflight leaked full image metadata'}
Reset-Test
Complete-Offline 'image' $PSScriptRoot $row $false
if ($reads -ne 1 -or !$exported -or $receiptName -ne 'servicing.json' -or
    $row.userdata_sha256 -cne $sampleDigest -or $row.bytes -ne 68719476736) {throw 'Full export differs'}
if ($usedSparse -or $row.Contains('sparse_file')) {throw 'Unexpected sparse mode'}
Reset-Test
Complete-Offline 'image' $PSScriptRoot $row $false $true
if ($reads -ne 1 -or !$exported -or !$usedSparse -or !$row.sparse_file -or
    $row.userdata_sha256 -cne $sampleDigest -or $row.bytes -ne 68719476736 -or
    $receiptName -ne 'servicing.json') {throw 'Sparse export differs'}
Reset-Test
foreach ($helper in 'Get-WorkBytes','Complete-Offline') {
    $caught=$false
    try {
        if ($helper -eq 'Get-WorkBytes') {Get-WorkBytes 1 $true $true}
        else {Complete-Offline 'image' $PSScriptRoot $row $true $true}
    } catch {
        if ($_.Exception.Message -ne 'Conflicting export modes') {throw}
        $caught=$true
    }
    if (!$caught -or $reads -or $receiptName) {throw "Conflicting modes passed $helper"}
}
foreach ($defect in 'ntfs-primary.bin','ntfs-backup.bin','USERDATA.img','servicing.json') {
    Reset-Test
    if ($defect -like 'ntfs-*') {$script:damaged=$defect} else {$script:unexpected=$defect}
    $caught=$false
    try {Complete-Offline 'image' $PSScriptRoot $row $true}
    catch {
        if ($_.Exception.Message -notmatch 'NTFS boot sector differs|Unexpected full export file') {throw}
        $caught=$true
    }
    if (!$caught -or $receiptName -or $exported) {throw "Issue not rejected: $defect"}
}
foreach ($issue in 'cim','short') {
    foreach ($sparseOutput in $false,$true) {
        Reset-Test
        $script:badDigest=$issue
        $caught=$false
        try {Complete-Offline 'image' $PSScriptRoot $row $false $sparseOutput}
        catch {
            if ($_.Exception.Message -ne 'Expected exactly one USERDATA SHA-256 digest') {throw}
            $caught=$true
        }
        if (!$caught -or $receiptName -or $row.Contains('userdata_sha256')) {
            throw "Incorrect export digest accepted: $issue"
        }
    }
}
Write-Output 'PASS PowerShell syntax and service boundaries, three modes and ten rejections'
