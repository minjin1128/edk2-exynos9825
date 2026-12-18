/* SPDX-License-Identifier: GPL-2.0
 * N976N diagnostic KMDF binding. Adapted from MaliG76Probe.c by the
 * exynos-woa contributors and gahingwoo, see NOTICE. Three IRQs, no jobs.
 */
#include <ntddk.h>
#include <wdf.h>
#include "Probe.h"
#include "ClockShare.h"

typedef struct {
    PHYSICAL_ADDRESS Base[G76_WINDOWS];
    PVOID Mapping[G76_WINDOWS];
    BOOLEAN Prepared, Attempted, Online, InFlight;
    WDFINTERRUPT Interrupt, MmuInterrupt;
    BOOLEAN MmuOnline, MmuFlight;
    G76Address MmuStart, MmuLast;
    WDFINTERRUPT JobInterrupt;
    BOOLEAN JobOnline, JobFlight;
    G76Address JobStart, JobLast;
    ULONG Vector, Irql, MemoryCount;
    G76ExtraIrq Extra[2];
    NTSTATUS Outcome;
    WDFDMAENABLER Dma;
    NTSTATUS DmaStatus;
    G76Report Last;
} MP_DEVICE;
WDF_DECLARE_CONTEXT_TYPE_WITH_NAME(MP_DEVICE, MpContext)

DRIVER_INITIALIZE DriverEntry;
EVT_WDF_DRIVER_DEVICE_ADD MpEvtDeviceAdd;
EVT_WDF_DEVICE_PREPARE_HARDWARE MpEvtPrepareHardware;
EVT_WDF_DEVICE_RELEASE_HARDWARE MpEvtReleaseHardware;
EVT_WDF_DEVICE_D0_ENTRY_POST_INTERRUPTS_ENABLED MpEvtD0Entry;
static EVT_WDF_INTERRUPT_ENABLE MpEnable;
static EVT_WDF_INTERRUPT_DISABLE MpDisable;
static EVT_WDF_INTERRUPT_ISR MpIsr;
static EVT_WDF_INTERRUPT_ENABLE MpMmuEnable;
static EVT_WDF_INTERRUPT_DISABLE MpMmuDisable;
static EVT_WDF_INTERRUPT_ISR MpMmuIsr;

static EVT_WDF_INTERRUPT_ENABLE MpJobEnable;
static EVT_WDF_INTERRUPT_DISABLE MpJobDisable;
static EVT_WDF_INTERRUPT_ISR MpJobIsr;

static int MapPage(void *ctx, unsigned index)
{
    MP_DEVICE *c = (MP_DEVICE *)ctx;
    if (index >= G76_WINDOWS || !c->Prepared || c->Mapping[index] ||
        (G76Address)c->Base[index].QuadPart != G76Pa[index]) return 0;
    c->Mapping[index] = MmMapIoSpaceEx(c->Base[index], G76Len[index],
        ((index == G76_GPU || index == G76_MMU || index == G76_JOB) ? PAGE_READWRITE : PAGE_READONLY) | PAGE_NOCACHE);
    return c->Mapping[index] != NULL;
}

static G76Word ReadWord(void *ctx, unsigned index, unsigned offset)
{
    MP_DEVICE *c = (MP_DEVICE *)ctx;
    if (index >= G76_WINDOWS || !c->Mapping[index] ||
        (index == G76_MMU && !G76MmuAllowed(offset)) ||
        (index == G76_JOB && !G76JobAllowed(offset)) ||
        (index == G76_TOP && offset != 0x140 && offset != 0x148) ||
        (offset & 3u) || offset > G76Len[index] - sizeof(ULONG)) return 0xffffffffu;
    return READ_REGISTER_ULONG((PULONG)((PUCHAR)c->Mapping[index] + offset));
}

static void UnmapPage(void *ctx, unsigned index)
{
    MP_DEVICE *c = (MP_DEVICE *)ctx;
    MmUnmapIoSpace(c->Mapping[index], G76Len[index]);
    c->Mapping[index] = NULL;
}

/* Defense in depth: no untyped write interface outside this translation unit. */
static int WriteGpu(void *ctx, unsigned offset, G76Word value)
{
    MP_DEVICE *c = (MP_DEVICE *)ctx;
    if (!c->Prepared || !c->Mapping[G76_GPU] || !G76Permitted(offset, value)) return 0;
    WRITE_REGISTER_ULONG((PULONG)((PUCHAR)c->Mapping[G76_GPU] + offset), value);
    return 1;
}

static G76Address Time100ns(void)
{
    ULONGLONG qpc;
    return KeQueryInterruptTimePrecise(&qpc);
}

static void WaitStep(void)
{
    KeStallExecutionProcessor(10);
}

/* SPDX-License-Identifier: GPL-2.0
 * One level interrupt for a completed, still masked, driver-owned clean.
 * KMDF holds the interrupt spin lock in ISR/Enable/Disable. No pageable
 * access, waiting, notification work item or queued callback in the ISR.
 */
static int IrqAccess(MP_DEVICE *c)
{
    return c->Prepared && c->Mapping[G76_GPU] &&
        ReadWord(c,G76_PMU,G76_EMBEDDED_CONFIG)==1 &&
        ReadWord(c,G76_PMU,G76_EMBEDDED_STATUS)==1 &&
        ReadWord(c,G76_PMU,G76_DOMAIN_CONFIG)==1 &&
        ReadWord(c,G76_PMU,G76_DOMAIN_STATUS)==1 &&
        ReadWord(c,G76_CMU,G76_PCLK_GATE)==G76_GATE_ON &&
        ReadWord(c,G76_CMU,G76_GPU_GATE)==G76_GATE_ON &&
        (ReadWord(c,G76_TOP,0x140)&~0x20000000u)==0x80600412u &&
        ReadWord(c,G76_TOP,0x148)==0x10000001u &&
        ReadWord(c,G76_GPU,0)==G76_ID;
}

static void IrqError(G76Interrupt *p, G76Word why)
{
    if (!p->Error) p->Error=why;
}

/* Separate from the general command allow list. No RMW of foreign bits. */
static void OwnMask(MP_DEVICE *c,G76Interrupt *p,BOOLEAN enable)
{
    WRITE_REGISTER_ULONG((PULONG)((PUCHAR)c->Mapping[G76_GPU]+0x28),enable ? G76_CLEAN_IRQ : 0);
    ++p->MaskWrites;
    ++c->Last.Writes;
    c->Last.LastWrite=0x28;
    c->Last.LastValue=enable ? G76_CLEAN_IRQ : 0;
}

/* Under lock. Once InFlight is cleared, ISR cannot access the mappings.
 * Retain observed values even on error. No other component's IRQ is ACKed. */
static void Disarm(MP_DEVICE *c,G76Interrupt *p)
{
    G76Word mask;
    c->InFlight=FALSE;
    if (!IrqAccess(c)) { IrqError(p,IRQ_GUARD); return; }
    mask=ReadWord(c,G76_GPU,0x28);
    if (p->Arm && p->MaskWrites==1 && mask==G76_CLEAN_IRQ)
        OwnMask(c,p,FALSE);
    else IrqError(p,IRQ_MASK);
    p->MaskAfter=ReadWord(c,G76_GPU,0x28);
    p->PendingAfter=ReadWord(c,G76_GPU,0x2c);
    if (p->MaskAfter || p->PendingAfter) IrqError(p,IRQ_DRAIN);
}

static NTSTATUS MpEnable(WDFINTERRUPT irq,WDFDEVICE device)
{
    MP_DEVICE *c=MpContext(device);
    if (!c->Prepared || irq!=c->Interrupt || c->InFlight || c->Online) return STATUS_INVALID_DEVICE_STATE;
    c->Online=TRUE;
    return STATUS_SUCCESS;
}
static NTSTATUS MpDisable(WDFINTERRUPT irq,WDFDEVICE device)
{
    MP_DEVICE *c=MpContext(device);
    if (irq!=c->Interrupt) return STATUS_INVALID_DEVICE_STATE;
    if (c->InFlight) {
        IrqError(&c->Last.Irq,IRQ_OFFLINE);
        Disarm(c,&c->Last.Irq);
    }
    c->Online=FALSE;
    return STATUS_SUCCESS;
}

static BOOLEAN MpIsr(WDFINTERRUPT irq,ULONG message)
{
    MP_DEVICE *c=MpContext(WdfInterruptGetDevice(irq));
    G76Interrupt *p=&c->Last.Irq;
    if (irq!=c->Interrupt || !c->Online || !c->InFlight || message!=0) return FALSE;
    ++p->IsrCount;
    if (!IrqAccess(c)) {
        IrqError(p,IRQ_GUARD);
        Disarm(c,p);
        return FALSE;
    }
    p->IsrMask=ReadWord(c,G76_GPU,0x28);
    p->IsrPending=ReadWord(c,G76_GPU,0x2c);
    p->IsrRaw=ReadWord(c,G76_GPU,0x20);
    p->IsrFault=ReadWord(c,G76_GPU,0x3c);
    if (p->IsrMask!=G76_CLEAN_IRQ || p->IsrPending!=G76_CLEAN_IRQ ||
        !(p->IsrRaw&G76_CLEAN_IRQ) || (p->IsrRaw&~(G76_CLEAN_IRQ|G76_POWER_IRQ)) ||
        p->IsrFault) IrqError(p,IRQ_PROOF);
    /* Deassert the line here. The passive owner, after revalidation,
     * acknowledges the latched RAW bit and checks that it is clear. */
    Disarm(c,p);
    if (p->Error) return FALSE;
    p->Claimed=1;
    return TRUE;
}

static int Pulse(void *context,G76Report *s)
{
    MP_DEVICE *c=(MP_DEVICE *)context;
    G76Interrupt *p=&s->Irq;
    G76Address start,now;
    G76Word raw;
    unsigned waits=0;
    if (s!=&c->Last || s->Phase!=G76_CLEAN || s->LastWrite!=0x30 ||
        s->LastValue!=8 || !(s->Actions&(1u<<G76_CLEAN)) || !s->Held ||
        (s->Valid&7)!=7 || p->Arm || p->MaskWrites || !p->CapsValid ||
        !(s->Last.Raw&G76_CLEAN_IRQ)) { IrqError(p,IRQ_PRE); return 0; }
    start=Time100ns();
    WdfInterruptAcquireLock(c->Interrupt);
    if (!c->Online || c->InFlight) IrqError(p,IRQ_OFFLINE);
    else if (!IrqAccess(c)) IrqError(p,IRQ_GUARD);
    else {
        raw=ReadWord(c,G76_GPU,0x20);
        if (!(raw&G76_CLEAN_IRQ) || (raw&~(G76_CLEAN_IRQ|G76_POWER_IRQ)) ||
            ReadWord(c,G76_GPU,0x34) || ReadWord(c,G76_GPU,0x3c) ||
            ReadWord(c,G76_GPU,0x2c) || ReadWord(c,G76_GPU,0x28)) IrqError(p,IRQ_PRE);
        else {
            p->MaskAfter=0xffffffffu;
            p->PendingAfter=0xffffffffu;
            p->Arm=1;
            c->InFlight=TRUE;
            OwnMask(c,p,TRUE);
            if (ReadWord(c,G76_GPU,0x28)!=G76_CLEAN_IRQ) {
                IrqError(p,IRQ_MASK);
                Disarm(c,p);
            }
        }
    }
    WdfInterruptReleaseLock(c->Interrupt);
    for (;;) {
        int done;
        now=Time100ns();
        WdfInterruptAcquireLock(c->Interrupt);
        if (now<start || now-start>200000ull || waits>=512) {
            if (now<start) IrqError(p,IRQ_CLOCK);
            else if (c->InFlight) IrqError(p,IRQ_TIMEOUT);
            else if (now-start>200000ull) IrqError(p,IRQ_LATE);
            if (c->InFlight) Disarm(c,p);
        }
        done=!c->InFlight;
        WdfInterruptReleaseLock(c->Interrupt);
        if (done) break;
        WaitStep();
        ++waits;
    }
    p->Waits=waits;
    return !p->Error && p->IsrCount==1 && p->Claimed==1 &&
           p->MaskWrites==2 && !p->MaskAfter && !p->PendingAfter;
}

static BOOLEAN ExpectedMemory(PCM_PARTIAL_RESOURCE_DESCRIPTOR r, unsigned index)
{
    return r && r->Type == CmResourceTypeMemory &&
           r->ShareDisposition == CmResourceShareDeviceExclusive &&
           r->Flags == ((index == G76_GPU || index == G76_MMU || index == G76_JOB) ? CM_RESOURCE_MEMORY_READ_WRITE : CM_RESOURCE_MEMORY_READ_ONLY);
}

/* GSI 319. Samsung bv_r32p1 mali_kbase_irq_linux.c debug self-test.
 * Separate line, separate lock. No AS or job submission interface. All MMU
 * writes are literal offsets and values under the MMU interrupt lock. */
static void TestError(G76MmuTest *t,unsigned why)
{
    if (!t->Error) t->Error=why;
}
/* Record the first failed cleanup predicate separately from IRQ_TIMEOUT.
 * TRANSTAB is tested for null only. Never publish a physical address.
 * The original proof still stops at its first failed predicate. */
static int TestReject(MP_DEVICE *c,unsigned reason,G76Word value)
{
    G76MmuTrace *r=&c->Last.Trace;
    if (r->StopSource && !r->Detail) {
        r->Detail=reason;
        r->Observed=value;
    }
    return 0;
}

static int OwnedTestLatch(const MP_DEVICE *c);

static int TestAccess(MP_DEVICE *c)
{
    G76Word v;
    if (!c->Mapping[G76_MMU] || !IrqAccess(c)) return TestReject(c,1,0);
    v=ReadWord(c,G76_GPU,0x34);
    if (c->Last.Test.MaskOff) {
        c->Last.Trace.GpuStatusAfterMaskOff=v;
        c->Last.Trace.StatusValid|=2;
    }
    if (v && (v!=0x10u || !OwnedTestLatch(c))) return TestReject(c,2,v);
    v=ReadWord(c,G76_GPU,0x3c); if (v) return TestReject(c,3,v);
    v=ReadWord(c,G76_GPU,0x20); if (v) return TestReject(c,4,v);
    v=ReadWord(c,G76_GPU,0x28); if (v) return TestReject(c,5,v);
    v=ReadWord(c,G76_GPU,0x2c); if (v) return TestReject(c,6,v);
    return 1;
}
static int TestIdle(MP_DEVICE *c)
{
    G76Word v;
    v=ReadWord(c,G76_MMU,0x428); if (v) return TestReject(c,7,v);
    v=ReadWord(c,G76_MMU,0x41c); if (v) return TestReject(c,8,v);
    if (ReadWord(c,G76_MMU,0x400)) return TestReject(c,9,1);
    if (ReadWord(c,G76_MMU,0x404)) return TestReject(c,10,1);
    v=ReadWord(c,G76_MMU,0x430)&15u;
    if (v>1 || (v && c->Last.Trace.GpuStatusAfterMaskOff==0x10u))
        return TestReject(c,11,v);
    return 1;
}
static void TestCleanupFailure(MP_DEVICE *c,unsigned why,unsigned detail,G76Word value)
{
    c->Last.Trace.CleanupError=why;
    TestReject(c,detail,value);
    TestError(&c->Last.Test,why);
}

/* Read-only, bounded observations under the MMU lock. These registers
 * are already in the read inventory. Capture independent evidence even
 * if the subsequent strict GPU_STATUS proof will refuse CLEAR. */
static int SampleMmu(MP_DEVICE *c,unsigned index)
{
    G76MmuPhase *p;
    if (index>=5 || !c->Mapping[G76_MMU] || !IrqAccess(c)) return 0;
    p=&c->Last.Samples[index];
    p->GpuStatus=ReadWord(c,G76_GPU,0x34);
    p->Raw=ReadWord(c,G76_MMU,0);
    p->Pending=ReadWord(c,G76_MMU,12);
    p->GpuFault=ReadWord(c,G76_GPU,0x3c);
    p->GpuRaw=ReadWord(c,G76_GPU,0x20);
    p->GpuMask=ReadWord(c,G76_GPU,0x28);
    p->GpuPending=ReadWord(c,G76_GPU,0x2c);
    p->AsStatus=ReadWord(c,G76_MMU,0x428);
    p->AsFault=ReadWord(c,G76_MMU,0x41c);
    p->AsConfig=ReadWord(c,G76_MMU,0x430)&15u;
    if (ReadWord(c,G76_MMU,0x400)) p->AsConfig|=16u;
    if (ReadWord(c,G76_MMU,0x404)) p->AsConfig|=32u;
    p->Mask=ReadWord(c,G76_MMU,8);
    p->Valid=1;
    return 1;
}

/* Phase-local observations alone cannot authorize a write. */
static int PhaseOk(const G76MmuPhase *p,G76Word raw,G76Word mask,
                   G76Word pending,G76Word allowed)
{
    return p->Valid==1 && p->Raw==raw && p->Mask==mask && p->Pending==pending &&
        !(p->GpuStatus&~allowed) && !p->GpuFault && !p->GpuRaw && !p->GpuMask &&
        !p->GpuPending && !p->AsStatus && !p->AsFault && p->AsConfig<=1;
}

/* Only the complete N976N FIX3 transition qualifies to continue the
 * pre-CLEAR proof. No general meaning is assigned to GPU_STATUS bits 4/5.
 * Caller holds the MMU interrupt lock. There is no such exception during
 * preflight, timeout, cancellation, late delivery or a repeated ISR. */
static int OwnedTestLatch(const MP_DEVICE *c)
{
    const G76Report *s=&c->Last;
    const G76MmuTest *t=&s->Test;
    const G76MmuTrace *r=&s->Trace;
    const G76MmuPhase *p=s->Samples;
    /* Extra and Test.Enabled in the published report are filled only
     * after G76Sample returns. Check the live KMDF resource here. */
    return c->MmuOnline && c->MmuInterrupt && s->Held && c->Extra[0].RawGsi==319 &&
        s->Irq.Claimed && s->Irq.AckChecked && !s->Irq.Error &&
        s->As[0].Empty==255 && s->As[1].Empty==255 &&
        c->Prepared && t->Armed && t->Injected && t->IsrCount==1 &&
        t->Raw==1 && t->Mask==1 && t->Pending==1 && t->MaskOff &&
        t->Writes==3 && !t->Ack && !t->Claimed && !t->Drained && !t->Error &&
        r->StopSource==STOP_ISR && r->Entries==1 && !r->Rejected &&
        r->FirstEntryMessage==1 && !r->DeadlineFlags &&
        r->Elapsed100ns==r->FirstIsr100ns && r->Elapsed100ns<=G76_MMU_LIMIT &&
        !r->CleanupError && !r->Detail && r->Valid==67u &&
        !r->MaskAfter && !r->PendAfter && r->StatusValid==3 &&
        r->GpuStatusBeforeMaskOff==0x30u && r->GpuStatusAfterMaskOff==0x10u &&
        PhaseOk(p,0,0,0,0) && PhaseOk(p+1,0,1,0,0) &&
        PhaseOk(p+2,1,1,1,0x30u) && p[2].GpuStatus==0x30u &&
        PhaseOk(p+3,1,0,0,0x10u) && p[3].GpuStatus==0x10u &&
        !(p[0].AsConfig|p[1].AsConfig|p[2].AsConfig|p[3].AsConfig) &&
        !p[4].Valid && !s->Proof.Valid && !s->Proof.LatchedClear;
}

/* Lock held. Record elapsed wall time at the servicing decision. Do not
 * penalize an on-time ISR when the passive waiter is scheduled later. */
static G76Word TestElapsed(MP_DEVICE *c)
{
    G76Address now=Time100ns(),elapsed;
    G76MmuTrace *r=&c->Last.Trace;
    if (now<c->MmuLast) {
        r->DeadlineFlags|=4;
        return 0xffffffffu;
    }
    c->MmuLast=now;
    elapsed=now-c->MmuStart;
    if (elapsed>G76_MMU_LIMIT) r->DeadlineFlags|=1;
    return elapsed>0xffffffffull ? 0xffffffffu : (G76Word)elapsed;
}

/* The timeout path retains its strict zero-status requirement. */
static void TestStop(MP_DEVICE *c,unsigned source)
{
    G76MmuTest *t=&c->Last.Test;
    G76MmuTrace *r=&c->Last.Trace;
    G76MmuProof *proof=&c->Last.Proof;
    c->MmuFlight=FALSE;
    r->StopSource=source;
    if (t->Injected) {
        const G76MmuPhase *p=&c->Last.Samples[2];
        if (!SampleMmu(c,2)) { TestCleanupFailure(c,IRQ_GUARD,12,0); return; }
        t->Mask=p->Mask;
        t->Pending=p->Pending;
        t->Raw=p->Raw;
    } else {
        if (!c->Mapping[G76_MMU] || !IrqAccess(c)) {
            TestCleanupFailure(c,IRQ_GUARD,12,0); return;
        }
        t->Mask=ReadWord(c,G76_MMU,8);
        t->Pending=ReadWord(c,G76_MMU,12);
        t->Raw=ReadWord(c,G76_MMU,0);
    }
    if (!t->Armed || t->Mask!=1) { TestCleanupFailure(c,IRQ_MASK,13,t->Mask); return; }
    /* Observe while the source is still unmasked. Do not leave an owned
     * level interrupt enabled just because GPU_STATUS changed. The full
     * post-mask access/idle checks remain mandatory before CLEAR. */
    r->GpuStatusBeforeMaskOff=t->Injected ? c->Last.Samples[2].GpuStatus : ReadWord(c,G76_GPU,0x34);
    r->StatusValid|=1;
    WRITE_REGISTER_ULONG((PULONG)((PUCHAR)c->Mapping[G76_MMU]+8),0);
    ++t->Writes;
    r->MaskAfter=ReadWord(c,G76_MMU,8); r->Valid|=1;
    if (r->MaskAfter) { TestCleanupFailure(c,IRQ_DRAIN,14,r->MaskAfter); return; }
    r->PendAfter=ReadWord(c,G76_MMU,12); r->Valid|=2;
    if (r->PendAfter) { TestCleanupFailure(c,IRQ_DRAIN,15,r->PendAfter); return; }
    t->MaskOff=1;
    if (!t->Injected) { TestCleanupFailure(c,IRQ_PROOF,16,0); return; }
    if (t->Pending!=1) { TestCleanupFailure(c,IRQ_PROOF,17,t->Pending); return; }
    if (t->Raw!=1) { TestCleanupFailure(c,IRQ_PROOF,18,t->Raw); return; }
    if (!SampleMmu(c,3)) { TestCleanupFailure(c,IRQ_PROOF,1,0); return; }
    if (!TestAccess(c) || !TestIdle(c)) { TestCleanupFailure(c,IRQ_PROOF,19,0); return; }
    if (c->Last.Samples[3].Raw!=1) {
        r->RawAfter=c->Last.Samples[3].Raw; r->Valid|=4;
        TestCleanupFailure(c,IRQ_PROOF,20,r->RawAfter); return;
    }
    if (!PhaseOk(&c->Last.Samples[2],1,1,1,0x30u) ||
        !PhaseOk(&c->Last.Samples[3],1,0,0,0x10u)) {
        TestCleanupFailure(c,IRQ_PROOF,19,0); return;
    }
    /* The earlier sample is not sufficient. Require the line still
     * masked, no pending delivery and exactly our test bit in RAW. */
    proof->Mask=ReadWord(c,G76_MMU,8); proof->Valid|=1;
    if (proof->Mask) { TestCleanupFailure(c,IRQ_PROOF,25,proof->Mask); return; }
    proof->Pending=ReadWord(c,G76_MMU,12); proof->Valid|=2;
    if (proof->Pending) { TestCleanupFailure(c,IRQ_PROOF,26,proof->Pending); return; }
    r->RawAfter=ReadWord(c,G76_MMU,0); r->Valid|=4;
    if (r->RawAfter!=1) { TestCleanupFailure(c,IRQ_PROOF,20,r->RawAfter); return; }
    WRITE_REGISTER_ULONG((PULONG)((PUCHAR)c->Mapping[G76_MMU]+4),1);
    proof->LatchedClear=(r->GpuStatusAfterMaskOff==0x10u) ? 1u : 0u;
    ++t->Writes;
    t->Ack=1;
    r->FinalRaw=ReadWord(c,G76_MMU,0); r->Valid|=8;
    if (r->FinalRaw) { TestCleanupFailure(c,IRQ_ACK,21,r->FinalRaw); return; }
    r->FinalMask=ReadWord(c,G76_MMU,8); r->Valid|=16;
    if (r->FinalMask) { TestCleanupFailure(c,IRQ_ACK,22,r->FinalMask); return; }
    r->FinalPend=ReadWord(c,G76_MMU,12); r->Valid|=32;
    if (r->FinalPend) { TestCleanupFailure(c,IRQ_ACK,23,r->FinalPend); return; }
    if (!TestIdle(c) || !SampleMmu(c,4) || !PhaseOk(&c->Last.Samples[4],0,0,0,0) ||
        (proof->LatchedClear && c->Last.Samples[4].AsConfig)) {
        TestCleanupFailure(c,IRQ_ACK,24,0); return;
    }
    t->Drained=1;
}
static NTSTATUS MpMmuEnable(WDFINTERRUPT irq,WDFDEVICE device)
{
    MP_DEVICE *c=MpContext(device);
    if (!c->Prepared || irq!=c->MmuInterrupt || c->MmuOnline || c->MmuFlight)
        return STATUS_INVALID_DEVICE_STATE;
    c->MmuOnline=TRUE;
    return STATUS_SUCCESS;
}
static NTSTATUS MpMmuDisable(WDFINTERRUPT irq,WDFDEVICE device)
{
    MP_DEVICE *c=MpContext(device);
    if (irq!=c->MmuInterrupt) return STATUS_INVALID_DEVICE_STATE;
    if (c->MmuFlight) {
        TestError(&c->Last.Test,IRQ_OFFLINE);
        if (c->Last.Test.Injected) {
            c->Last.Trace.Elapsed100ns=TestElapsed(c);
            c->Last.Trace.Valid|=64;
        }
        TestStop(c,STOP_DISABLE);
    }
    c->MmuOnline=FALSE;
    return STATUS_SUCCESS;
}
static BOOLEAN MpMmuIsr(WDFINTERRUPT irq,ULONG message)
{
    MP_DEVICE *c=MpContext(WdfInterruptGetDevice(irq));
    G76MmuTest *t=&c->Last.Test;
    G76MmuTrace *r=&c->Last.Trace;
    G76Word delta, reject;
    /* Never update an unarmed, closed or unrelated report. The only
     * registered callback here is for this object's own interrupt lock. */
    if (irq!=c->MmuInterrupt || !c->MmuFlight) return FALSE;
    delta=TestElapsed(c);
    if (!r->Entries) {
        r->FirstIsr100ns=delta;
        r->FirstEntryMessage=message;
    }
    if (r->Entries!=0xffffffffu) ++r->Entries;
    /* N976N 23H2 Wdf01000 passes the object ordinal even for line IRQs.
     * GSI 321 is object 0, GSI 319 is object 1. No fallback to zero. */
    reject=(!c->MmuOnline ? 1u : 0u) | (message!=1 ? 8u : 0u);
    if (reject) {
        if (!r->Rejected) { r->FirstReject=reject; r->FirstMessage=message; }
        if (r->Rejected!=0xffffffffu) ++r->Rejected;
        return FALSE;
    }
    ++t->IsrCount;
    r->Elapsed100ns=delta; r->Valid|=64;
    if (r->DeadlineFlags&4) TestError(t,IRQ_CLOCK);
    else if (r->DeadlineFlags&1) TestError(t,IRQ_LATE);
    else if (r->Rejected) TestError(t,IRQ_PROOF);
    TestStop(c,STOP_ISR);
    if (!t->Drained || r->CleanupError || r->Rejected) return FALSE;
    /* An owned and drained late interrupt is serviced, but never a PASS. */
    t->Claimed=1;
    return TRUE;
}
static int TestMmu(void *context,G76Report *s)
{
    MP_DEVICE *c=(MP_DEVICE *)context;
    G76MmuTest *t=&s->Test;
    G76MmuTrace *r=&s->Trace;
    unsigned waits=0,sleeps=0;
    NTSTATUS waitStatus=STATUS_SUCCESS;
    if (s!=&c->Last || s->Phase!=G76_FINAL || c->InFlight ||
        !s->Irq.Claimed || !s->Irq.AckChecked || s->Irq.Error ||
        !s->Held || s->As[0].Empty!=255 || s->As[1].Empty!=255 ||
        t->Armed || t->Writes || KeGetCurrentIrql()!=PASSIVE_LEVEL) {
        TestError(t,IRQ_PRE); return 0;
    }
    WdfInterruptAcquireLock(c->MmuInterrupt);
    if (!c->MmuOnline || c->MmuFlight) TestError(t,IRQ_OFFLINE);
    else if (!TestAccess(c)) TestError(t,IRQ_GUARD);
    else if (!TestIdle(c) || ReadWord(c,G76_MMU,0) ||
        ReadWord(c,G76_MMU,8) || ReadWord(c,G76_MMU,12)) TestError(t,IRQ_PRE);
    else if (!SampleMmu(c,0) || !PhaseOk(&s->Samples[0],0,0,0,0)) TestError(t,IRQ_PRE);
    else {
        t->Armed=1;
        c->MmuFlight=TRUE;
        r->Limit100ns=G76_MMU_LIMIT;
        WRITE_REGISTER_ULONG((PULONG)((PUCHAR)c->Mapping[G76_MMU]+8),1);
        ++t->Writes;
        if (!SampleMmu(c,1) || !PhaseOk(&s->Samples[1],0,1,0,0x20u) ||
            ReadWord(c,G76_MMU,8)!=1 || ReadWord(c,G76_MMU,0) ||
            ReadWord(c,G76_MMU,12) || !TestIdle(c)) {
            TestError(t,IRQ_MASK);
            TestStop(c,STOP_ARM);
        } else {
            c->MmuStart=c->MmuLast=Time100ns();
            WRITE_REGISTER_ULONG((PULONG)c->Mapping[G76_MMU],1);
            ++t->Writes;
            t->Injected=1;
        }
    }
    WdfInterruptReleaseLock(c->MmuInterrupt);
    for (;;) {
        int done;
        WdfInterruptAcquireLock(c->MmuInterrupt);
        if (c->MmuFlight) {
            G76Word delta=TestElapsed(c);
            if (waits>=512) r->DeadlineFlags|=2;
            if (waitStatus!=STATUS_SUCCESS) r->DeadlineFlags|=8;
            if (r->DeadlineFlags) {
                r->Elapsed100ns=delta; r->Valid|=64;
                TestError(t,(r->DeadlineFlags&12)?IRQ_CLOCK:IRQ_TIMEOUT);
                TestStop(c,(r->DeadlineFlags&12)?STOP_CLOCK:STOP_TIMEOUT);
            }
        }
        done=!c->MmuFlight;
        WdfInterruptReleaseLock(c->MmuInterrupt);
        if (done) break;
        /* Never sleep at DIRQL. Short fast path, then yield to the rest
         * of the system. A stopped clock cannot defeat the iteration cap. */
        if (waits<8) WaitStep();
        else {
            LARGE_INTEGER interval;
            interval.QuadPart=-10000;
            waitStatus=KeDelayExecutionThread(KernelMode,FALSE,&interval);
            ++sleeps;
        }
        ++waits;
    }
    r->SleepCount=sleeps;
    t->Waits=waits;
    return !t->Error && t->IsrCount==1 && t->Claimed && t->Drained &&
           t->Writes==4 && r->Entries==1 && !r->Rejected && r->StopSource==STOP_ISR &&
           r->FirstEntryMessage==1 && r->StatusValid==3 &&
           s->Proof.Valid==3 && !s->Proof.Mask && !s->Proof.Pending &&
           r->GpuStatusAfterMaskOff==(s->Proof.LatchedClear ? 0x10u : 0u) &&
           !r->CleanupError && !r->DeadlineFlags && r->Valid==127;
}

/* JOB1 interrupt diagnostic. R32P1 JM, software bit zero only, no JS writes.
 * KMDF serializes these callbacks on the third interrupt's spin lock.
 * The D0 thread does not wait or release a mapping while holding this lock. */
static int JobFail(G76Job *j,G76Word error,G76Word detail,G76Word observed)
{
    if (!j->Error) {
        j->Error=error;
        j->Detail=detail;
        j->Observed=observed;
    }
    return 0;
}
static int JobAccess(MP_DEVICE *c)
{
    return c->Mapping[G76_JOB] && c->Mapping[G76_MMU] && c->MemoryCount==6 &&
        c->Extra[1].RawGsi==320 && IrqAccess(c);
}
static int JobIndependentIdle(MP_DEVICE *c)
{
    return !ReadWord(c,G76_GPU,0x3c) && !ReadWord(c,G76_GPU,0x20) &&
        !ReadWord(c,G76_GPU,0x28) && !ReadWord(c,G76_GPU,0x2c) &&
        !ReadWord(c,G76_MMU,0) && !ReadWord(c,G76_MMU,8) && !ReadWord(c,G76_MMU,12);
}
static int JobSlotsIdle(MP_DEVICE *c,G76JobPhase *p)
{
    unsigned i;
    for (i=0;i<3;++i) {
        unsigned slot=0x800u+i*0x80u;
        p->Slot[i]=ReadWord(c,G76_JOB,slot+0x24);
        if (ReadWord(c,G76_JOB,slot+0x60)) p->NextBusyMask|=1u<<i;
    }
    return !(p->Slot[0] || p->Slot[1] || p->Slot[2] || p->NextBusyMask);
}
/* No status latched by the last CLEAR can replace live STATUS/NEXT reads.
 * Sample 2 precedes disarm. GPU_STATUS is diagnostic in that sample, never
 * a positive authorization for CLEAR. Require strict zero again after mask. */
static int JobSample(MP_DEVICE *c,unsigned phase)
{
    G76Job *j=&c->Last.Job;
    G76JobPhase *p;
    int idle;
    if (phase>=5 || (j->ValidMask&(1u<<phase)) || !JobAccess(c)) return 0;
    p=&j->Sample[phase];
    p->Raw=ReadWord(c,G76_JOB,0);
    p->Mask=ReadWord(c,G76_JOB,8);
    p->Pending=ReadWord(c,G76_JOB,12);
    p->GpuStatus=ReadWord(c,G76_GPU,0x34);
    idle=JobSlotsIdle(c,p);
    j->ValidMask|=1u<<phase;
    return idle && JobIndependentIdle(c) && p->Raw==(G76Word)(phase==2 || phase==3) &&
        p->Mask==(G76Word)(phase==1 || phase==2) && p->Pending==(G76Word)(phase==2) &&
        (phase==2 ? p->GpuStatus!=0xffffffffu : p->GpuStatus==0);
}
static int JobStrictIdle(MP_DEVICE *c)
{
    G76JobPhase check={0};
    return JobAccess(c) && !ReadWord(c,G76_GPU,0x34) && JobIndependentIdle(c) &&
        JobSlotsIdle(c,&check);
}
static void JobTime(MP_DEVICE *c)
{
    G76Job *j=&c->Last.Job;
    G76Address now=Time100ns(),delta;
    if (now<c->JobLast) { j->ClockFlags|=4; return; }
    c->JobLast=now;
    delta=now-c->JobStart;
    j->Elapsed100ns=delta>0xffffffffu ? 0xffffffffu : (G76Word)delta;
    if (delta>=G76_MMU_LIMIT) j->ClockFlags|=1;
}
/* A wrong message ID, disable, or timeout never earns a completion.
 * Retire only the exact synthetic bit we can still prove we own. */
static void JobStop(MP_DEVICE *c,unsigned source)
{
    G76Job *j=&c->Last.Job;
    int signal;
    if (!c->JobFlight) return;
    c->JobFlight=FALSE;
    j->StopSource=source;
    signal=j->Injected && JobSample(c,2);
    if (!j->Armed || !JobAccess(c) || ReadWord(c,G76_JOB,8)!=1) {
        JobFail(j,IRQ_GUARD,6,0); return;
    }
    WRITE_REGISTER_ULONG((PULONG)((PUCHAR)c->Mapping[G76_JOB]+8),0);
    ++j->Writes;
    j->MaskOff=1;
    if (!j->Injected) return;
    if (!JobSample(c,3) || !signal || j->Writes!=3) {
        JobFail(j,IRQ_PROOF,7,j->Sample[3].GpuStatus); return;
    }
    if (!JobStrictIdle(c)) { JobFail(j,IRQ_GUARD,8,0); return; }
    j->RecheckMask=ReadWord(c,G76_JOB,8); j->ProofValid|=1;
    if (j->RecheckMask) { JobFail(j,IRQ_PROOF,9,j->RecheckMask); return; }
    j->RecheckPend=ReadWord(c,G76_JOB,12); j->ProofValid|=2;
    if (j->RecheckPend) { JobFail(j,IRQ_PROOF,10,j->RecheckPend); return; }
    j->RecheckRaw=ReadWord(c,G76_JOB,0); j->ProofValid|=4;
    if (j->RecheckRaw!=1) { JobFail(j,IRQ_PROOF,11,j->RecheckRaw); return; }
    WRITE_REGISTER_ULONG((PULONG)((PUCHAR)c->Mapping[G76_JOB]+4),1);
    ++j->Writes;
    j->Ack=1;
    if (!JobSample(c,4)) { JobFail(j,IRQ_ACK,12,j->Sample[4].Raw); return; }
    j->Drained=1;
}
static NTSTATUS MpJobEnable(WDFINTERRUPT irq,WDFDEVICE device)
{
    MP_DEVICE *c=MpContext(device);
    if (!c->Prepared || irq!=c->JobInterrupt || c->JobOnline || c->JobFlight)
        return STATUS_INVALID_DEVICE_STATE;
    c->JobOnline=TRUE;
    return STATUS_SUCCESS;
}
static NTSTATUS MpJobDisable(WDFINTERRUPT irq,WDFDEVICE device)
{
    MP_DEVICE *c=MpContext(device);
    if (irq!=c->JobInterrupt) return STATUS_INVALID_DEVICE_STATE;
    if (c->JobFlight) {
        JobTime(c);
        JobFail(&c->Last.Job,IRQ_OFFLINE,13,0);
        JobStop(c,STOP_DISABLE);
    }
    c->JobOnline=FALSE;
    return STATUS_SUCCESS;
}
static BOOLEAN MpJobIsr(WDFINTERRUPT irq,ULONG message)
{
    MP_DEVICE *c=MpContext(WdfInterruptGetDevice(irq));
    G76Job *j=&c->Last.Job;
    if (irq!=c->JobInterrupt || !c->JobFlight) return FALSE;
    JobTime(c);
    ++j->Entries;
    j->FirstId=message;
    /* Third ordinal predicted from .13 MMU ordinal 1. Direct measurement
     * still required. Any other value stops this trial with the ID saved. */
    if (message!=2 || !c->JobOnline) JobFail(j,IRQ_PROOF,14,message);
    if (j->ClockFlags) JobFail(j,(j->ClockFlags&4)?IRQ_CLOCK:IRQ_LATE,15,j->ClockFlags);
    JobStop(c,STOP_ISR);
    if (!j->Drained || message!=2 || !c->JobOnline) return FALSE;
    j->Claimed=1;
    return TRUE;
}
static int TestJob(void *context,G76Report *s)
{
    MP_DEVICE *c=(MP_DEVICE *)context;
    G76Job *j=&s->Job;
    NTSTATUS waitStatus=STATUS_SUCCESS;
    unsigned waits=0,sleeps=0;
    if (s!=&c->Last || s->Phase!=G76_FINAL || c->InFlight || c->MmuFlight || !s->Held ||
        !s->Irq.Claimed || !s->Irq.AckChecked || s->Irq.Error || s->Irq.JsPresent!=7 ||
        !s->Test.Claimed || !s->Test.Drained || s->Test.Error || s->AfterIrqAs.Empty!=255 ||
        s->AfterIrqMmu.Valid!=511 || j->Armed || j->Writes || KeGetCurrentIrql()!=PASSIVE_LEVEL)
        return JobFail(j,IRQ_PRE,1,0);
    WdfInterruptAcquireLock(c->JobInterrupt);
    if (!c->JobOnline || c->JobFlight) JobFail(j,IRQ_OFFLINE,2,0);
    else if (!JobSample(c,0) || !JobStrictIdle(c) || ReadWord(c,G76_JOB,8) ||
             ReadWord(c,G76_JOB,12) || ReadWord(c,G76_JOB,0)) JobFail(j,IRQ_PRE,3,0);
    else {
        j->Armed=1;
        c->JobFlight=TRUE;
        WRITE_REGISTER_ULONG((PULONG)((PUCHAR)c->Mapping[G76_JOB]+8),1);
        ++j->Writes;
        if (!JobSample(c,1) || !JobStrictIdle(c) || ReadWord(c,G76_JOB,8)!=1 ||
            ReadWord(c,G76_JOB,12) || ReadWord(c,G76_JOB,0)) {
            JobFail(j,IRQ_MASK,4,0);
            JobStop(c,STOP_ARM);
        } else {
            c->JobLast=c->JobStart=Time100ns();
            WRITE_REGISTER_ULONG((PULONG)c->Mapping[G76_JOB],1);
            ++j->Writes;
            j->Injected=1;
        }
    }
    WdfInterruptReleaseLock(c->JobInterrupt);
    for (;;) {
        int done;
        WdfInterruptAcquireLock(c->JobInterrupt);
        if (c->JobFlight) {
            JobTime(c);
            if (waits>=512) j->ClockFlags|=2;
            if (waitStatus!=STATUS_SUCCESS) j->ClockFlags|=8;
            if (j->ClockFlags) {
                JobFail(j,(j->ClockFlags&12)?IRQ_CLOCK:IRQ_TIMEOUT,16,j->ClockFlags);
                JobStop(c,(j->ClockFlags&12)?STOP_CLOCK:STOP_TIMEOUT);
            }
        }
        done=!c->JobFlight;
        WdfInterruptReleaseLock(c->JobInterrupt);
        if (done) break;
        if (waits<8) WaitStep();
        else {
            LARGE_INTEGER interval;
            interval.QuadPart=-10000;
            waitStatus=KeDelayExecutionThread(KernelMode,FALSE,&interval);
            ++sleeps;
        }
        ++waits;
    }
    j->Waits=waits;
    j->Sleeps=sleeps;
    if (waitStatus!=STATUS_SUCCESS) { j->ClockFlags|=8; JobFail(j,IRQ_CLOCK,16,j->ClockFlags); }
    if (j->Error || j->Entries!=1 || !j->Claimed || !j->Drained || j->Writes!=4 ||
        j->StopSource!=STOP_ISR || j->FirstId!=2 || j->ValidMask!=31 || j->ProofValid!=7)
        return 0;
    WdfInterruptAcquireLock(c->JobInterrupt);
    if (c->JobOnline && JobStrictIdle(c) && !ReadWord(c,G76_JOB,8) &&
        !ReadWord(c,G76_JOB,12) && !ReadWord(c,G76_JOB,0)) j->PostChecked=1;
    else JobFail(j,IRQ_DRAIN,17,0);
    WdfInterruptReleaseLock(c->JobInterrupt);
    return j->PostChecked!=0;
}

NTSTATUS MpEvtPrepareHardware(WDFDEVICE Device, WDFCMRESLIST Raw, WDFCMRESLIST Translated)
{
    MP_DEVICE *c = MpContext(Device);
    unsigned i;
    ULONG count,first;
    if (c->Prepared) return STATUS_INVALID_DEVICE_STATE;
    RtlZeroMemory(c->Base, sizeof(c->Base));
    count=WdfCmResourceListGetCount(Raw);
    if (count!=WdfCmResourceListGetCount(Translated) ||
        count!=G76_WINDOWS+G76_IRQS)
        return STATUS_DEVICE_CONFIGURATION_ERROR;
    first=count-G76_IRQS;
    if (c->Attempted && first!=c->MemoryCount) return STATUS_INVALID_DEVICE_STATE;
    for (i = 0; i < G76_WINDOWS; ++i) {
        PCM_PARTIAL_RESOURCE_DESCRIPTOR r = WdfCmResourceListGetDescriptor(Raw, i);
        PCM_PARTIAL_RESOURCE_DESCRIPTOR t = WdfCmResourceListGetDescriptor(Translated, i);
        /* Only CMU_TOP overlaps TSP0/BAT0. The shared descriptor must
         * agree in both lists. The mapping itself remains strictly RO. */
        if (i == G76_TOP) {
            if (!N976nClockSharePreparePair(r,t)) return STATUS_DEVICE_CONFIGURATION_ERROR;
        } else if (!ExpectedMemory(r,i) || !ExpectedMemory(t,i)) {
            return STATUS_DEVICE_CONFIGURATION_ERROR;
        }
        if (!G76Resource(i, (G76Address)r->u.Memory.Start.QuadPart, (G76Address)t->u.Memory.Start.QuadPart,
                         r->u.Memory.Length, t->u.Memory.Length)) return STATUS_DEVICE_CONFIGURATION_ERROR;
        c->Base[i] = t->u.Memory.Start;
    }
    for (i=0; i<G76_IRQS; ++i) {
        PCM_PARTIAL_RESOURCE_DESCRIPTOR a=WdfCmResourceListGetDescriptor(Raw,first+i);
        PCM_PARTIAL_RESOURCE_DESCRIPTOR t=WdfCmResourceListGetDescriptor(Translated,first+i);
        if (!a || !t || a->Type!=CmResourceTypeInterrupt || t->Type!=CmResourceTypeInterrupt ||
            a->ShareDisposition!=CmResourceShareDeviceExclusive || t->ShareDisposition!=CmResourceShareDeviceExclusive ||
            a->Flags!=CM_RESOURCE_INTERRUPT_LEVEL_SENSITIVE || t->Flags!=CM_RESOURCE_INTERRUPT_LEVEL_SENSITIVE ||
            a->u.Interrupt.Vector!=G76Gsi[i] || t->u.Interrupt.Vector==0xffffffffu || !t->u.Interrupt.Vector || !t->u.Interrupt.Affinity ||
            t->u.Interrupt.Level<=DISPATCH_LEVEL || t->u.Interrupt.Level>15)
            return STATUS_DEVICE_CONFIGURATION_ERROR;
        if (!i) {
            c->Vector=t->u.Interrupt.Vector;
            c->Irql=t->u.Interrupt.Level;
        } else {
            G76ExtraIrq *e=&c->Extra[i-1];
            if (t->u.Interrupt.Vector==c->Vector ||
                (i==2 && t->u.Interrupt.Vector==c->Extra[0].Vector))
                return STATUS_DEVICE_CONFIGURATION_ERROR;
            e->RawGsi=a->u.Interrupt.Vector;
            e->Vector=t->u.Interrupt.Vector;
            e->Irql=t->u.Interrupt.Level;
        }
    }
    /* KMDF per-start objects. Explicit descriptor pairs, JOB is the third object. */
    {
        WDF_INTERRUPT_CONFIG config;
        NTSTATUS status;
        WDF_INTERRUPT_CONFIG_INIT(&config,MpIsr,NULL);
        config.PassiveHandling=FALSE;
        config.AutomaticSerialization=FALSE;
        config.EvtInterruptEnable=MpEnable;
        config.EvtInterruptDisable=MpDisable;
        config.InterruptRaw=WdfCmResourceListGetDescriptor(Raw,first);
        config.InterruptTranslated=WdfCmResourceListGetDescriptor(Translated,first);
        status=WdfInterruptCreate(Device,&config,WDF_NO_OBJECT_ATTRIBUTES,&c->Interrupt);
        if (!NT_SUCCESS(status)) return status;
        WDF_INTERRUPT_CONFIG_INIT(&config,MpMmuIsr,NULL);
        config.PassiveHandling=FALSE;
        config.AutomaticSerialization=FALSE;
        config.EvtInterruptEnable=MpMmuEnable;
        config.EvtInterruptDisable=MpMmuDisable;
        config.InterruptRaw=WdfCmResourceListGetDescriptor(Raw,first+1);
        config.InterruptTranslated=WdfCmResourceListGetDescriptor(Translated,first+1);
        status=WdfInterruptCreate(Device,&config,WDF_NO_OBJECT_ATTRIBUTES,&c->MmuInterrupt);
        if (!NT_SUCCESS(status)) return status;
        WDF_INTERRUPT_CONFIG_INIT(&config,MpJobIsr,NULL);
        config.PassiveHandling=FALSE;
        config.AutomaticSerialization=FALSE;
        config.EvtInterruptEnable=MpJobEnable;
        config.EvtInterruptDisable=MpJobDisable;
        config.InterruptRaw=WdfCmResourceListGetDescriptor(Raw,first+2);
        config.InterruptTranslated=WdfCmResourceListGetDescriptor(Translated,first+2);
        status=WdfInterruptCreate(Device,&config,WDF_NO_OBJECT_ATTRIBUTES,&c->JobInterrupt);
        if (!NT_SUCCESS(status)) return status;
    }
    c->MemoryCount=first;
    c->Prepared = TRUE;
    return STATUS_SUCCESS;
}

#include "Memory.h"

/* PnP and power callbacks are serialized by KMDF. Attempted survives a
 * resource rebalance. The volatile subkey prevents another attempt on a
 * driver reload for this device instance in the same loaded SYSTEM hive. */
NTSTATUS MpEvtD0Entry(WDFDEVICE Device, WDF_POWER_DEVICE_STATE PreviousState)
{
    MP_DEVICE *c = MpContext(Device);
    const G76Io io = { c, MapPage, ReadWord, UnmapPage, WriteGpu, Time100ns, WaitStep, Pulse, TestMmu, TestJob };
    UNICODE_STRING sessionName = RTL_CONSTANT_STRING(L"MaliMmu6Session");
    UNICODE_STRING name = RTL_CONSTANT_STRING(L"MaliMmu6");
    LARGE_INTEGER now;
    UNICODE_STRING previous[] = {
        RTL_CONSTANT_STRING(L"MaliMmu2Session"),
        RTL_CONSTANT_STRING(L"MaliMmu3Session"),
        RTL_CONSTANT_STRING(L"MaliMmu3Fix1Session"),
        RTL_CONSTANT_STRING(L"MaliMmu3Fix2Session"),
        RTL_CONSTANT_STRING(L"MaliMmu3Fix3Session"),
        RTL_CONSTANT_STRING(L"MaliMmu3Fix4Session"),
        RTL_CONSTANT_STRING(L"MaliMmu4Session"),
        RTL_CONSTANT_STRING(L"MaliJob1Session")
    };
    unsigned i;
    WDFKEY hardware, session, prior;
    BOOLEAN stale=FALSE;
    ULONG disposition = 0;
    NTSTATUS status;

    if (!c->Prepared || !c->Online || !c->MmuOnline || !c->JobOnline || KeGetCurrentIrql() != PASSIVE_LEVEL) return STATUS_INVALID_DEVICE_STATE;
    if (c->Attempted) return c->Outcome;
    c->Attempted = TRUE;
    c->Outcome = STATUS_DEVICE_NOT_READY;
    G76Initialize(&c->Last);

    status = WdfDeviceOpenRegistryKey(Device, PLUGPLAY_REGKEY_DEVICE,
        KEY_CREATE_SUB_KEY | KEY_SET_VALUE | KEY_ENUMERATE_SUB_KEYS, WDF_NO_OBJECT_ATTRIBUTES, &hardware);
    if (!NT_SUCCESS(status)) return status;
    /* A live .8 through .15 may still hold powered units. Defer the entire test
     * until a fresh hive. Never reopen the prior session for writing. */
    for (i=0; i<sizeof(previous)/sizeof(previous[0]); ++i) {
        status = WdfRegistryOpenKey(hardware,&previous[i],KEY_QUERY_VALUE,WDF_NO_OBJECT_ATTRIBUTES,&prior);
        if (NT_SUCCESS(status)) {
            WdfRegistryClose(prior);
            stale=TRUE;
            break;
        } else if (status!=STATUS_OBJECT_NAME_NOT_FOUND) {
            WdfRegistryClose(hardware);
            return status;
        }
    }
    status = WdfRegistryCreateKey(hardware, &sessionName, KEY_SET_VALUE, REG_OPTION_VOLATILE,
        &disposition, WDF_NO_OBJECT_ATTRIBUTES, &session);
    if (!NT_SUCCESS(status)) {
        WdfRegistryClose(hardware);
        return status;
    }

    if (disposition != REG_CREATED_NEW_KEY) {
        WdfRegistryClose(session);
        WdfRegistryClose(hardware);
        return STATUS_DEVICE_NOT_READY;
    }
    if (!stale && PreviousState == WdfPowerDeviceD3Final && WdfDeviceGetSystemPowerAction(Device) == PowerActionNone) {
        /* A .15 rebound in this boot cannot know the new session key.
         * Reserve an empty volatile prior-session fence that .15 recognizes.
         * Do not alter an existing key or fabricate any measurement. */
        UNICODE_STRING fenceName = RTL_CONSTANT_STRING(L"MaliMmu3Fix4Session");
        ULONG created=0;
        status=WdfRegistryCreateKey(hardware,&fenceName,KEY_QUERY_VALUE,REG_OPTION_VOLATILE,
                                    &created,WDF_NO_OBJECT_ATTRIBUTES,&prior);
        if (NT_SUCCESS(status)) WdfRegistryClose(prior);
        if (!NT_SUCCESS(status) || created!=REG_CREATED_NEW_KEY) {
            WdfRegistryClose(session);
            WdfRegistryClose(hardware);
            return NT_SUCCESS(status) ? STATUS_INVALID_DEVICE_STATE : status;
        }
        G76Sample(&io, &c->Last);
    } else {
        c->Last.Result = G76_NOT_INITIAL;
        c->Last.Complete = 1;
    }

    /* Publish only after all maps have gone away. The session value is
     * committed last. Observers must match both full records byte for byte. */
    c->Last.Extra[0]=c->Extra[0];
    c->Last.Extra[1]=c->Extra[1];
    c->Last.Test.StaleSession=stale;
    c->Last.Test.Enabled=1;
    c->Last.Irq.Enabled=1;
    c->Last.Irq.RawGsi=G76_GSI;
    c->Last.Irq.Vector=c->Vector;
    c->Last.Irq.Irql=c->Irql;
    c->Last.Resources.MemoryCount=c->MemoryCount;
    c->Last.Resources.JobBytes=G76_JOB_BYTES;
    c->Last.Resources.Connected=1;
    c->Last.Resources.JobGsi=c->Extra[1].RawGsi;
    QualifyMemory(c);
    KeQuerySystemTimePrecise(&now);
    c->Last.FileTime = (G76Address)now.QuadPart;
    c->Last.InterruptTime = KeQueryInterruptTime();
    status = WdfRegistryAssignValue(hardware, &name, REG_BINARY, sizeof(c->Last), &c->Last);
    if (NT_SUCCESS(status))
        status = WdfRegistryAssignValue(session, &name, REG_BINARY, sizeof(c->Last), &c->Last);
    WdfRegistryClose(session);
    WdfRegistryClose(hardware);
    if (!NT_SUCCESS(status)) return status;

    if (stale || c->Last.Result == G76_MEASURED) c->Outcome = STATUS_SUCCESS;
    else if (c->Last.Result == G76_MAP) c->Outcome = STATUS_INSUFFICIENT_RESOURCES;
    return c->Outcome;
}

NTSTATUS MpEvtReleaseHardware(WDFDEVICE Device, WDFCMRESLIST Translated)
{
    MP_DEVICE *c = MpContext(Device);
    UNREFERENCED_PARAMETER(Translated);
    c->Prepared = FALSE;
    c->Interrupt = NULL;
    c->MmuInterrupt = NULL;
    c->JobInterrupt = NULL;
    RtlZeroMemory(c->Base, sizeof(c->Base));
    return STATUS_SUCCESS;
}

NTSTATUS MpEvtDeviceAdd(WDFDRIVER Driver, PWDFDEVICE_INIT DeviceInit)
{
    WDF_PNPPOWER_EVENT_CALLBACKS pnp;
    WDF_OBJECT_ATTRIBUTES attr;
    WDFDEVICE device;
    WDF_DMA_ENABLER_CONFIG dma;
    MP_DEVICE *c;
    NTSTATUS status;
    UNREFERENCED_PARAMETER(Driver);
    WDF_PNPPOWER_EVENT_CALLBACKS_INIT(&pnp);
    pnp.EvtDevicePrepareHardware = MpEvtPrepareHardware;
    pnp.EvtDeviceD0EntryPostInterruptsEnabled = MpEvtD0Entry;
    pnp.EvtDeviceReleaseHardware = MpEvtReleaseHardware;
    WdfDeviceInitSetPnpPowerEventCallbacks(DeviceInit, &pnp);
    N976nClockShareRegister(DeviceInit);
    WDF_OBJECT_ATTRIBUTES_INIT_CONTEXT_TYPE(&attr, MP_DEVICE);
    status=WdfDeviceCreate(&DeviceInit,&attr,&device);
    if (!NT_SUCCESS(status)) return status;
    c=MpContext(device);
    WdfDeviceSetAlignmentRequirement(device,G76_PAGE-1u);
    WDF_DMA_ENABLER_CONFIG_INIT(&dma,WdfDmaProfileScatterGather,G76_BYTES);
    dma.AddressWidthOverride=32;
    c->DmaStatus=WdfDmaEnablerCreate(device,&dma,WDF_NO_OBJECT_ATTRIBUTES,&c->Dma);
    /* A failed DMA adapter is a reported diagnostic outcome. IRQ1 remains
     * available and no common buffer is requested without a valid enabler. */
    return STATUS_SUCCESS;
}

NTSTATUS DriverEntry(PDRIVER_OBJECT DriverObject, PUNICODE_STRING RegistryPath)
{
    WDF_DRIVER_CONFIG config;
    WDF_DRIVER_CONFIG_INIT(&config, MpEvtDeviceAdd);
    return WdfDriverCreate(DriverObject, RegistryPath, WDF_NO_OBJECT_ATTRIBUTES, &config, WDF_NO_HANDLE);
}
