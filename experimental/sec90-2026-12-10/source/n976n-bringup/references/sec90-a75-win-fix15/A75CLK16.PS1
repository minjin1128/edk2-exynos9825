# Native Windows scheduling and read-only N976N A75 cluster clock observation.
[CmdletBinding()]
param([string]$OutputDirectory = (Join-Path $env:PUBLIC 'Documents\N976nA75Test416'))
$ErrorActionPreference = 'Stop'
New-Item -ItemType Directory -Force -Path $OutputDirectory | Out-Null
$log = Join-Path $OutputDirectory ('cpu-' + (Get-Date -Format yyyyMMdd-HHmmss-fff) + '-' + $PID + '.json')
if (-not ('N976nA75Thread416' -as [type])) {
    Add-Type -TypeDefinition @'
using System;
using System.Diagnostics;
using System.Runtime.InteropServices;
using System.Threading;
public static class N976nA75Thread416 {
    [DllImport("kernel32")] static extern IntPtr GetCurrentThread();
    [DllImport("kernel32")] static extern UIntPtr SetThreadAffinityMask(IntPtr t, UIntPtr mask);
    [DllImport("kernel32")] static extern uint GetCurrentProcessorNumber();
    [DllImport("kernel32")] public static extern ushort GetActiveProcessorGroupCount();
    [DllImport("kernel32")] public static extern uint GetActiveProcessorCount(ushort group);
    [DllImport("powrprof.dll")]
    static extern uint CallNtPowerInformation(int level, IntPtr input, uint inputBytes,
                                              [Out] uint[] output, uint outputBytes);
    public static uint[] ReadProcessorPower() {
        uint count=GetActiveProcessorCount(0);
        if (count<1 || count>64 || GetActiveProcessorGroupCount()!=1) throw new InvalidOperationException("Unexpected processor topology");
        uint[] data=new uint[count*6];
        uint status=CallNtPowerInformation(11,IntPtr.Zero,0,data,(uint)data.Length*4);
        if (status!=0) throw new InvalidOperationException("ProcessorInformation status "+status.ToString("X8"));
        return data;
    }
    public static int[] Run(uint cpu, int milliseconds) { return RunCore(cpu,milliseconds,null); }
    static int[] RunCore(uint cpu, int milliseconds, ManualResetEvent started) {
        if (cpu >= 64 || milliseconds < 1 || milliseconds > 4000) throw new ArgumentOutOfRangeException();
        UIntPtr old = SetThreadAffinityMask(GetCurrentThread(), new UIntPtr(1ul << (int)cpu));
        if (old == UIntPtr.Zero) throw new InvalidOperationException("Cannot pin thread");
        try {
            int first = (int)GetCurrentProcessorNumber(), changes = 0;
            Stopwatch timer = Stopwatch.StartNew();
            if (started != null) {
                if (first != cpu) throw new InvalidOperationException("Worker did not reach requested CPU");
                started.Set();
            }
            do {
                Thread.SpinWait(128);
                if (GetCurrentProcessorNumber() != cpu) changes++;
            } while (timer.ElapsedMilliseconds < milliseconds);
            return new int[] {first, (int)GetCurrentProcessorNumber(), changes};
        } finally {
            if (SetThreadAffinityMask(GetCurrentThread(), old) == UIntPtr.Zero)
                throw new InvalidOperationException("Cannot restore thread affinity");
        }
    }
    static readonly object gate=new object();
    static Thread worker;
    static int[] workerResult;
    static string workerError;
    public static void StartLoad(uint cpu) {
        lock (gate) {
            if (worker != null) throw new InvalidOperationException("Load already active");
            workerResult=null; workerError=null;
            ManualResetEvent started=new ManualResetEvent(false);
            worker = new Thread(delegate() {
                try { workerResult=RunCore(cpu,2400,started); } catch(Exception ex) { workerError=ex.Message; }
            });
            worker.IsBackground=true; worker.Start();
            if (!started.WaitOne(1500)) {
                worker.Join(5000); worker=null; started.Dispose();
                throw new TimeoutException("Pinned worker failed to start");
            }
            started.Dispose();
        }
    }
    public static bool LoadRunning { get { return worker!=null && worker.IsAlive; } }
    public static int[] FinishLoad() {
        lock (gate) {
            if (worker==null) throw new InvalidOperationException("No active load");
            if (!worker.Join(5000)) throw new TimeoutException();
            worker=null;
            if(workerError!=null) throw new InvalidOperationException(workerError);
            return workerResult;
        }
    }
}
'@
}
function Decode-Rate([uint32[]]$s) {
    if ($s.Count -ne 9 -or $s[0] -ne 1) { return @{state='invalid-receipt'} }
    if ($s[1] -ne 0x574A -or $s[2] -ne 0x574A) { return @{state='awaiting-os-release'} }
    if (@($s[3..8] | Where-Object { $_ -eq [uint32]::MaxValue }).Count) { return @{state='unreadable'} }
    if ($s[3] -ne $s[6] -or $s[4] -ne $s[7] -or $s[5] -ne $s[8] -or
        (($s[3] -bor $s[5]) -band 65536) -or ($s[4] -band 128)) { return @{state='transition'} }
    if ($s[3] -band 1) { return @{state='shared-parent-not-sampled'} }
    if (-not ($s[4] -band 16)) { return @{state='reference'; hertz=26000000} }
    if (-not ($s[4] -band 2147483648) -or -not ($s[4] -band 536870912)) {
        return @{state='pll-not-ready'}
    }
    $m=($s[4] -shr 16) -band 1023
    $p=($s[4] -shr 8) -band 63
    $shift=$s[4] -band 7
    if (!$p -or !$m) { return @{state='invalid-pll-divisor'} }
    return @{state='CPUCL1_PLL'; hertz=[uint64]([math]::Floor(26000000.0*$m / ($p -shl $shift)))}
}
function Read-Clock($phase) {
    $r=[ordered]@{phase=$phase;utc=[DateTime]::UtcNow.ToString('o')}
    try {
        $response=@(Get-CimInstance -Namespace root/wmi -ClassName N976nA75Clock416 -OperationTimeoutSec 3)
        if ($response.Count -ne 1) { throw "Expected one ACPI clock provider, found $($response.Count)" }
        [uint32[]]$s=$response[0].Sample
        $r.raw=$s
        $r.rate=(Decode-Rate $s)
        if ($s.Count -eq 9 -and $s[0] -eq 1) {
            $r.cpu4AcceptedOsMailbox=($s[1] -eq 0x574A)
            $r.cpu5AcceptedOsMailbox=($s[2] -eq 0x574A)
        }
    } catch { $r.error=$_.Exception.Message }
    try {
        $words=[N976nA75Thread416]::ReadProcessorPower()
        $r.windowsPower=@()
        $seen=@{}
        for ($at=0;$at -lt $words.Count;$at+=6) {
            $lp=$words[$at]
            if ($lp -ge ($words.Count / 6) -or $seen.ContainsKey($lp)) { throw 'Invalid Windows processor power index' }
            $seen[$lp]=$true
            $r.windowsPower+=[ordered]@{lp=$lp; currentMHz=$words[$at+2]; maxMHz=$words[$at+1]}
        }
    } catch { $r.windowsPower=@(); $r.windowsPowerError=$_.Exception.Message }
    $r.endUtc=[DateTime]::UtcNow.ToString('o')
    return $r
}
$r=[ordered]@{version='0.90.4.16'; utc=[DateTime]::UtcNow.ToString('o');
    clockSource='Samsung CPUCL1 shared by CPU4 and CPU5'; processors=@(); clocks=@()}
try {
    $r.groups=[N976nA75Thread416]::GetActiveProcessorGroupCount()
    $r.activeCount=[N976nA75Thread416]::GetActiveProcessorCount(0)
    if ($r.groups -ne 1 -or $r.activeCount -gt 64 -or [IntPtr]::Size -ne 8) {
        throw 'Expected a native 64-bit process and one processor group'
    }
    $r.clocks+=Read-Clock 'before'
    for ($i=0;$i -lt $r.activeCount;$i++) {
        $p=[ordered]@{group=0;logicalProcessor=$i}
        try {
            $p.affinityEvidence=[N976nA75Thread416]::Run($i,50)
            $p.ranHere=($p.affinityEvidence[0] -eq $i -and $p.affinityEvidence[1] -eq $i -and
                         $p.affinityEvidence[2] -eq 0)
            $key=Get-Item -LiteralPath "HKLM:\HARDWARE\DESCRIPTION\System\CentralProcessor\$i"
            $midr=$key.GetValue('CP 4000',$null)
            if ($null -ne $midr -and @('QWord','DWord') -contains $key.GetValueKind('CP 4000').ToString()) {
                $val=[uint64]$midr
                $p.registryMidr=('0x{0:X8}' -f $val)
                $p.isA75=((($val -shr 24) -band 255) -eq 65 -and (($val -shr 4) -band 4095) -eq 3338)
            }
        } catch { $p.error=$_.Exception.Message }
        $r.processors+=$p
    }
    foreach ($p in $r.processors) {
        if ($p.ranHere -and ($p.isA75 -or ($null -eq $p.isA75 -and $p.logicalProcessor -in 4,5))) {
            [N976nA75Thread416]::StartLoad($p.logicalProcessor)
            try {
                Start-Sleep -Milliseconds 200
                $sample=Read-Clock "load-LP$($p.logicalProcessor)"
                $sample.completedWithinLoadWindow=[N976nA75Thread416]::LoadRunning
                $r.clocks+=$sample
            } finally { $p.loadedAffinityEvidence=[N976nA75Thread416]::FinishLoad() }
        }
    }
    $r.clocks+=Read-Clock 'after'
} catch { $r.error=$_.Exception.Message }
$r | ConvertTo-Json -Depth 7 | Set-Content -Encoding UTF8 -LiteralPath $log
Write-Host "N976N .4.16  Windows active LPs: $($r.activeCount)"
$acks=@($r.clocks | Where-Object { $_.Contains('cpu4AcceptedOsMailbox') })
if ($acks.Count) {
    $latest=$acks[-1]
    Write-Host "OS mailbox accepted: CPU4=$($latest.cpu4AcceptedOsMailbox)  CPU5=$($latest.cpu5AcceptedOsMailbox)"
} else { Write-Host 'CPU4/5 mailbox observations unavailable' }
$a75=@($r.processors | Where-Object { $_.isA75 })
foreach ($p in $a75) {
    Write-Host "A75 LP$($p.logicalProcessor)  MIDR $($p.registryMidr)  pinned execution=$($p.ranHere)"
}
if (!$a75.Count) { Write-Host 'No A75 identified from per-LP Windows MIDR values.' }
$ids=@($a75 | ForEach-Object { $_.logicalProcessor })
if (!$ids.Count) { $ids=@(4,5) }
foreach ($s in $r.clocks) {
    $source=if ($s.rate -and $s.rate.hertz) { "$($s.rate.state) $([math]::Round($s.rate.hertz/1000000,3)) MHz" }
            elseif ($s.rate) { $s.rate.state } else { 'CMU unavailable' }
    $os=@($s.windowsPower | Where-Object { $ids -contains $_.lp } | ForEach-Object { "LP$($_.lp)=$($_.currentMHz)" })
    if (!$os.Count) { $os=@('unavailable') }
    $window=if ($s.Contains('completedWithinLoadWindow') -and !$s.completedWithinLoadWindow) { ' AFTER load' } else { '' }
    Write-Host "$($s.phase)$window  source: $source  OS MHz: $($os -join ' ')"
}
if ($r.error) { Write-Host "Error: $($r.error)" }
Write-Host "Saved: $log"
