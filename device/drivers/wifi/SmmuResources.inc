// SPDX-License-Identifier: MIT
// Each mapping uses its own memory range assigned to this ACPI child.
// GSI roles come from bus-relative descriptors, not processor vectors or MessageID.
volatile SMMU1_RECEIPT gN976nSmmu1 = {0x31554d53u, 1, sizeof(SMMU1_RECEIPT)};

typedef struct {
    ULONG Mask;
    PHYSICAL_ADDRESS Tcm, Bar0, Elbi, Ltssm;
    PCM_PARTIAL_RESOURCE_DESCRIPTOR Smmu;
    PCM_PARTIAL_RESOURCE_DESCRIPTOR RawIrq[SmmuIrqCount];
    PCM_PARTIAL_RESOURCE_DESCRIPTOR CpuIrq[SmmuIrqCount];
} SMMU1_RESOURCES;

enum { SmmuLtssm = 64, LtssmAddress = 0x13ed0074, LtssmBytes = sizeof(ULONG) };

static void ReleaseLtssm(PORT_DEVICE *ctx)
{
    ctx->Transport.R.Ltssm = NULL;
    if (ctx->Ltssm) {
        MmUnmapIoSpace(ctx->Ltssm, LtssmBytes);
        ctx->Ltssm = NULL;
    }
}

static NTSTATUS SmmuCollect(WDFCMRESLIST raw, WDFCMRESLIST translated, SMMU1_RESOURCES *out)
{
    if (!raw || !translated || WdfCmResourceListGetCount(raw) != 7 ||
        WdfCmResourceListGetCount(translated) != 7)
        return STATUS_DEVICE_CONFIGURATION_ERROR;
    for (ULONG i = 0; i < 7; ++i) {
        PCM_PARTIAL_RESOURCE_DESCRIPTOR a = WdfCmResourceListGetDescriptor(raw, i);
        PCM_PARTIAL_RESOURCE_DESCRIPTOR b = WdfCmResourceListGetDescriptor(translated, i);
        ULONG bit;
        if (!a || !b || a->Type != b->Type || a->ShareDisposition != b->ShareDisposition)
            return STATUS_DEVICE_CONFIGURATION_ERROR;
        if (a->Type == CmResourceTypeMemory) {
            BOOLEAN ltssm = a->u.Memory.Start.QuadPart == LtssmAddress;
            USHORT access = ltssm ? CM_RESOURCE_MEMORY_READ_ONLY : CM_RESOURCE_MEMORY_READ_WRITE;
            if (a->ShareDisposition != CmResourceShareDeviceExclusive ||
                a->Flags != access || a->Flags != b->Flags ||
                a->u.Memory.Start.QuadPart != b->u.Memory.Start.QuadPart ||
                a->u.Memory.Length != b->u.Memory.Length)
                return STATUS_DEVICE_CONFIGURATION_ERROR;
            if (a->u.Memory.Start.QuadPart == 0x14400000 && a->u.Memory.Length == 0x10000)
                { bit = SmmuBar0; out->Bar0 = b->u.Memory.Start; }
            else if (a->u.Memory.Start.QuadPart == 0x14000000 && a->u.Memory.Length == 0x400000) {
                bit = SmmuBar2;
                out->Tcm = b->u.Memory.Start;
            } else if (a->u.Memory.Start.QuadPart == 0x13c20000 && a->u.Memory.Length == 0x9000)
                { bit = SmmuRegisters; out->Smmu = b; }
            else if (a->u.Memory.Start.QuadPart == 0x13ed0000 && a->u.Memory.Length == 0x10)
                { bit = 32; out->Elbi = b->u.Memory.Start; }
            else if (ltssm && a->u.Memory.Length == LtssmBytes) {
                bit = SmmuLtssm;
                out->Ltssm = b->u.Memory.Start;
            } else return STATUS_DEVICE_CONFIGURATION_ERROR;
        } else if (a->Type == CmResourceTypeInterrupt) {
            ULONG role;
            USHORT expected;
            const USHORT selection = CM_RESOURCE_INTERRUPT_LATCHED |
                                     CM_RESOURCE_INTERRUPT_MESSAGE |
                                     CM_RESOURCE_INTERRUPT_SECONDARY_INTERRUPT;
            if (a->u.Interrupt.Vector == 285 && a->ShareDisposition == CmResourceShareShared) {
                role = SmmuPcieIrq;
                expected = CM_RESOURCE_INTERRUPT_LEVEL_SENSITIVE;
                bit = SmmuPcieLine;
            } else if (a->u.Interrupt.Vector == 295 &&
                       a->ShareDisposition == CmResourceShareDeviceExclusive) {
                role = SmmuFaultIrq;
                expected = CM_RESOURCE_INTERRUPT_LATCHED;
                bit = SmmuFaultLine;
            } else return STATUS_DEVICE_CONFIGURATION_ERROR;
            if ((a->Flags & selection) != expected || (b->Flags & selection) != expected ||
                !b->u.Interrupt.Vector || !b->u.Interrupt.Level ||
                b->u.Interrupt.Level > HIGH_LEVEL || !b->u.Interrupt.Affinity)
                return STATUS_DEVICE_CONFIGURATION_ERROR;
            out->RawIrq[role] = a;
            out->CpuIrq[role] = b;
        } else return STATUS_DEVICE_CONFIGURATION_ERROR;
        if (out->Mask & bit) return STATUS_DEVICE_CONFIGURATION_ERROR;
        out->Mask |= bit;
    }
    return out->Mask == (SmmuBar0 | SmmuBar2 | SmmuRegisters | SmmuPcieLine | SmmuFaultLine | 32 | SmmuLtssm)
        ? STATUS_SUCCESS : STATUS_DEVICE_CONFIGURATION_ERROR;
}

static NTSTATUS SmmuCreateIrqs(WDFDEVICE device, const SMMU1_RESOURCES *r)
{
    PORT_DEVICE *ctx = PortContext(device);
    for (ULONG role = 0; role < SmmuIrqCount; ++role) {
        WDF_INTERRUPT_CONFIG irq;
        WDF_INTERRUPT_CONFIG_INIT(&irq, PortIsr, NULL);
        irq.InterruptRaw = r->RawIrq[role];
        irq.InterruptTranslated = r->CpuIrq[role];
        // PrepareHardware inherits sharing from the validated PnP descriptors.
        irq.AutomaticSerialization = FALSE;
        irq.EvtInterruptEnable = PortInterruptEnable;
        irq.EvtInterruptDisable = PortInterruptDisable;
        NTSTATUS s = WdfInterruptCreate(device, &irq, WDF_NO_OBJECT_ATTRIBUTES, &ctx->Irq[role]);
        if (!NT_SUCCESS(s)) return s;
    }
    return STATUS_SUCCESS;
}

NTSTATUS PortPrepare(WDFDEVICE device, WDFCMRESLIST raw, WDFCMRESLIST translated)
{
    PORT_DEVICE *ctx = PortContext(device);
    SMMU1_RESOURCES resources = {0};
    gN976nWlanD0.PrepareCount++;
    NTSTATUS s = ctx->Prepared || ctx->Lease.Cookie || ctx->Lease.Quarantined || ctx->SurpriseRemoved ?
        STATUS_INVALID_DEVICE_STATE : SmmuCollect(raw, translated, &resources);
    if (NT_SUCCESS(s)) {
        ctx->Tcm = MmMapIoSpaceEx(resources.Tcm, 0x400000, PAGE_READWRITE | PAGE_NOCACHE);
        ctx->Bar0 = MmMapIoSpaceEx(resources.Bar0,0x10000,PAGE_READWRITE|PAGE_NOCACHE);
        ctx->Elbi = MmMapIoSpaceEx(resources.Elbi,0x10,PAGE_READWRITE|PAGE_NOCACHE);
        ctx->Ltssm = MmMapIoSpaceEx(resources.Ltssm, LtssmBytes, PAGE_READONLY | PAGE_NOCACHE);
        if (!ctx->Tcm || !ctx->Bar0 || !ctx->Elbi || !ctx->Ltssm) s = STATUS_INSUFFICIENT_RESOURCES;
        else {
            s = Ctrl1DmaMap(&ctx->Dma,resources.Smmu,(KIRQL)resources.CpuIrq[SmmuFaultIrq]->u.Interrupt.Level);
            if (s == STATUS_SUCCESS) s = SmmuCreateIrqs(device, &resources);
            if (!NT_SUCCESS(s)) {
                MmUnmapIoSpace(ctx->Tcm, 0x400000);
                ctx->Tcm = NULL;
            }
        }
    }
    if (!NT_SUCCESS(s) && !ctx->Prepared) {
        ReleaseLtssm(ctx);
        Ctrl1DmaRelease(&ctx->Dma,&ctx->Offline);
        if (ctx->Bar0) { MmUnmapIoSpace(ctx->Bar0,0x10000); ctx->Bar0=NULL; }
        if (ctx->Elbi) { MmUnmapIoSpace(ctx->Elbi,0x10); ctx->Elbi=NULL; }
        if (ctx->Tcm) { MmUnmapIoSpace(ctx->Tcm,0x400000); ctx->Tcm=NULL; }
    }
    if (NT_SUCCESS(s)) {
        PCM_PARTIAL_RESOURCE_DESCRIPTOR p = resources.CpuIrq[SmmuPcieIrq];
        PCM_PARTIAL_RESOURCE_DESCRIPTOR f = resources.CpuIrq[SmmuFaultIrq];
        gN976nSmmu1.SysMmuPhysical = 0x13c20000;
        gN976nSmmu1.SysMmuBytes = 0x9000;
        gN976nSmmu1.PcieGsi = resources.RawIrq[SmmuPcieIrq]->u.Interrupt.Vector;
        gN976nSmmu1.PcieVector = p->u.Interrupt.Vector;
        gN976nSmmu1.PcieDirql = p->u.Interrupt.Level;
        gN976nSmmu1.FaultGsi = resources.RawIrq[SmmuFaultIrq]->u.Interrupt.Vector;
        gN976nSmmu1.FaultVector = f->u.Interrupt.Vector;
        gN976nSmmu1.FaultDirql = f->u.Interrupt.Level;
        gN976nWlanD0.Gsi = D0_GSI;
        gN976nWlanD0.Vector = p->u.Interrupt.Vector;
        gN976nWlanD0.Dirql = p->u.Interrupt.Level;
#if defined(NT_PROCESSOR_GROUPS)
        gN976nWlanD0.Group = p->u.Interrupt.Group;
#endif
        gN976nWlanD0.AffinityLow = (ULONG)p->u.Interrupt.Affinity;
        gN976nWlanD0.AffinityHigh = (ULONG)((ULONGLONG)p->u.Interrupt.Affinity >> 32);
        gN976nSmmu1.ResourceMask = resources.Mask;
        ctx->Prepared = TRUE;
    }
    gN976nWlanD0.LastPrepareStatus = (ULONG)s;
    return s;
}

// The firmware window is closed when called. SGCK observes the current token
// and clock/port conditions; it neither opens a window nor transfers DMA.
static void SmmuCheckEpoch(WDFDEVICE device)
{
    PORT_DEVICE *ctx = PortContext(device);
    ULONG reply = 0;
    ULONG token = ctx->Lease.Cookie;
    NTSTATUS s = STATUS_DEVICE_NOT_READY;
    if (ctx->Prepared && ctx->Lease.Active && !ctx->Lease.Quarantined && token &&
        !ReadAcquire(&ctx->SurpriseRemoved) &&
        gN976nFwBoot.Token == token && gN976nFwBoot.BootStatus == STATUS_SUCCESS &&
        gN976nFwBoot.CloseStatus == STATUS_SUCCESS && gN976nFwBoot.Firmware.Stage == FwReady &&
        gN976nRingLayout.Token == token && gN976nRingLayout.Status == Ring1Ready &&
        gN976nOfflineDomainStatus == STATUS_SUCCESS && ctx->Offline.Allocation) {
        ++gN976nSmmu1.GateCalls;
        s = Evaluate(device, PortSmmuCheck, token, &reply);
        if (NT_SUCCESS(s) && (reply != token || ReadAcquire(&ctx->SurpriseRemoved)))
            s = STATUS_DEVICE_NOT_READY;
    }
    gN976nSmmu1.GateReply = reply;
    gN976nSmmu1.GateStatus = (ULONG)s;
    if (NT_SUCCESS(s)) gN976nSmmu1.Generation = token;
}
