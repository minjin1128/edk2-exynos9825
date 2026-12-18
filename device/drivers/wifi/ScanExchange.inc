static int ObservedFailure(CONTROL_STEP *r, RADIO_SESSION *s, enum RADIO_RING_FAILURE why)
{
    r->Outcome=(ULONG)why;
    return RadioRingFail(s,why);
}

static int ObservedExchange(void *context, RADIO_U64 run, RADIO_U32 command,
                         const RADIO_U8 *input, RADIO_U16 inBytes, RADIO_U8 *output,
                         RADIO_U16 outCapacity, RADIO_U16 *copied, RADIO_I32 *fwStatus, CONTROL_STEP *obs)
{
    RADIO_SESSION *s = context;
    CTRL_TRANSPORT *t = s->Transport;
    if (!copied || !fwStatus || (inBytes && !input) || (outCapacity && !output)) return 0;
    *copied = 0;
    *fwStatus = 0;
    if (!RadioRingOwns(s,run) || !StillFirmware(t) || s->Cursor.Run != run || s->Cursor.Fault)
        return ObservedFailure(obs,s,RadioRingOwnership);
    if (s->Completed >= 65534u || t->LimitProducer || t->Layout.Ring[0].Depth != 64 ||
        t->Layout.Ring[2].Depth != 64 || t->Layout.Ring[0].ItemBytes != 40 ||
        t->Layout.Ring[2].ItemBytes != 24) return ObservedFailure(obs,s,RadioRingGeometry);
    const ULONGLONG start = NowMs();
    obs->Phase=ObsSpace;
    FlControl(run,command,obs->Site,obs->Phase,0,0,~0u);
    struct RX_POST_POSITION position;
    LONG serial0 = 0;
    int space;
    do {
        if (ScanPumpObserved(s,obs) == ScanBad ||
            (s->ServiceOther && s->ServiceOther(s->RxContext,run) != 1))
            return ObservedFailure(obs,s,RadioRingReceipt);
        USHORT hp, hc;
        serial0 = ReadAcquire(&t->Serial);
        if (serial0 < 0 || !ChReadIndex(t,t->Layout.Ring[0].Producer,&hp) ||
            !ChReadIndex(t,t->Layout.Ring[0].Consumer,&hc)) return ObservedFailure(obs,s,RadioRingOwnership);
        space = ScanPosition(&s->Cursor,hp,hc,2,(ULONG)serial0,&position);
        if (space == ScanBad) return ObservedFailure(obs,s,RadioRingIndex);
        if (space == ScanWait) {
            ULONGLONG now = NowMs();
            if (now < start || now - start >= MSG1_DEADLINE_MS)
                return ObservedFailure(obs,s,RadioRingMarkerTimeout);
            LARGE_INTEGER interval;
            interval.QuadPart = -10000;
            (void)KeWaitForSingleObject(&t->Work,Executive,KernelMode,FALSE,&interval);
        }
    } while (space == ScanWait);
    obs->Phase=ObsPublish;
    FlControl(run,command,obs->Site,obs->Phase,0,0,~0u);
    obs->SubmitIrq=(ULONG)serial0;
    struct MSG1_BINDING b = t->Channel.Tx.Binding;
    b.FirstSlot = position.Slot;
    b.FirstPhase = position.Phase;
    b.SubmitEpoch = position.Epoch;
    b.IrqAtStart = (ULONG)serial0;
    b.TransactionId = (MSG1_U16)(s->Completed + 1u);
    b.PostedBufferId = 0x10000u + b.TransactionId;
    struct RCTL_TX tx = {command,b.PostedBufferId,b.TransactionId,inBytes,outCapacity};
    MSG1_U8 post[MSG1_SUBMIT_BYTES], request[MSG1_SUBMIT_BYTES];
    if (!RingCtlEncode(&tx,&b,post,request)) return 0;
    PUCHAR scratch = outCapacity ? ExAllocatePool2(POOL_FLAG_PAGED,outCapacity,'wRcN') : NULL;
    if (outCapacity && !scratch) return ObservedFailure(obs,s,RadioRingAllocation);

    enum RADIO_RING_FAILURE failure = RadioRingPublication;
    obs->Transaction=tx.Transaction;
    gN976nRadioControl.Attempted++;
    gN976nRadioControl.Command = command;
    gN976nRadioControl.Transaction = tx.Transaction;
    gN976nRadioControl.ResponseId = tx.ResponseId;
    gN976nRadioControl.AckSerial = gN976nRadioControl.ResultSerial = 0;
    if (ScanBeginIoctl(&s->Cursor,&tx,(ULONG)serial0) != ScanOk ||
        !RadioInitPayload(t,input,inBytes) || !RadioPutSlot(t,position.Slot,post) ||
        !RadioPutSlot(t,RadioAdvance(position.Slot,1),request) || !ChBarrier(t) ||
        !Set16(t,t->Layout.Ring[0].Producer,RadioAdvance(position.Slot,2),CtrlMaster) ||
        !ChBarrier(t) || !ChDoorbell(t) || ScanPublished(&s->Cursor,&position,2) != ScanOk)
        goto cleanup;
    obs->Phase=ObsWaitAck;
    FlControl(run,command,obs->Site,obs->Phase,0,0,~0u);
    for (;;) {
        ULONGLONG now = NowMs();
        if (now < start || now - start >= MSG1_DEADLINE_MS) {
            failure = RadioRingMarkerTimeout; break;
        }
        if (!RadioRingOwns(s,run)) { failure = RadioRingOwnership; break; }
        if (ScanPumpObserved(s,obs) == ScanBad ||
            (s->ServiceOther && s->ServiceOther(s->RxContext,run) != 1)) {
            failure = RadioRingReceipt; break;
        }
        if (ScanIoctlRetired(&s->Cursor)) {
            USHORT bytes = s->Cursor.Bytes, take = bytes < outCapacity ? bytes : outCapacity;
            if (bytes > (inBytes > outCapacity ? inBytes : outCapacity) || !ChBarrier(t) ||
                !RadioRetirePayload(t,input,inBytes,scratch,take,bytes) ||
                ScanRetireIoctl(&s->Cursor) != ScanOk) {
                failure = RadioRingGuard; break;
            }
            if (take) RtlCopyMemory(output,scratch,take);
            *copied = take;
            *fwStatus = s->Cursor.Status;
            gN976nRadioControl.ReceivedBytes = bytes;
            gN976nRadioControl.FirmwareStatus = (ULONG)*fwStatus;
            ++s->Completed;
            ++gN976nRadioControl.Retired;
            failure = RadioRingOk;
            break;
        }
        LARGE_INTEGER interval;
        interval.QuadPart = -10000;
        (void)KeWaitForSingleObject(&t->Work,Executive,KernelMode,FALSE,&interval);
    }
cleanup:
    if (scratch) ExFreePoolWithTag(scratch,'wRcN');
    return failure == RadioRingOk ? 1 : ObservedFailure(obs,s,failure);
}
// Site and generation come from the calling worker. A missing association
// is encoded as zero, never inferred from the last connection.
static int ExchangeAt(void *context, RADIO_U64 run, RADIO_U32 command,
                      const RADIO_U8 *input, RADIO_U16 inBytes, RADIO_U8 *output,
                      RADIO_U16 outCapacity, RADIO_U16 *copied, RADIO_I32 *fwStatus,
                      ULONG site, RADIO_U64 assoc)
{
    RADIO_SESSION *s=context;
    CONTROL_STEP r={0};
    r.RunLo=(ULONG)run; r.RunHi=(ULONG)(run>>32);
    r.Token=s->Transport->Layout.Token;
    r.AssocLo=(ULONG)assoc; r.AssocHi=(ULONG)(assoc>>32);
    r.Command=command; r.Site=site; r.Phase=ObsValidate;
    FlControl(run,command,site,r.Phase,0,0,~0u);
    // 9 denotes local argument/encoder rejection before submission.
    r.Outcome=9;
    ULONGLONG start=NowMs();
    int ok=ObservedExchange(context,run,command,input,inBytes,output,outCapacity,copied,fwStatus,&r);
    ULONGLONG end=NowMs();
    r.Elapsed=(end>=start && end-start<0xffffffffu) ? (ULONG)(end-start) : 0xffffffffu;
    r.EndSerial=(ULONG)ReadAcquire(&s->Transport->Serial);
    r.Consumed=(ULONG)(s->Cursor.Dgot%64u);
    if (ok) { r.Phase=ObsComplete; r.Outcome=RadioRingOk; }
    FlControl(run,command,site,r.Phase,1,r.Outcome,ok && fwStatus ? (unsigned)*fwStatus : ~0u);
    ObserveReturn(&r);
    return ok;
}

static int RadioExchange(void *context, RADIO_U64 run, RADIO_U32 command,
                         const RADIO_U8 *input, RADIO_U16 inBytes, RADIO_U8 *output,
                         RADIO_U16 outCapacity, RADIO_U16 *copied, RADIO_I32 *fwStatus)
{
    return ExchangeAt(context,run,command,input,inBytes,output,outCapacity,copied,fwStatus,ObsRadio,0);
}
#define ScanExchange RadioExchange
