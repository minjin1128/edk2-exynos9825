# Run in a native 64-bit Windows PowerShell prompt. Stores progress before the load.
[CmdletBinding()]
param(
    [string]$OutputDirectory = (Join-Path $env:PUBLIC 'Documents\N976nM4Ctrl1'),
    [ValidateRange(1,120)][int]$Seconds = 30
)
$ErrorActionPreference = 'Stop'
if (-not ('N976nM4Ctrl1Native' -as [type])) {
    Add-Type -TypeDefinition @'
using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.Runtime.InteropServices;
using System.Threading;
public static class N976nM4Ctrl1Native {
    [DllImport("kernel32")] static extern IntPtr GetCurrentThread();
    [DllImport("kernel32")] static extern UIntPtr SetThreadAffinityMask(IntPtr thread, UIntPtr mask);
    [DllImport("kernel32")] static extern uint GetCurrentProcessorNumber();
    [DllImport("kernel32")] public static extern ushort GetActiveProcessorGroupCount();
    [DllImport("kernel32")] public static extern uint GetActiveProcessorCount(ushort group);
    [DllImport("powrprof.dll")]
    static extern uint CallNtPowerInformation(int level, IntPtr input, uint inputBytes, [Out] uint[] output, uint bytes);
    public sealed class Sample {
        public uint lp, currentMHz, maxMHz;
        public long ms;
    }
    public sealed class Pinned {
        public uint first, last, mismatches;
        public long elapsedMs;
        public List<Sample> power = new List<Sample>();
        public string powerError;
    }
    public static Sample[] Power() {
        uint n = GetActiveProcessorCount(0);
        if (GetActiveProcessorGroupCount()!=1 || n<1 || n>64) throw new InvalidOperationException("Unsupported group layout");
        uint[] data = new uint[n*6];
        uint status = CallNtPowerInformation(11, IntPtr.Zero, 0, data, (uint)(4*data.Length));
        if (status!=0) throw new InvalidOperationException("ProcessorInformation "+status.ToString("X8"));
        Sample[] ordered = new Sample[n];
        for (int i=0; i<data.Length; i+=6) {
            uint lp = data[i];
            if (lp>=n || ordered[lp]!=null) throw new InvalidOperationException("Invalid power record");
            ordered[lp]=new Sample {lp=lp, maxMHz=data[i+1], currentMHz=data[i+2]};
        }
        return ordered;
    }
    public static Pinned Run(uint lp, int durationMs, bool samplePower) {
        if (IntPtr.Size!=8 || GetActiveProcessorGroupCount()!=1 || lp>=GetActiveProcessorCount(0) ||
            lp>=64 || durationMs<1 || durationMs>120000) throw new ArgumentOutOfRangeException();
        Thread.BeginThreadAffinity();
        try {
            IntPtr thread=GetCurrentThread();
            UIntPtr old=SetThreadAffinityMask(thread,new UIntPtr(1ul<<(int)lp));
            if (old==UIntPtr.Zero) throw new InvalidOperationException("SetThreadAffinityMask failed");
            try {
                Pinned r=new Pinned();
                r.first=GetCurrentProcessorNumber();
                Stopwatch clock=Stopwatch.StartNew();
                long next=0;
                do {
                    Thread.SpinWait(256);
                    if (GetCurrentProcessorNumber()!=lp) r.mismatches++;
                    if (samplePower && r.powerError==null && clock.ElapsedMilliseconds>=next) {
                        try {
                            Sample s=Power()[lp];
                            s.ms=clock.ElapsedMilliseconds;
                            r.power.Add(s);
                            next=s.ms+1000;
                        } catch(Exception e) { r.powerError=e.Message; }
                    }
                } while (clock.ElapsedMilliseconds<durationMs);
                r.elapsedMs=clock.ElapsedMilliseconds;
                r.last=GetCurrentProcessorNumber();
                return r;
            } finally {
                if (SetThreadAffinityMask(thread,old)==UIntPtr.Zero) throw new InvalidOperationException("Affinity restore failed");
            }
        } finally { Thread.EndThreadAffinity(); }
    }
}
'@
}
function Get-CoreKind([uint64]$Value) {
    if (($Value -band 4294967280L) -eq 0x531F0030 -and $Value -le 4294967295L) { return 'M4' }
    if ($Value -le 4294967295L -and ($Value -shr 24) -eq 0x41) {
        switch (($Value -shr 4) -band 0xFFF) { 0xD05 { return 'A55' } 0xD0A { return 'A75' } }
    }
    return 'unknown'
}
function Test-CoreSet($Processors) {
    if ($Processors.Count -ne 6) { return $false }
    $numbers=@($Processors | ForEach-Object { $_.lp } | Sort-Object -Unique)
    if (($numbers -join ',') -ne '0,1,2,3,4,5') { return $false }
    $a=@($Processors | Where-Object { $_.kind -eq 'A55' -and $_.ranHere })
    $b=@($Processors | Where-Object { $_.kind -eq 'A75' -and $_.ranHere })
    $c=@($Processors | Where-Object { $_.kind -eq 'M4'  -and $_.ranHere })
    return ($a.Count -eq 3 -and $b.Count -eq 2 -and $c.Count -eq 1)
}
function Read-Mailboxes {
    try {
        $rows=@(Get-CimInstance -Namespace root/wmi -ClassName N976nM4Control1 -OperationTimeoutSec 4)
        if ($rows.Count -ne 1 -or !$rows[0].Active) { throw 'Expected one active M4 control provider' }
        [uint32[]]$words=$rows[0].Sample
        if ($words.Count -ne 4 -or $words[0] -ne 1) { throw 'Unknown mailbox receipt format' }
        return [ordered]@{raw=$words; physical4=($words[1] -eq 0x574A); physical5=($words[2] -eq 0x574A); physical6=($words[3] -eq 0x574A)}
    } catch { return [ordered]@{error=$_.Exception.Message} }
}
function Save-Result {
    $r.utc=[DateTime]::UtcNow.ToString('o')
    $contents=$r | ConvertTo-Json -Depth 9
    $tmp=$log+'.tmp'
    [IO.File]::WriteAllText($tmp,$contents,(New-Object Text.UTF8Encoding $false))
    if ([IO.File]::Exists($log)) { [IO.File]::Replace($tmp,$log,$log+'.bak'); [IO.File]::Delete($log+'.bak') }
    else { [IO.File]::Move($tmp,$log) }
}
New-Item -ItemType Directory -Force -Path $OutputDirectory | Out-Null
$log=Join-Path (Get-Item -LiteralPath $OutputDirectory).FullName ('m4-'+[guid]::NewGuid()+'.json')
$r=[ordered]@{candidate='SEC90-M4-WIN6-CTRL1'; phase='enumerate'; requestedSeconds=$Seconds; processors=@(); frequencySource='Windows ProcessorInformation (MHz)'}
Save-Result
try {
    $r.groups=[N976nM4Ctrl1Native]::GetActiveProcessorGroupCount()
    $r.activeCount=[N976nM4Ctrl1Native]::GetActiveProcessorCount(0)
    if ([IntPtr]::Size -ne 8 -or $r.groups -ne 1 -or $r.activeCount -gt 64) { throw 'Expected native 64-bit process and one processor group' }
    $r.mailboxesBefore=Read-Mailboxes
    try { $r.powerBefore=[N976nM4Ctrl1Native]::Power() } catch { $r.powerBeforeError=$_.Exception.Message }
    for ($i=0; $i -lt $r.activeCount; ++$i) {
        $p=[ordered]@{lp=$i; kind='unknown'; ranHere=$false}
        try {
            $proof=[N976nM4Ctrl1Native]::Run($i,40,$false)
            $p.pin=$proof
            $p.ranHere=($proof.first -eq $i -and $proof.last -eq $i -and $proof.mismatches -eq 0)
            $reg=Get-Item -LiteralPath "HKLM:\HARDWARE\DESCRIPTION\System\CentralProcessor\$i"
            $id=$reg.GetValue('CP 4000',$null)
            if ($null -eq $id -or $reg.GetValueKind('CP 4000').ToString() -notin 'DWord','QWord') { throw 'Registry MIDR unavailable' }
            $p.registryMidr=('0x{0:X8}' -f $id)
            $p.kind=Get-CoreKind ([uint64]$id)
        } catch { $p.error=$_.Exception.Message }
        $r.processors+=$p
    }
    $r.expectedCoreSet=Test-CoreSet $r.processors
    if ($r.expectedCoreSet) {
        $m4=@($r.processors | Where-Object { $_.kind -eq 'M4' })[0].lp
        $r.m4Lp=$m4
        $r.phase='starting-pinned-M4-load'
        Save-Result
        $r.load=[N976nM4Ctrl1Native]::Run($m4,$Seconds*1000,$true)
        $r.pinnedLoadComplete=($r.load.first -eq $m4 -and $r.load.last -eq $m4 -and
            $r.load.mismatches -eq 0 -and $r.load.elapsedMs -ge $Seconds*1000)
        $r.phase='load-finished'
    } else { $r.phase='topology-mismatch' }
    $r.mailboxesAfter=Read-Mailboxes
    try { $r.powerAfter=[N976nM4Ctrl1Native]::Power() } catch { $r.powerAfterError=$_.Exception.Message }
} catch { $r.error=$_.Exception.Message; $r.phase='error' }
Save-Result
Write-Output ("Active LPs {0}   expected core set {1}" -f $r.activeCount,$r.expectedCoreSet)
foreach ($item in $r.processors) {
    Write-Output ("LP{0}  {1}  MIDR {2}  pinned {3}" -f $item.lp,$item.kind,$item.registryMidr,$item.ranHere)
}
if ($null -ne $r.mailboxesAfter.raw) {
    Write-Output ("OS mailbox accepted   CPU4={0}  CPU5={1}  CPU6={2}" -f
        $r.mailboxesAfter.physical4,$r.mailboxesAfter.physical5,$r.mailboxesAfter.physical6)
} elseif ($r.mailboxesAfter.error) { Write-Output ("Mailbox provider: "+$r.mailboxesAfter.error) }
if ($null -ne $r.load) {
    Write-Output ("M4 LP{0}  pinned {1}  {2} ms  mismatches {3}" -f
        $r.m4Lp,$r.pinnedLoadComplete,$r.load.elapsedMs,$r.load.mismatches)
    if ($r.load.power.Count) {
        $range=$r.load.power | Measure-Object -Property currentMHz -Minimum -Maximum
        Write-Output ("Windows reported {0}..{1} MHz under load" -f $range.Minimum,$range.Maximum)
    }
    if ($r.load.powerError) { Write-Output ("Power API: "+$r.load.powerError) }
}
if ($r.error) { Write-Output $r.error }
Write-Output ("{0}  {1}" -f $r.phase,$log)
