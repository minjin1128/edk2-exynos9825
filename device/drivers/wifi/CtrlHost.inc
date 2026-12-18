// Called at PASSIVE_LEVEL for D0 transitions. Only the fast gate is used by IRQ code.
extern volatile SMMU1_RECEIPT gN976nSmmu1;
volatile CTRL_HOST_RECEIPT gN976nCtrlHost = {0x31484357u,1,sizeof(CTRL_HOST_RECEIPT)};
volatile CTRL1_DMA_RECEIPT gN976nCtrlDma;

static BOOLEAN CtlCall(PVOID object, ULONG token, PORT_METHOD method)
{
    WDFDEVICE device = (WDFDEVICE)object;
    PORT_DEVICE *ctx = PortContext(device);
    ULONG reply = 0;
    return token && ctx->Prepared && !ReadAcquire(&ctx->SurpriseRemoved) &&
        ctx->Lease.Active && ctx->Lease.Cookie == token && !ctx->Lease.Quarantined &&
        Evaluate(device, method, token, &reply) == STATUS_SUCCESS && reply == token;
}

static BOOLEAN CtlPort(PVOID device, ULONG token) { return CtlCall(device,token,PortCtrlCheck); }
static BOOLEAN CtlMasterOff(PVOID device, ULONG token) { return CtlCall(device,token,PortCtrlOff); }
static BOOLEAN CtlSetMaster(PVOID device, ULONG token, BOOLEAN enable)
{
    return CtlCall(device,token,enable ? PortCtrlEnable : PortCtrlDisable);
}

static BOOLEAN CtlFast(PVOID object, ULONG token, enum CTRL_CHECK mode)
{
    PORT_DEVICE *ctx = object;
    if (ReadAcquire(&ctx->SurpriseRemoved) || !ReadAcquire(&ctx->CtrlWindowLive) ||
        token != ctx->Lease.Cookie || ctx->Lease.Quarantined || !ctx->Lease.Active ||
        !ctx->Prepared || ReadAcquire(&gN976nSmmu1.ConnectedMask) != 3)
        return FALSE;
    if (mode == CtrlWindow) return TRUE;
    if (!Ctrl1DmaUsable(&ctx->Dma,token)) return FALSE;
    return mode == CtrlMaster ? ctx->Dma.Report.MasterArmed != 0 :
                                ctx->Dma.Report.MasterAttempted == 0;
}

#include "ClmBinding.inc"

// SPDX-License-Identifier: MIT
#include "OwnerReason.h"
static void SaveOwnerReason(WDFDEVICE device, unsigned caller, unsigned reason,
                            NTSTATUS dma, NTSTATUS transport, NTSTATUS acpi)
{
    PORT_DEVICE *ctx=PortContext(device);
    OWNER_REASON record={0};
    WDFKEY key;
    LARGE_INTEGER utc;
    DECLARE_CONST_UNICODE_STRING(name,L"CtqtOwner416");
    record.Magic=OwnerReasonMagic;
    record.Size=sizeof(record);
    record.Token=ctx->Lease.Cookie;
    record.Caller=caller;
    record.Reason=reason;
    record.DmaStatus=(unsigned)dma;
    record.TransportStatus=(unsigned)transport;
    record.AcpiStatus=(unsigned)acpi;
    record.MasterAttempted=ctx->Dma.Report.MasterAttempted;
    record.MasterOff=ctx->Dma.Report.MasterOff;
    record.BlockConfirmed=ctx->Dma.Report.BlockConfirmed;
    record.Pinned=ctx->Dma.Report.Pinned;
    record.DmaFirstFailure=ctx->Dma.Report.FirstFailure;
    record.HasDrainCheck=ctx->Dma.Ops.DrainComplete!=NULL;
    record.Run=((ULONGLONG)gN976nCtrlHost.RunHigh<<32)|gN976nCtrlHost.RunLow;
    KeQuerySystemTimePrecise(&utc);
    record.Utc100ns=(ULONGLONG)utc.QuadPart;
    if (NT_SUCCESS(WdfDeviceOpenRegistryKey(device,PLUGPLAY_REGKEY_DEVICE,KEY_SET_VALUE,
                                          WDF_NO_OBJECT_ATTRIBUTES,&key))) {
        (void)WdfRegistryAssignValue(key,&name,REG_BINARY,sizeof(record),&record);
        WdfRegistryClose(key);
    }
}

static void CtlQuarantine(WDFDEVICE device, unsigned caller, unsigned reason, NTSTATUS dma, NTSTATUS transport)
{
    PORT_DEVICE *ctx = PortContext(device);
    ULONG ignored;
    // CTQT deliberately returns zero. Firmware retains the generation even if
    // the caller disappears before/while this request arrives.
    NTSTATUS s = Evaluate(device,PortCtrlQuarantine,ctx->Lease.Cookie,&ignored);
    gN976nCtrlHost.FirmwareFence = (ULONG)s;
    ctx->Lease.Quarantined = TRUE;
    SaveOwnerReason(device, caller, reason, dma, transport, s);
    FlPersist(device);
#if defined(_MSC_VER) && defined(_M_ARM64)
    Pulse425Persist(device);
#endif

}

static BOOLEAN CtlDisarmIsr(WDFINTERRUPT irq, WDFCONTEXT arg)
{
    UNREFERENCED_PARAMETER(irq);
    CtrlDisarm(&((PORT_DEVICE *)arg)->Transport);
    return TRUE;
}

static void CtlFinish(WDFDEVICE device, unsigned caller)
{
    PORT_DEVICE *ctx = PortContext(device);
    if (!ctx->CtrlAttempt || ctx->CtrlFinished) return;
    ctx->CtrlFinished = TRUE;
    NTSTATUS transport = STATUS_SUCCESS;
    if (ctx->TransportEntered) {
        WdfInterruptSynchronize(ctx->Irq[SmmuPcieIrq], CtlDisarmIsr, ctx);
        WdfDpcCancel(ctx->CompletionDpc, TRUE);
        transport = CtrlStop(&ctx->Transport);
    }
    NTSTATUS dma = Ctrl1DmaStop(&ctx->Dma, &ctx->Offline);
    WinPortScrubFenced(&ctx->Win,ctx->Dma.Report.Pinned && ctx->Dma.Report.MasterOff &&
                                    ctx->Dma.Report.BlockConfirmed);
    InterlockedExchange(&ctx->CtrlWindowLive,0);
    gN976nCtrlDma = ctx->Dma.Report;
    gN976nCtrlHost.OfflinePinned = ctx->Dma.Report.Pinned;
    gN976nCtrlHost.StopStatus = (ULONG)(transport != STATUS_SUCCESS ? transport : dma);
    unsigned why = 0;
    if (dma != STATUS_SUCCESS) why = CtqtDmaStop;
    else if (transport != STATUS_SUCCESS) why = CtqtTransportStop;
    else if (ctx->Dma.Report.MasterAttempted) why = CtqtMasterAttempted;
    else if (!CtlCall(device,ctx->Lease.Cookie,PortCtrlClose)) why = CtqtClose;
    if (why) CtlQuarantine(device, caller, why, dma, transport);
    RecordLease(&ctx->Lease);
}

NTSTATUS CtlPostEntry(WDFDEVICE device, WDF_POWER_DEVICE_STATE previous)
{
    PORT_DEVICE *ctx = PortContext(device);
    UNREFERENCED_PARAMETER(previous);
    ULONG token = ctx->Lease.Cookie;
    CTRL_HOST_RECEIPT report = {0x31484357u,1,sizeof(CTRL_HOST_RECEIPT),token};
    report.OpenStatus = report.DomainStatus = report.PublishStatus = report.ArmStatus =
        report.CommandStatus = report.StopStatus = (ULONG)STATUS_PENDING;
    report.IrqsConnected = ReadAcquire(&gN976nSmmu1.ConnectedMask);
    if (ctx->CtrlAttempt || !token || report.IrqsConnected != 3 ||
        gN976nSmmu1.Generation != token || !ctx->Offline.Allocation)
        return STATUS_DEVICE_NOT_READY;
    ULONGLONG run = 0;
    NTSTATUS s = BCryptGenRandom(NULL,(PUCHAR)&run,sizeof(run),BCRYPT_USE_SYSTEM_PREFERRED_RNG);
    if (!NT_SUCCESS(s) || !run) return STATUS_UNSUCCESSFUL;
    report.RunLow = (ULONG)run; report.RunHigh = (ULONG)(run>>32);
    FlStart(device,run,token);
#if defined(_MSC_VER) && defined(_M_ARM64)
    Pulse425Arm(device,run,token);
#endif

    CtrlPulseBegin(token,run);
    report.Stage = 1; gN976nCtrlHost = report;
    ctx->CtrlAttempt = TRUE;
    if (!CtlCall(device,token,PortCtrlOpen)) {
        gN976nCtrlHost.OpenStatus = (ULONG)STATUS_DEVICE_NOT_READY;
        FlStop(device,LossPostFail,(unsigned)STATUS_DEVICE_NOT_READY,0);
        CtlQuarantine(device, CtqtPostOpen, CtqtOpen, STATUS_PENDING, STATUS_PENDING);
        return STATUS_DEVICE_NOT_READY;
    }
    InterlockedExchange(&ctx->CtrlWindowLive,1);
    gN976nCtrlHost.OpenStatus = STATUS_SUCCESS;
    CTRL1_DMA_OPS ops = {device,CtlPort,CtlMasterOff,CtlSetMaster,NULL};
    struct RING1_LAYOUT layout = gN976nRingLayout;
    gN976nCtrlHost.Stage = 2;
    s = Ctrl1DmaStart(&ctx->Dma,&ctx->Offline,&layout,token,&ops);
    gN976nCtrlHost.DomainStatus = (ULONG)s;
    if (s == STATUS_SUCCESS) {
        CTRL_RESOURCES resources = {ctx->Tcm,ctx->Bar0,ctx->Elbi,&ctx->Offline,&layout,run,ctx,CtlFast,ctx->Ltssm};
        ctx->TransportEntered = TRUE; gN976nCtrlHost.Stage = 3;
        s = CtrlPrepare(&ctx->Transport,&resources);
        gN976nCtrlHost.PublishStatus = (ULONG)s;
    }
    if (s == STATUS_SUCCESS) {
        gN976nCtrlHost.Stage = 4;
        s = Ctrl1DmaArmMaster(&ctx->Dma);
        gN976nCtrlHost.ArmStatus = (ULONG)s;
    }
    if (s == STATUS_SUCCESS) {
        gN976nCtrlHost.Stage = 5;
        s = CtrlRun(&ctx->Transport);
        gN976nCtrlHost.CommandStatus = (ULONG)s;
        // Preserve GET_VERSION and record the continued exchange separately.
        if (s == STATUS_SUCCESS) s=WinPortStart(&ctx->Win,&ctx->Transport);
    }
    if (s!=STATUS_SUCCESS) FlStop(device,LossPostFail,(unsigned)s,0);
    if (s != STATUS_SUCCESS) { WinPortClose(&ctx->Win); CtlFinish(device, CtqtPostCleanup); }
    gN976nCtrlHost.Stage = 6;
    return s;
}

NTSTATUS CtlPreExit(WDFDEVICE device, WDF_POWER_DEVICE_STATE target)
{
    UNREFERENCED_PARAMETER(target);
    FlStop(device,LossPreExit,(unsigned)target,0);
    WinPortClose(WinPortOwner(device));
    CtlFinish(device, CtqtPreExit);
    return STATUS_SUCCESS;
}

void CtlDpc(WDFDPC dpc)
{
    WDFDEVICE device = (WDFDEVICE)WdfDpcGetParentObject(dpc);
    CtrlDpc(&PortContext(device)->Transport);
}
