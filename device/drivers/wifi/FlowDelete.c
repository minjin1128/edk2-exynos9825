// SPDX-License-Identifier: MIT
#include "FlowDelete.h"

static enum TX_OUTCOME Lost(struct WIN_FLOW_DELETE *d)
{
    d->Fenced=1;
    return TxLost;
}
static int Owned(struct WIN_FLOW_DELETE *d,struct TX_STA *s,RADIO_U64 now)
{
    return d && s && !d->Fenced && s->Run && s->Association && s->State==TxOpen &&
        s->Port.Owns(s->Port.Context,s->Run,s->Association)==1 && now>=d->Start &&
        now-d->Start<MSG1_DEADLINE_MS;
}
enum TX_OUTCOME WinFlowDeleteStart(struct WIN_FLOW_DELETE *d,struct TX_STA *s,RADIO_U64 now)
{
    if (!d || !s || d->Posted || d->HaveReply) return TxBadArgument;
    if (!Owned(d,s,now)) return Lost(d);
    struct TX_POSITION pos={0};
    int rc=s->Port.Peek(s->Port.Context,s->Run,1,&pos);
    if (rc==0) return TxWouldBlock;
    if (rc!=1 || pos.Sequence==(RADIO_U64)-1 || pos.Slot!=pos.Sequence%64 ||
        pos.Epoch!=(pos.Sequence+1)%253u || pos.Phase!=(pos.Sequence/64%2?0:0x80))
        return Lost(d);
    RADIO_U8 msg[40]={0};
    msg[0]=5;msg[2]=pos.Phase;msg[3]=pos.Epoch;msg[8]=TxStaFlowId;
    d->Irq=pos.Irq;d->End=pos.Sequence+1;
    d->Posted=1;
    if (s->Port.Publish(s->Port.Context,s->Run,1,&pos,msg,sizeof(msg))!=1) return Lost(d);
    return TxPending;
}
enum TX_OUTCOME WinFlowDeleteReply(struct WIN_FLOW_DELETE *d,struct TX_STA *s,
                                  const struct RX_RECEIPT *r,const RADIO_U8 *m,RADIO_U64 now)
{
    if (!d || !s || !m || !r) return TxBadArgument;
    if (!Owned(d,s,now) || !d->Posted || d->HaveReply || r->Ring!=2 ||
        r->Slot>=64 || r->ExpectedEpoch>=253 || r->IrqSerial<=d->Irq ||
        s->Port.Source(s->Port.Context,s->Run,r)!=1) return Lost(d);
    RADIO_U32 sum=0;
    for (unsigned i=0;i<24;i++) sum^=(RADIO_U32)m[i]<<(8*(i%4));
    if (sum || m[3]!=r->ExpectedEpoch) return TxPending;
    // KOR12 sends request_id 0 and uses cmplt.flow_ring_id. read_idx
    // belongs to negotiated fast-delete; we drain each posted TX normally.
    if (m[0]!=6 || m[1] || m[8] || m[9] || m[10]!=TxStaFlowId || m[11] ||
        s->Port.Commit(s->Port.Context,s->Run,r)!=1) return Lost(d);
    d->HaveReply=1;
    return TxAccepted; // slot retired; H2D retirement remains separate
}
enum TX_OUTCOME WinFlowDeleteProgress(struct WIN_FLOW_DELETE *d,struct TX_STA *s,RADIO_U64 now)
{
    if (!d || !s) return TxBadArgument;
    if (!Owned(d,s,now)) return Lost(d);
    if (!d->HaveReply) return TxPending;
    int consumed=s->Port.Consumed(s->Port.Context,s->Run,1,d->End);
    return consumed==1 ? TxAccepted : consumed==0 ? TxPending : Lost(d);
}
