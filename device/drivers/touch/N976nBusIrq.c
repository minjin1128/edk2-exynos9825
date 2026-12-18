/* SPDX-License-Identifier: GPL-2.0-only */
#include "N976nBusIrq.h"
#include "N976nBusEngine.h"
#include "N976nDemoRuntime.h"
#include "IrqResources.h"

typedef struct {
    N976N_DEMO_RUNTIME *Runtime;
    N976N_IRQ_TRANSFER Transfer;
    KEVENT Completion;
    BOOLEAN Online, Cancelled, InFlight, Cleaning;
    volatile LONG Caller;
    ULONGLONG ClaimedInterrupts, UnclaimedInterrupts, WaitTimeouts, Commands;
    ULONGLONG LargeTailDone, NodevDeferred, NodevDeferredRetired;
} BUS_IRQ_CONTEXT;
WDF_DECLARE_CONTEXT_TYPE_WITH_NAME(BUS_IRQ_CONTEXT,BusContext);

static EVT_WDF_INTERRUPT_ISR BusIsr;
static EVT_WDF_INTERRUPT_DPC BusDpc;
static EVT_WDF_INTERRUPT_ENABLE BusEnable;
static EVT_WDF_INTERRUPT_DISABLE BusDisable;

static BOOLEAN BusIsr(WDFINTERRUPT irq,ULONG message)
{
    BUS_IRQ_CONTEXT *b=BusContext(irq);
    UNREFERENCED_PARAMETER(message);
    if (!b->Online || !b->InFlight || b->Transfer.Finished || !N976nIrqService(&b->Transfer)) {
        ++b->UnclaimedInterrupts;
        return FALSE;
    }
    ++b->ClaimedInterrupts;
    if (b->Transfer.Finished || b->Transfer.RetirePending) WdfInterruptQueueDpcForIsr(irq);
    return TRUE;
}

static VOID BusDpc(WDFINTERRUPT irq,WDFOBJECT associated)
{
    UNREFERENCED_PARAMETER(associated);
    /* A deferred signal from an older command cannot complete a newer one.
     * Only Transfer.Finished, protected by this interrupt's lock, decides. */
    KeSetEvent(&BusContext(irq)->Completion,IO_NO_INCREMENT,FALSE);
}

static NTSTATUS BusEnable(WDFINTERRUPT irq,WDFDEVICE device)
{
    BUS_IRQ_CONTEXT *b=BusContext(irq);
    N976N_DEMO_RUNTIME *r=b->Runtime;
    N976N_U32 enable=~0u,status=~0u;
    UNREFERENCED_PARAMETER(device);
    if (!r || b->InFlight || r->Quarantined || !r->Io.StillOwned(r,r->Lease.Generation) ||
        !r->Io.Read32(r,0x20,&enable) || !r->Io.Read32(r,0x24,&status) || enable || status)
        return STATUS_DEVICE_NOT_READY;
    b->Cancelled=FALSE; b->Cleaning=FALSE; b->Online=TRUE;
    return STATUS_SUCCESS;
}

static NTSTATUS BusDisable(WDFINTERRUPT irq,WDFDEVICE device)
{
    BUS_IRQ_CONTEXT *b=BusContext(irq);
    UNREFERENCED_PARAMETER(device);
    if (b->InFlight && !b->Transfer.Finished) N976nIrqAbort(&b->Transfer,N976nHsiCancelled);
    b->Online=FALSE; b->Cancelled=TRUE; b->Cleaning=FALSE;
    return STATUS_SUCCESS;
}

static N976N_HSI_STATUS Execute(void *context,const N976N_HSI_LEASE *lease,
    N976N_U8 command,int receive,N976N_U8 *bytes,N976N_U32 count,int first,N976N_HSI_RESULT *result)
{
    N976N_DEMO_RUNTIME *r=context;
    WDFINTERRUPT irq=r->BusInterrupt;
    if (!irq || KeGetCurrentIrql()!=PASSIVE_LEVEL) return (N976N_HSI_STATUS)(result->Status=N976nHsiOwnership);
    BUS_IRQ_CONTEXT *b=BusContext(irq);
    if (InterlockedCompareExchange(&b->Caller,1,0)!=0)
        return (N976N_HSI_STATUS)(result->Status=N976nHsiOwnership);
    KeClearEvent(&b->Completion);
    WdfInterruptAcquireLock(irq);
    BOOLEAN cleanupCommand=(command==0x11 && !receive && count==0) || (command==0x30 && count==2);
    if (!b->Online || b->Cancelled || (b->Cleaning && !cleanupCommand)) {
        WdfInterruptReleaseLock(irq);
        InterlockedExchange(&b->Caller,0);
        return (N976N_HSI_STATUS)(result->Status=N976nHsiCancelled);
    }
    ++b->Commands;
    b->InFlight=TRUE;
    N976nIrqBegin(&b->Transfer,&r->Io,lease,command,receive,bytes,count,first);
    /* A command has at most two STOP-terminated messages. The absolute cap
     * below bounds the waiter even if its high-resolution source misbehaves. */
    ULONGLONG wallStart=KeQueryInterruptTime();
    while (!b->Transfer.Finished) {
        if (b->Transfer.RetirePending) {
            if (b->Transfer.RetirePending==N976nRetireNodev) {
                /* The ISR already masked the exact zero-byte NODEV. Give the
                 * controller one STOP interval outside the interrupt lock.
                 * Caller and InFlight remain held. Cancel can finish this
                 * transfer while asleep. No command, no FIFO polling. */
                LARGE_INTEGER settle;
                settle.QuadPart=-10000; /* 1 ms, original RUN deadline applies */
                ++b->NodevDeferred;
                WdfInterruptReleaseLock(irq);
                NTSTATUS delayStatus=KeDelayExecutionThread(KernelMode,FALSE,&settle);
                WdfInterruptAcquireLock(irq);
                if (b->Transfer.Finished) break;
                if (delayStatus!=STATUS_SUCCESS || !b->Online || b->Cancelled) {
                    N976nIrqAbort(&b->Transfer,N976nHsiCancelled);
                    break;
                }
            }
            N976nIrqFinishDeferred(&b->Transfer);
            if (b->Transfer.Finished) break;
        }
        ULONGLONG now=r->Io.NowUs(r);
        ULONGLONG start=b->Transfer.StartUs;
        if (now<start) {
            N976nIrqAbort(&b->Transfer,N976nHsiClock);
            break;
        }
        if (now-start>=N976N_HSI_TIMEOUT_US) {
            ++b->WaitTimeouts;
            N976nIrqAbort(&b->Transfer,N976nHsiTimeout);
            break;
        }
        if (KeQueryInterruptTime()-wallStart > 2ULL*N976N_HSI_TIMEOUT_US*10+10000ULL) {
            N976nIrqAbort(&b->Transfer,N976nHsiClock);
            break;
        }
        LARGE_INTEGER remaining;
        remaining.QuadPart=-(LONGLONG)((N976N_HSI_TIMEOUT_US-(now-start))*10ULL);
        WdfInterruptReleaseLock(irq);
        NTSTATUS waited=KeWaitForSingleObject(&b->Completion,Executive,KernelMode,FALSE,&remaining);
        WdfInterruptAcquireLock(irq);
        if (!b->Transfer.Finished && waited!=STATUS_SUCCESS && waited!=STATUS_TIMEOUT)
            N976nIrqAbort(&b->Transfer,N976nHsiCancelled);
    }
    if (b->Transfer.Report.Retired && b->Transfer.Report.Status==N976nHsiController &&
        b->Transfer.Report.Wait.BusyClear.Iteration)
        ++b->NodevDeferredRetired;
    if (command==0x61 && b->Transfer.Report.Retired &&
        b->Transfer.Report.Status==N976nHsiOk &&
        ((b->Transfer.Report.Wait.Last.Fifo>>16)&127U)>16)
        ++b->LargeTailDone;
    b->InFlight=FALSE;
    WdfInterruptReleaseLock(irq);
    /* Caller stays exclusively held. No ISR or DPC writes this report or its
     * private payload after InFlight closes. Copy out at PASSIVE_LEVEL. */
    *result=b->Transfer.Report;
    if (receive && result->Status==N976nHsiOk && result->Retired && result->RxBytes==count)
        RtlCopyMemory(bytes,b->Transfer.Data,count);
    InterlockedExchange(&b->Caller,0);
    return (N976N_HSI_STATUS)result->Status;
}

NTSTATUS N976nBusIrqPrepare(WDFDEVICE device,WDFCMRESLIST raw,WDFCMRESLIST translated,
                            ULONG index,N976N_DEMO_RUNTIME *r)
{
    if (!r || r->BusInterrupt || index!=N976N_HSI_IRQ_INDEX ||
        WdfCmResourceListGetCount(raw)!=N976N_IRQ_RESOURCE_COUNT ||
        WdfCmResourceListGetCount(translated)!=N976N_IRQ_RESOURCE_COUNT) return STATUS_DEVICE_CONFIGURATION_ERROR;
    PCM_PARTIAL_RESOURCE_DESCRIPTOR a=WdfCmResourceListGetDescriptor(raw,index);
    PCM_PARTIAL_RESOURCE_DESCRIPTOR t=WdfCmResourceListGetDescriptor(translated,index);
    if (!a || !t || a->Type!=CmResourceTypeInterrupt || t->Type!=CmResourceTypeInterrupt ||
        a->ShareDisposition!=CmResourceShareDeviceExclusive || t->ShareDisposition!=CmResourceShareDeviceExclusive ||
        a->Flags!=CM_RESOURCE_INTERRUPT_LEVEL_SENSITIVE || t->Flags!=CM_RESOURCE_INTERRUPT_LEVEL_SENSITIVE ||
        a->u.Interrupt.Vector!=420 || !t->u.Interrupt.Vector || !t->u.Interrupt.Affinity)
        return STATUS_DEVICE_CONFIGURATION_ERROR;
    WDF_INTERRUPT_CONFIG cfg;
    WDF_INTERRUPT_CONFIG_INIT(&cfg,BusIsr,BusDpc);
    cfg.InterruptRaw=a; cfg.InterruptTranslated=t;
    cfg.PassiveHandling=FALSE; cfg.AutomaticSerialization=FALSE;
    cfg.EvtInterruptEnable=BusEnable; cfg.EvtInterruptDisable=BusDisable;
    WDF_OBJECT_ATTRIBUTES attr;
    WDF_OBJECT_ATTRIBUTES_INIT_CONTEXT_TYPE(&attr,BUS_IRQ_CONTEXT);
    NTSTATUS s=WdfInterruptCreate(device,&cfg,&attr,&r->BusInterrupt);
    if (NT_SUCCESS(s)) {
        BUS_IRQ_CONTEXT *b=BusContext(r->BusInterrupt);
        b->Runtime=r;
        KeInitializeEvent(&b->Completion,SynchronizationEvent,FALSE);
        r->Io.Execute=Execute;
    }
    return s;
}

void N976nBusIrqCancel(N976N_DEMO_RUNTIME *r)
{
    if (!r->BusInterrupt) return;
    BUS_IRQ_CONTEXT *b=BusContext(r->BusInterrupt);
    WdfInterruptAcquireLock(r->BusInterrupt);
    b->Cancelled=TRUE; b->Cleaning=FALSE;
    if (b->InFlight && !b->Transfer.Finished) N976nIrqAbort(&b->Transfer,N976nHsiCancelled);
    WdfInterruptReleaseLock(r->BusInterrupt);
    KeSetEvent(&b->Completion,IO_NO_INCREMENT,FALSE);
}

void N976nBusIrqAllowCleanup(N976N_DEMO_RUNTIME *r)
{
    if (!r->BusInterrupt) return;
    BUS_IRQ_CONTEXT *b=BusContext(r->BusInterrupt);
    WdfInterruptAcquireLock(r->BusInterrupt);
    if (b->Online && !b->InFlight && !r->Quarantined && !r->SurpriseLost) {
        b->Cleaning=TRUE; b->Cancelled=FALSE;
    }
    WdfInterruptReleaseLock(r->BusInterrupt);
}

void N976nBusIrqRelease(N976N_DEMO_RUNTIME *r)
{
    if (!r->BusInterrupt) return;
    /* KMDF owns the prepare-created interrupt. Its callbacks have been
     * disconnected and the caller joined before this reference is dropped. */
    r->Io.Execute=NULL;
    r->BusInterrupt=NULL;
}
