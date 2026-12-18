// SPDX-License-Identifier: MIT
// SPDX-License-Identifier: MIT
// Called after PortD0Entry has finished its normal cleanup. DJRD copies the
// frozen DENT record for this token; no ownership operation is issued here.
static NTSTATUS BindReadBuffer(WDFDEVICE device, ULONG token, const char method[4],
                               void *destination, ULONG bytes)
{
    ACPI_EVAL_INPUT_BUFFER_SIMPLE_INTEGER request = {0};
    union { ACPI_EVAL_OUTPUT_BUFFER aligned; UCHAR bytes[128]; } out = {0};
    WDF_MEMORY_DESCRIPTOR input, output;
    WDF_REQUEST_SEND_OPTIONS options;
    ULONG_PTR transferred = 0;
    ULONG prefix = FIELD_OFFSET(ACPI_EVAL_OUTPUT_BUFFER, Argument) + FIELD_OFFSET(ACPI_METHOD_ARGUMENT, Data);
    request.Signature = ACPI_EVAL_INPUT_BUFFER_SIMPLE_INTEGER_SIGNATURE;
    RtlCopyMemory(request.MethodName, method, 4);
    request.IntegerArgument = token;
    WDF_MEMORY_DESCRIPTOR_INIT_BUFFER(&input, &request, sizeof(request));
    WDF_MEMORY_DESCRIPTOR_INIT_BUFFER(&output, &out, sizeof(out));
    WDF_REQUEST_SEND_OPTIONS_INIT(&options, WDF_REQUEST_SEND_OPTION_TIMEOUT);
    options.Timeout = WDF_REL_TIMEOUT_IN_MS(500);
    NTSTATUS status = WdfIoTargetSendIoctlSynchronously(WdfDeviceGetIoTarget(device), NULL,
        IOCTL_ACPI_EVAL_METHOD, &input, &output, &options, &transferred);
    if (status != STATUS_SUCCESS) return NT_SUCCESS(status) ? STATUS_DEVICE_PROTOCOL_ERROR : status;
    if (transferred != prefix + bytes || out.aligned.Signature != ACPI_EVAL_OUTPUT_BUFFER_SIGNATURE ||
        out.aligned.Length != transferred || out.aligned.Count != 1 ||
        out.aligned.Argument[0].Type != ACPI_METHOD_ARGUMENT_BUFFER || out.aligned.Argument[0].DataLength != bytes)
        return STATUS_DEVICE_PROTOCOL_ERROR;
    RtlCopyMemory(destination,out.aligned.Argument[0].Data,bytes);
    return STATUS_SUCCESS;
}
static NTSTATUS BindReadJournal(WDFDEVICE device, ULONG token, BIND_JOURNAL *journal)
{
    BIND_JOURNAL captured;
    NTSTATUS status=BindReadBuffer(device,token,"DJRD",&captured,sizeof(captured));
    if (!NT_SUCCESS(status)) return status;
    if (captured.Magic != BindJournalMagic || captured.Size != sizeof(captured) || captured.Token != token ||
        captured.Refusal > 9 || (captured.OldOp && captured.OldOp != 2 && captured.OldOp != 3))
        return STATUS_DEVICE_PROTOCOL_ERROR;
    *journal = captured;
    return STATUS_SUCCESS;
}

static NTSTATUS BindReadFirstQuarantine(WDFDEVICE device, ULONG token, FIRST_QUARANTINE *first)
{
    FIRST_QUARANTINE f;
    NTSTATUS status=BindReadBuffer(device,token,"DQJR",&f,sizeof(f));
    if (!NT_SUCCESS(status)) return status;
    if (f.Magic!=FirstQuarantineMagic || f.Size!=sizeof(f) || f.Token!=token ||
        (f.Site>12 && f.Site!=32 && (f.Site<40 || f.Site>45)) ||
        (f.PriorSite && f.PriorSite!=f.Site) || (f.Site && (f.Operation==0 || f.Operation>16)))
        return STATUS_DEVICE_PROTOCOL_ERROR;
    *first=f;
    return STATUS_SUCCESS;
}

static NTSTATUS BindReadControlHistory(WDFDEVICE device, ULONG token, CONTROL_HISTORY *history)
{
    CONTROL_HISTORY h;
    NTSTATUS status=BindReadBuffer(device,token,"DQTR",&h,sizeof(h));
    if (!NT_SUCCESS(status)) return status;
    if (h.Magic!=ControlHistoryMagic || h.Size!=sizeof(h) || h.Token!=token || h.Reserved ||
        (h.Site!=0 && h.Site!=2) || (h.Site==2 && !h.Owner))
        return STATUS_DEVICE_PROTOCOL_ERROR;
    *history=h;
    return STATUS_SUCCESS;
}

static NTSTATUS BindPrepareHardware(WDFDEVICE d,WDFCMRESLIST raw,WDFCMRESLIST translated)
{
    BIND_POWER *r=&PortContext(d)->BindPower;
    ULONGLONG nonce=BindNonce(d);
    if (r->Nonce!=nonce) {
        RtlZeroMemory(r,sizeof(*r));
        r->Magic=BindPowerMagic; r->Version=BindPowerVersion; r->Size=sizeof(*r);
        r->Nonce=nonce;
    }
    BindStep(d,BindPrepare,FALSE,STATUS_PENDING);
    NTSTATUS s=PortPrepare(d,raw,translated);
    BindStep(d,BindPrepare,TRUE,s);
    return s;
}
static NTSTATUS BindD0Entry(WDFDEVICE d,WDF_POWER_DEVICE_STATE previous)
{
    PORT_DEVICE *ctx=PortContext(d);
    BindStep(d,BindEntry,FALSE,STATUS_PENDING);
    NTSTATUS s=PortD0Entry(d,previous);
    if (ctx->BindPower.Nonce && !ctx->BindPower.FirstFailed) {
        ctx->BindPower.LeaseStatus=ctx->Lease.EnterStatus;
        ctx->BindPower.CancelStatus=ctx->Lease.ExitStatus;
        ctx->BindPower.LeaseQuarantined=ctx->Lease.Quarantined;
        ctx->BindPower.Acquired=ctx->Lease.LastAcquired;
        if (ctx->BindPower.EnterCalled && ctx->BindPower.Token) {
            ctx->BindPower.JournalRequested=1;
            ctx->BindPower.JournalStatus=(unsigned)BindReadJournal(d,ctx->BindPower.Token,&ctx->BindPower.Journal);
            ctx->BindPower.FirstRequested=1;
            ctx->BindPower.FirstReadStatus=(unsigned)BindReadFirstQuarantine(d,ctx->BindPower.Token,&ctx->BindPower.First);
            ctx->BindPower.ControlHistoryStatus=(unsigned)BindReadControlHistory(d,ctx->BindPower.Token,&ctx->BindPower.ControlHistory);
        }
        ctx->BindPower.FirmwareStage=gN976nFwBoot.Firmware.Stage;
        ctx->BindPower.FirmwareFailure=gN976nFwProgress.FirstFailure;
    }
    BindStep(d,BindEntry,TRUE,s);
    return s;
}
static NTSTATUS BindPostD0(WDFDEVICE d,WDF_POWER_DEVICE_STATE previous)
{
    BindStep(d,BindPost,FALSE,STATUS_PENDING);
    NTSTATUS s=CtlPostEntry(d,previous);
    if (PortContext(d)->BindPower.Nonce && !PortContext(d)->BindPower.FirstFailed)
        PortContext(d)->BindPower.PostStage=gN976nCtrlHost.Stage;
    BindStep(d,BindPost,TRUE,s);
    return s;
}
