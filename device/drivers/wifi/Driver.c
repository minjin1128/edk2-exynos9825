// SPDX-License-Identifier: MIT
#include <ntddk.h>
#include "ResetTrace.h"
#include "RxPath.h"
#include "RxPathCounters.inc"
#include <wdf.h>
#include "WdiBoundary.h"
#include <acpiioct.h>
#include "Lease.h"
#include "BindPower.h"
#include "Evidence.h"
#include <bcrypt.h>
#include "OfflineDomain.h"
#include "SmmuReceipt.h"
#include "Ctrl1Dma.h"
#include "CtrlTransport.h"
#include "CtrlHostReceipt.h"

#include "WinOwner.h"

#include "WinBridge.h"
#include "FirstLoss.inc"
#if defined(_MSC_VER) && defined(_M_ARM64)
void Pulse425Arm(WDFDEVICE,ULONGLONG,unsigned);
void Pulse425Persist(WDFDEVICE);
#endif


#define D0_GSI 285u
typedef struct _PORT_DEVICE {
    PVOID WdfTriageInfoPtr;
    N976N_PORT_LEASE Lease;
    RING1_OFFLINE_DOMAIN Offline;
    WDFINTERRUPT Irq[SmmuIrqCount];
    CTRL1_DMA Dma;
    CTRL_TRANSPORT Transport;
    WIN_OWNER Win;
    WDFDPC CompletionDpc;
    PUCHAR Bar0, Elbi;
    PULONG Ltssm;
    volatile LONG CtrlWindowLive;
    BOOLEAN CtrlAttempt, TransportEntered, CtrlFinished;
    BIND_POWER BindPower;
    BOOLEAN Prepared;
    volatile LONG SurpriseRemoved;
    PUCHAR Tcm;
    ULONGLONG BeginMs;
    BOOLEAN Halted;
} PORT_DEVICE;

WDF_DECLARE_CONTEXT_TYPE_WITH_NAME(PORT_DEVICE, PortContext)
WIN_OWNER *WinPortOwner(WDFDEVICE d) { return &PortContext(d)->Win; }
static KSPIN_LOCK ResetLock;
volatile RESET_JOURNAL gN976nResetJournal;
static void ResetInitJournal(void) { KeInitializeSpinLock(&ResetLock); }
void ResetNote(unsigned step, unsigned port, unsigned transaction, unsigned status)
{
    KIRQL irql;
    KeAcquireSpinLock(&ResetLock,&irql);
    gN976nResetJournal.Sequence++;
    KeMemoryBarrier();
    volatile RESET_EVENT *event=&gN976nResetJournal.Events[gN976nResetJournal.Count % 32];
    event->Step=step;
    event->Port=port;
    event->Transaction=transaction;
    event->Status=status;
    gN976nResetJournal.Count++;
    KeMemoryBarrier();
    gN976nResetJournal.Sequence++;
    KeReleaseSpinLock(&ResetLock,irql);
}

DRIVER_INITIALIZE DriverEntry;
EVT_WDF_DRIVER_DEVICE_ADD PortAdd;
EVT_WDF_DEVICE_PREPARE_HARDWARE PortPrepare;
EVT_WDF_DEVICE_RELEASE_HARDWARE PortReleaseHardware;
EVT_WDF_DEVICE_D0_ENTRY PortD0Entry;
EVT_WDF_DEVICE_D0_EXIT PortD0Exit;
EVT_WDF_DEVICE_SURPRISE_REMOVAL PortSurprise;
EVT_WDF_INTERRUPT_ISR PortIsr;
EVT_WDF_DPC CtlDpc;
EVT_WDF_DEVICE_D0_ENTRY_POST_INTERRUPTS_ENABLED CtlPostEntry;
EVT_WDF_DEVICE_D0_EXIT_PRE_INTERRUPTS_DISABLED CtlPreExit;
EVT_WDF_INTERRUPT_ENABLE PortInterruptEnable;
EVT_WDF_INTERRUPT_DISABLE PortInterruptDisable;
EVT_WDF_OBJECT_CONTEXT_CLEANUP PortCleanup;

volatile N976N_D0_RECEIPT gN976nWlanD0 = {0x31304457u, 1, sizeof(N976N_D0_RECEIPT)};
static PVOID volatile CurrentDevice;
C_ASSERT(sizeof(N976N_D0_RECEIPT) == 33*sizeof(ULONG));

static NTSTATUS
Evaluate(void *context, PORT_METHOD method, ULONG cookie, ULONG *reply)
{
    WDFDEVICE device = (WDFDEVICE)context;
    ACPI_EVAL_INPUT_BUFFER query = {0};
    ACPI_EVAL_INPUT_BUFFER_SIMPLE_INTEGER transition = {0};
    union { ULONGLONG Alignment; UCHAR Bytes[64]; } output = {0};
    PACPI_EVAL_OUTPUT_BUFFER result = (PACPI_EVAL_OUTPUT_BUFFER)output.Bytes;
    WDF_MEMORY_DESCRIPTOR inputDescriptor, outputDescriptor;
    WDF_REQUEST_SEND_OPTIONS options;
    ULONG_PTR transferred = 0;
    NTSTATUS status;
    ULONG size;
    if (InterlockedCompareExchange(&PortContext(device)->SurpriseRemoved,0,0))
        return STATUS_DEVICE_REMOVED;
    if (method == PortGeneration || method == PortModule) {
        query.Signature = ACPI_EVAL_INPUT_BUFFER_SIGNATURE;
        RtlCopyMemory(query.MethodName, method == PortGeneration ? "DGEN" : "MCID", 4);
        WDF_MEMORY_DESCRIPTOR_INIT_BUFFER(&inputDescriptor, &query, sizeof(query));
    } else {
        const char *name;
        if (!cookie)
            return STATUS_INVALID_PARAMETER;
        switch (method) {
        case PortCtrlOpen: name = "CTOP"; break;
        case PortCtrlCheck: name = "CTCK"; break;
        case PortCtrlOff: name = "CTOF"; break;
        case PortCtrlEnable: name = "CTON"; break;
        case PortCtrlDisable: name = "CTDS"; break;
        case PortCtrlClose: name = "CTCL"; break;
        case PortCtrlQuarantine: name = "CTQT"; break;
        case PortSmmuCheck: name = "SGCK"; break;
        case PortFwOpen: name = "FBOP"; break;
        case PortFwCheck: name = "FBCK"; break;
        case PortFwHalt: name = "FBHL"; break;
        case PortFwStart: name = "FBGO"; break;
        case PortFwClose: name = "FBCL"; break;
        case PortEnter: name = "DENT"; break;
        case PortExit: name = "DEXT"; break;
        case PortPowerExit: name = "DQUX"; break;
        default: return STATUS_INVALID_PARAMETER;
        }
        transition.Signature = ACPI_EVAL_INPUT_BUFFER_SIMPLE_INTEGER_SIGNATURE;
        RtlCopyMemory(transition.MethodName, name, 4);
        transition.IntegerArgument = cookie;
        WDF_MEMORY_DESCRIPTOR_INIT_BUFFER(&inputDescriptor, &transition, sizeof(transition));
    }
    WDF_MEMORY_DESCRIPTOR_INIT_BUFFER(&outputDescriptor, &output, sizeof(output));
    WDF_REQUEST_SEND_OPTIONS_INIT(&options, WDF_REQUEST_SEND_OPTION_TIMEOUT);
    options.Timeout = WDF_REL_TIMEOUT_IN_MS(3000);
    status = WdfIoTargetSendIoctlSynchronously(WdfDeviceGetIoTarget(device), NULL,
        IOCTL_ACPI_EVAL_METHOD, &inputDescriptor, &outputDescriptor, &options, &transferred);
    if (status != STATUS_SUCCESS)
        return NT_SUCCESS(status) ? STATUS_DEVICE_PROTOCOL_ERROR : status;
    if (transferred > sizeof(output) ||
        transferred < FIELD_OFFSET(ACPI_EVAL_OUTPUT_BUFFER, Argument) + FIELD_OFFSET(ACPI_METHOD_ARGUMENT, Data) ||
        result->Signature != ACPI_EVAL_OUTPUT_BUFFER_SIGNATURE || result->Length != transferred ||
        result->Count != 1 || result->Argument[0].Type != ACPI_METHOD_ARGUMENT_INTEGER)
        return STATUS_DEVICE_PROTOCOL_ERROR;
    size = result->Argument[0].DataLength;
    if ((size != sizeof(ULONG) && size != sizeof(ULONGLONG)) ||
        FIELD_OFFSET(ACPI_EVAL_OUTPUT_BUFFER, Argument) + FIELD_OFFSET(ACPI_METHOD_ARGUMENT, Data) + size != transferred)
        return STATUS_DEVICE_PROTOCOL_ERROR;
    if (size == sizeof(ULONGLONG)) {
        ULONG high;
        RtlCopyMemory(&high, &result->Argument[0].Data[sizeof(ULONG)], sizeof(high));
        if (high != 0) return STATUS_DEVICE_PROTOCOL_ERROR;
    }
    RtlCopyMemory(reply, result->Argument[0].Data, sizeof(*reply));
    return STATUS_SUCCESS;
}

#include "PowerTrace.inc"
#include "PowerLease.inc"
#include "BootAdapter.inc"

static void
RecordLease(const N976N_PORT_LEASE *lease)
{
    gN976nWlanD0.LastAttempt = lease->LastAttempt;
    gN976nWlanD0.ActiveCookie = lease->Active ? lease->Cookie : 0;
    gN976nWlanD0.UnresolvedCookie = lease->Quarantined ? lease->Cookie : 0;
    gN976nWlanD0.LastAcquired = lease->LastAcquired;
    gN976nWlanD0.LastReleased = lease->LastReleased;
    gN976nWlanD0.LastFenced = lease->LastFenced;
    gN976nWlanD0.EnterCalls = lease->EnterCalls;
    gN976nWlanD0.ExitCalls = lease->ExitCalls;
    gN976nWlanD0.EnterStatus = (ULONG)lease->EnterStatus;
    gN976nWlanD0.ExitStatus = (ULONG)lease->ExitStatus;
    gN976nWlanD0.Quarantined = lease->Quarantined;
}

#include "CtrlHost.inc"
void WinPortFence(WDFDEVICE d) { CtlFinish(d, CtqtPortFence); }
#include "SmmuResources.inc"

NTSTATUS PortD0Entry(WDFDEVICE device, WDF_POWER_DEVICE_STATE previous)
{
    PORT_DEVICE *ctx = PortContext(device);
    NTSTATUS s;
    if (ctx->CtrlAttempt) return STATUS_DEVICE_NOT_READY;
    gN976nSmmu1.Generation = 0;
    gN976nSmmu1.GateStatus = (ULONG)STATUS_PENDING;
    gN976nSmmu1.GateReply = 0;
    gN976nWlanD0.PrevState = (ULONG)previous;
    FW_BOOT_REPORT pending={0};
    FW_BOOT_PROGRESS progress={0};
    gN976nRingLayout=(struct RING1_LAYOUT){0};
    gN976nOfflineDomainStatus=STATUS_PENDING;
    gN976nFwBoot=pending;
    gN976nFwProgress=progress;
    gN976nWlanD0.D0EntryCount++;
    s = ctx->Prepared && !ctx->SurpriseRemoved ? PortAcquire(&ctx->Lease, BindEvaluate, device) :
        STATUS_INVALID_DEVICE_STATE;
    if (NT_SUCCESS(s)) {
        s = BootOnce(device);
        if (s == STATUS_SUCCESS) SmmuCheckEpoch(device);
    }
    RecordLease(&ctx->Lease);
    gN976nWlanD0.LastD0Status = (ULONG)s;
    return s;
}

NTSTATUS PortD0Exit(WDFDEVICE device, WDF_POWER_DEVICE_STATE target)
{
    PORT_DEVICE *ctx = PortContext(device);
    NTSTATUS s;
    gN976nWlanD0.TargetState = (ULONG)target;
    FlStop(device,LossD0Exit,(unsigned)target,0);
    WdiLifeBoundary(device,LifeD0Exit);
    gN976nWlanD0.D0ExitCount++;
    WinPortClose(&ctx->Win);
    CtlFinish(device, CtqtD0Exit);
    gN976nSmmu1.ExitCandidate = ctx->Lease.Cookie;
    gN976nSmmu1.Generation = 0;
    if (ctx->Lease.Quarantined && ctx->Dma.Report.Pinned &&
        ctx->Dma.Report.MasterOff && ctx->Dma.Report.BlockConfirmed) s = STATUS_SUCCESS;
    else s = PortRelease(&ctx->Lease, Evaluate, device, PortPowerExit);
    gN976nSmmu1.ExitStatus = (ULONG)s;
    gN976nSmmu1.LastReleased = ctx->Lease.LastReleased;
    RecordLease(&ctx->Lease);
    gN976nWlanD0.LastD0Status = (ULONG)s;
    WdiLifeBoundaryResult(device,LifeD0Returned,s);
    return s;
}

NTSTATUS PortReleaseHardware(WDFDEVICE device, WDFCMRESLIST translated)
{
    PORT_DEVICE *ctx = PortContext(device);
    NTSTATUS s;
    UNREFERENCED_PARAMETER(translated);
    FlStop(device,LossRelease,0,0);
    WdiLifeBoundary(device,LifeRelease);
    gN976nWlanD0.ReleaseHardwareCount++;
    WinPortClose(&ctx->Win);
    CtlFinish(device, CtqtRelease);
    FlPersist(device);
#if defined(_MSC_VER) && defined(_M_ARM64)
    Pulse425Persist(device);
#endif

    Ctrl1DmaRelease(&ctx->Dma,&ctx->Offline);
    if (ctx->Bar0) { MmUnmapIoSpace(ctx->Bar0,0x10000); ctx->Bar0=NULL; }
    ReleaseLtssm(ctx);
    if (ctx->Elbi) { MmUnmapIoSpace(ctx->Elbi,0x10); ctx->Elbi=NULL; }
    gN976nSmmu1.Generation = 0;
    ULONG exiting = ctx->Lease.Cookie;
    if (ctx->Lease.Quarantined && ctx->Dma.Report.Pinned &&
        ctx->Dma.Report.MasterOff && ctx->Dma.Report.BlockConfirmed) s = STATUS_SUCCESS;
    else s = PortRelease(&ctx->Lease, Evaluate, device, PortExit);
    if (exiting) {
        gN976nSmmu1.ExitCandidate = exiting;
        gN976nSmmu1.ExitStatus = (ULONG)s;
        gN976nSmmu1.LastReleased = ctx->Lease.LastReleased;
    }
    gN976nSmmu1.ResourceMask = 0;
    ctx->Irq[SmmuPcieIrq] = NULL;
    ctx->Irq[SmmuFaultIrq] = NULL;
    RecordLease(&ctx->Lease);
    if (ctx->Tcm) { MmUnmapIoSpace(ctx->Tcm,0x400000); ctx->Tcm=NULL; }
    ctx->Prepared = FALSE;
    WdiLifeBoundaryResult(device,LifeReleaseReturned,s);
    return s;
}

void PortSurprise(WDFDEVICE device)
{
    FlStop(device,LossSurprise,0,0);
    WdiLifeBoundary(device,LifeSurprise);
    ResetLifecycle(ResetSurprise);
    InterlockedExchange(&PortContext(device)->SurpriseRemoved,TRUE);
    WinPortCloseGate(WinPortOwner(device));
    Ctrl1DmaSurprise(&PortContext(device)->Dma);
    InterlockedIncrement((volatile LONG *)&gN976nCtrlHost.Surprise);
    gN976nWlanD0.SurpriseCount++;
}

#include "SmmuInterrupts.inc"

void PortCleanup(WDFOBJECT object)
{
    InterlockedCompareExchangePointer(&CurrentDevice, NULL, object);
}

#include "PowerCallbacks.inc"

NTSTATUS PortAdd(WDFDRIVER driver, PWDFDEVICE_INIT init)
{
    WDFDEVICE device;
    WDF_PNPPOWER_EVENT_CALLBACKS pnp;
    WDF_OBJECT_ATTRIBUTES attrs;
    NTSTATUS s;
    UNREFERENCED_PARAMETER(driver);
    WDF_PNPPOWER_EVENT_CALLBACKS_INIT(&pnp);
    pnp.EvtDevicePrepareHardware = BindPrepareHardware;
    pnp.EvtDeviceReleaseHardware = PortReleaseHardware;
    pnp.EvtDeviceD0Entry = BindD0Entry;
    pnp.EvtDeviceD0EntryPostInterruptsEnabled = BindPostD0;
    pnp.EvtDeviceD0ExitPreInterruptsDisabled = CtlPreExit;
    pnp.EvtDeviceD0Exit = PortD0Exit;
    pnp.EvtDeviceSurpriseRemoval = PortSurprise;
    WdfDeviceInitSetPnpPowerEventCallbacks(init, &pnp);
    WDF_OBJECT_ATTRIBUTES_INIT_CONTEXT_TYPE(&attrs, PORT_DEVICE);
    attrs.EvtCleanupCallback = PortCleanup;
    s = N976nWinBeforeCreate(init);
    if (!NT_SUCCESS(s)) return s;
    s = WdfDeviceCreate(&init, &attrs, &device);
    if (!NT_SUCCESS(s)) return s;
    PortContext(device)->WdfTriageInfoPtr = WdfGetTriageInfo();
    WinPortInit(WinPortOwner(device),device);
    if (InterlockedCompareExchangePointer(&CurrentDevice, device, NULL) != NULL)
        return STATUS_DEVICE_BUSY;
    s = WinExitInit(WinPortOwner(device));
    if (!NT_SUCCESS(s)) return s;
    WDF_DPC_CONFIG dpc;
    WDF_OBJECT_ATTRIBUTES dpcAttrs;
    WDF_DPC_CONFIG_INIT(&dpc,CtlDpc);
    dpc.AutomaticSerialization = FALSE;
    WDF_OBJECT_ATTRIBUTES_INIT(&dpcAttrs);
    dpcAttrs.ParentObject = device;
    s = WdfDpcCreate(&dpc,&dpcAttrs,&PortContext(device)->CompletionDpc);
    return NT_SUCCESS(s) ? N976nWinAfterCreate(device) : s;
}

NTSTATUS DriverEntry(PDRIVER_OBJECT driver, PUNICODE_STRING path)
{
    WDF_DRIVER_CONFIG conf;
    KeInitializeSpinLock(&RxPathLock);
    KeInitializeSpinLock(&FlLock);
    ResetInitJournal();
    WDF_DRIVER_CONFIG_INIT(&conf, PortAdd);
    return WdfDriverCreate(driver, path, WDF_NO_OBJECT_ATTRIBUTES, &conf, WDF_NO_HANDLE);
}
