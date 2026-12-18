// SPDX-License-Identifier: MIT
// The port worker owns this record. Only ring metadata at host-planned IOVAs
// is observed. Never follow an address in a wire descriptor or read a payload.
static int RxDiagRead(CTRL_TRANSPORT *t, unsigned ring, unsigned slot, unsigned bytes,
                      ULONG *words)
{
    if ((ring != 1 || bytes != 32u) && (ring != 4 || bytes != 40u)) return 0;
    if (slot>=512 || t->Layout.Ring[ring].Depth!=512 ||
        t->Layout.Ring[ring].ItemBytes!=bytes || !ChBarrier(t)) return 0;
    ULONG base=t->R.Domain->Plan.Control.RingIova[ring]+slot*bytes;
    for (unsigned i=0;i<bytes/4;++i) {
        PULONG p=(PULONG)PayloadAt(t,base+i*4,4);
        if (!p) return 0;
        words[i]=READ_REGISTER_ULONG(p);
    }
    return ChBarrier(t);
}
static void RxDiagPosts(WIN_LIVE *x, RX_EVIDENCE *ev)
{
    RX_LIVE *rx=&x->Rx;
    struct RX_POOL *pool=&rx->Pool;
    unsigned count=pool->InitialBatch.Committed;
    ev->Target=count;
    // The prime starts with producer and consumer both zero. Once replenished,
    // an original descriptor can be retired, so its initial ID is ambiguous.
    if (!count || count>RxDataMax || count!=pool->DataTarget ||
        rx->Rput!=count || pool->DataCompletions) return;
    for (unsigned i=0; i<count; ++i) {
        ULONG w[8];
        RX_POST_READBACK item={0};
        const struct RX_BUFFER *b=&pool->Data[i];
        if (!RxDiagRead(rx->Session.Transport,1,i,32,w)) return;
        item.Id=w[1]; item.Iova=w[6]; item.Bytes=w[2]>>16;
        if (b->Id!=item.Id || b->Owner!=RxPosted) item.Diff|=RxPostIdDiff;
        if (w[7] || item.Iova!=b->Iova) item.Diff|=RxPostAddressDiff;
        if (item.Bytes!=b->PostedBytes) item.Diff|=RxPostLengthDiff;
        if (w[0]!=(0x00800011u | (((i+1u)%253u)<<24)) ||
            (w[2]&0xffffu) || w[3] || w[4] || w[5]) item.Diff|=RxPostHeaderDiff;
        if (!i) ev->FirstPost=item;
        if (i==count-1) ev->LastPost=item;
        if (!item.Diff) ++ev->Matched;
        ++ev->Checked;
    }
    ev->PostValid=1;
}
static void RxDiagSample(WIN_OWNER *o, WIN_LIVE *x, RADIO_U64 run, RADIO_U64 assoc,
                         enum RX_TRACE_POINT point, const RX_TRACE_SAMPLE *pos)
{
    RX_LIVE *rx=&x->Rx;
    RX_EVIDENCE *ev=&x->Evidence;
    if (point==RxTraceBegin) {
        RtlZeroMemory(ev,sizeof(*ev));
        ev->Run=run; ev->Assoc=assoc;
        x->EvidenceStartCursor=rx->Dgot;
        RtlZeroMemory(&rx->Pump,sizeof(rx->Pump));
        rx->PumpRun=0;
    }
    if (ev->Run==run && ev->Assoc==assoc && rx->PumpRun==run) {
        ev->Pump=rx->Pump;
        if (point==RxTraceEnd) rx->PumpRun=0;
    }
    if (ev->Run!=run || ev->Assoc!=assoc || !rx->Configured ||
        ReadAcquire(&o->Closing) || !RadioRingOwns(&rx->Session,run)) return;
    if (point==RxTracePoll && (pos->Millis>12000 ||
        (ev->Latest.Present && pos->Millis-ev->Latest.Millis<500))) return;
    CTRL_TRANSPORT *t=rx->Session.Transport;
    if (!TableIntact(t)) return;
    if (point==RxTraceBegin) { rx->Pump.Started100ns=KeQueryInterruptTime(); rx->PumpRun=run; RxDiagPosts(x,ev); }

    // Watch the original next consumer slot only until normal processing has
    // retired it. Read twice across barriers to reject a torn device update.
    if (rx->Dgot!=x->EvidenceStartCursor) { ev->AfterRetired=1; return; }
    ULONG first[10], next[10];
    RX_SLOT_OBSERVATION s={0};
    s.Slot=(unsigned)(rx->Dgot%512u);
    s.ExpectedEpoch=(unsigned)((rx->Dgot+1u)%253u);
    if (!RxDiagRead(t,4,s.Slot,40,first) || !RxDiagRead(t,4,s.Slot,40,next) ||
        ReadAcquire(&o->Closing) || !RadioRingOwns(&rx->Session,run)) return;
    if (!RtlEqualMemory(first,next,sizeof(first))) { ++ev->Unstable; return; }
    ULONG parity=0;
    for (unsigned i=0;i<10;++i) { parity^=first[i]; if (first[i]) s.Nonzero=1; }
    s.Present=1; s.Millis=pos->Millis; s.Type=first[0]&255u; s.Epoch=first[0]>>24;
    s.XorValid=parity==0; s.Status=first[2]&0xffffu; s.Length=first[3]>>16;
    s.PositionMask=pos->Valid; s.Producer=pos->Ring4ChipWrite;
    s.Covered=pos->Covered; s.Consumer=pos->Ring4HostRead;
    for (unsigned i=0;i<rx->Pool.DataTarget;i++) {
        const struct RX_BUFFER *b=&rx->Pool.Data[i];
        if (b->Owner==RxPosted && b->Id==first[1]) { s.Id=b->Id; s.KnownPostedId=1; break; }
    }
    if (point==RxTraceBegin) {
        ev->Before=s;
        RtlCopyMemory(x->EvidenceInitial,first,sizeof(first));
    } else if (ev->Before.Present && !RtlEqualMemory(x->EvidenceInitial,first,sizeof(first))) {
        if (!ev->Changed) ev->FirstChange=s;
        ev->Changed=1;
    }
    ev->Latest=s; ++ev->Samples;
}
