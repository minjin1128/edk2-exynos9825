// SPDX-License-Identifier: MIT
// Observation only. KMDF can dispatch a shared interrupt raised by another
// device. No status register is read or acknowledged by this candidate.
BOOLEAN PortIsr(WDFINTERRUPT irq, ULONG message)
{
    PORT_DEVICE *ctx = PortContext(WdfInterruptGetDevice(irq));
    UNREFERENCED_PARAMETER(message);
    if (irq == ctx->Irq[SmmuPcieIrq]) {
        InterlockedIncrement(&gN976nSmmu1.PcieCallbacks);
        if (ReadAcquire(&ctx->CtrlWindowLive) && CtrlIsr(&ctx->Transport)) {
            WdfDpcEnqueue(ctx->CompletionDpc);
            return TRUE;
        }
        InterlockedIncrement(&gN976nWlanD0.IsrUnclaimed);
    } else if (irq == ctx->Irq[SmmuFaultIrq]) {
        InterlockedIncrement(&gN976nSmmu1.FaultCallbacks);
        if (ReadAcquire(&ctx->CtrlWindowLive) && Ctrl1DmaFaultIsr(&ctx->Dma)) return TRUE;
    }
    return FALSE;
}

NTSTATUS PortInterruptEnable(WDFINTERRUPT irq, WDFDEVICE device)
{
    PORT_DEVICE *ctx = PortContext(device);
    if (!ctx->Prepared || !ctx->Lease.Active || ctx->Lease.Quarantined ||
        ReadAcquire(&ctx->SurpriseRemoved))
        return STATUS_INVALID_DEVICE_STATE;
    if (irq == ctx->Irq[SmmuPcieIrq]) {
        InterlockedOr(&gN976nSmmu1.ConnectedMask, 1);
        ++gN976nWlanD0.IrqEnableCount;
        gN976nWlanD0.Connected = 1;
    } else if (irq == ctx->Irq[SmmuFaultIrq]) {
        InterlockedOr(&gN976nSmmu1.ConnectedMask, 2);
    } else return STATUS_INVALID_PARAMETER;
    return STATUS_SUCCESS;
}

NTSTATUS PortInterruptDisable(WDFINTERRUPT irq, WDFDEVICE device)
{
    PORT_DEVICE *ctx = PortContext(device);
    if (irq == ctx->Irq[SmmuPcieIrq]) {
        InterlockedAnd(&gN976nSmmu1.ConnectedMask, ~1L);
        ++gN976nWlanD0.IrqDisableCount;
        gN976nWlanD0.Connected = 0;
    } else if (irq == ctx->Irq[SmmuFaultIrq]) {
        InterlockedAnd(&gN976nSmmu1.ConnectedMask, ~2L);
    } else return STATUS_INVALID_PARAMETER;
    return STATUS_SUCCESS;
}
