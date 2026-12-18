// Shared control submit/complete physical rings. Called only by the PASSIVE
// owner responsible for the RADIO_SESSION (including deferred credit repost).
int ScanCtlPeek(void *context, RADIO_U64 run, RADIO_U8 ring, struct RX_POST_POSITION *pos)
{
    RADIO_SESSION *s = context;
    CTRL_TRANSPORT *t = s->Transport;
    USHORT hp, hc;
    if (ring != 0 || !RadioRingOwns(s,run) || !ChReadIndex(t,t->Layout.Ring[0].Producer,&hp) ||
        !ChReadIndex(t,t->Layout.Ring[0].Consumer,&hc)) return -1;
    return ScanPosition(&s->Cursor,hp,hc,1,(ULONG)ReadAcquire(&t->Serial),pos);
}

int ScanCtlPublish(void *context, RADIO_U64 run, RADIO_U8 ring,
                          const struct RX_POST_POSITION *pos, const RADIO_U8 *item, RADIO_U16 bytes)
{
    RADIO_SESSION *s = context;
    CTRL_TRANSPORT *t = s->Transport;
    struct RX_POST_POSITION actual;
    if (!pos || !item || bytes != MSG1_SUBMIT_BYTES || item[0] != 0x0d ||
        ScanCtlPeek(s,run,ring,&actual) != 1 || actual.Slot != pos->Slot ||
        actual.Epoch != pos->Epoch || actual.Phase != pos->Phase ||
        item[2] != actual.Phase || item[3] != actual.Epoch) return 0;
    return RadioPutSlot(t,pos->Slot,item) && ChBarrier(t) &&
        Set16(t,t->Layout.Ring[0].Producer,RadioAdvance(pos->Slot,1),CtrlMaster) &&
        ChBarrier(t) && ChDoorbell(t) && ScanPublished(&s->Cursor,pos,1) == ScanOk;
}

int ScanCtlSource(void *context, RADIO_U64 run, const struct RX_RECEIPT *r)
{
    RADIO_SESSION *s = context;
    USHORT current;
    return r && r->Ring == 2 && RadioRingOwns(s,run) && !s->Cursor.Fault &&
        r->IrqSerial == s->Cursor.Irq && s->Cursor.Dgot < s->Cursor.Dvisible &&
        r->Slot == s->Cursor.Dgot % 64u && r->ExpectedEpoch == (s->Cursor.Dgot + 1u) % 253u &&
        ChReadIndex(s->Transport,s->Transport->Layout.Ring[2].Consumer,&current) && current == r->Slot;
}

int ScanCtlCommit(void *context, RADIO_U64 run, const struct RX_RECEIPT *r)
{
    RADIO_SESSION *s = context;
    CTRL_TRANSPORT *t = s->Transport;
    return ScanCtlSource(s,run,r) && ChBarrier(t) &&
        Set16(t,t->Layout.Ring[2].Consumer,RadioAdvance(r->Slot,1),CtrlMaster);
}

static int ScanGet(void *context, RADIO_U64 run, RADIO_U16 slot, RADIO_U8 out[24])
{
    RADIO_SESSION *s = context;
    return RadioRingOwns(s,run) && slot == s->Cursor.Dgot % 64u &&
        ChBarrier(s->Transport) && RadioGetSlot(s->Transport,slot,out);
}

static int ScanIoctlCommit(void *context, RADIO_U64 run, RADIO_U16 slot)
{
    RADIO_SESSION *s = context;
    struct RX_RECEIPT r = {s->Cursor.Irq,slot,2,(RADIO_U8)((s->Cursor.Dgot + 1u) % 253u)};
    int ok = ScanCtlCommit(s,run,&r);
    if (ok) {
        if (s->Cursor.HaveAck) gN976nRadioControl.ResultSerial = (ULONG)r.IrqSerial;
        else gN976nRadioControl.AckSerial = (ULONG)r.IrqSerial;
    }
    return ok;
}

static int WinFrameRoom(void *,RADIO_U64,int);

static int ScanPumpObserved(RADIO_SESSION *s, CONTROL_STEP *obs)
{
    CTRL_TRANSPORT *t = s->Transport;
    USHORT hp, hc, dp, dc;
    struct RX_POST_POSITION unused;
    struct SCAN_SLOTS io = {s,RadioRingOwns,ScanGet,ScanIoctlCommit,s->FlowContext,s->FlowReceive};
    if (!RadioRingOwns(s,t->R.Run)) return ScanBad;
    ULONGLONG stamp = (ULONGLONG)InterlockedCompareExchange64(&t->IrqWatermark,0,0);
    if (!RadioReadIndices(t,&hp,&hc,&dp,&dc)) return ScanBad;
    ObserveIndices(obs,stamp,hp,hc,dp,dc);
    if (ScanPosition(&s->Cursor,hp,hc,0,(ULONG)(stamp >> 32),&unused) != ScanOk ||
        ScanIrqWindow(&s->Cursor,stamp >> 32,(USHORT)stamp,dp,dc) == ScanBad) return ScanBad;
    int result=ScanServiceWithRoom(&s->Cursor,&io,s->Rx,s->EventScratch,WinFrameRoom);
    ObserveAdvance(obs,&s->Cursor);
    return result;
}

static int ScanPumpControl(RADIO_SESSION *s)
{
    return ScanPumpObserved(s,NULL);
}
