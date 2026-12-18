// SPDX-License-Identifier: MIT
#include "TxSta.h"
#if defined(_MSC_VER) && defined(_M_ARM64)
void Pulse425Fence(unsigned,unsigned,unsigned);
#endif


enum { FlowRequest=3, FlowReply=4, TxPost=15, TxStatus=16 };
static RADIO_U16 get16(const RADIO_U8 *p) { return (RADIO_U16)(p[0] | ((RADIO_U16)p[1]<<8)); }
static RADIO_U32 get32(const RADIO_U8 *p) { return get16(p) | ((RADIO_U32)get16(p+2)<<16); }
static void put16(RADIO_U8 *p,RADIO_U16 v) { p[0]=(RADIO_U8)v;p[1]=(RADIO_U8)(v>>8); }
static void put32(RADIO_U8 *p,RADIO_U32 v) { put16(p,(RADIO_U16)v);put16(p+2,(RADIO_U16)(v>>16)); }

static enum TX_OUTCOME fence(struct TX_STA *s,enum TX_REASON why)
{
    if (s && s->State!=TxFenced) {s->State=TxFenced;s->Reason=why;}
    return TxLost;
}
static int owned(const struct TX_STA *s)
{
    return s && s->Run && s->Association && s->Port.Owns(s->Port.Context,s->Run,s->Association)==1;
}
static int live(struct TX_STA *s,RADIO_U64 now)
{
#if defined(_MSC_VER) && defined(_M_ARM64)
    if (!owned(s)) {(Pulse425Fence(21u,TxOwnership,s?(unsigned)s->State:0),fence(s,TxOwnership));return 0;}
#else
    if (!owned(s)) {fence(s,TxOwnership);return 0;}
#endif
    if (now<s->LastMs || (s->State!=TxOpen && now-s->StartMs>=MSG1_DEADLINE_MS)) {
#if defined(_MSC_VER) && defined(_M_ARM64)
        (Pulse425Fence(23u,TxExpired,s?(unsigned)s->State:0),fence(s,TxExpired));return 0;
#else
        fence(s,TxExpired);return 0;
#endif
    }
    s->LastMs=now;return 1;
}
static int individual(const RADIO_U8 *a)
{
    unsigned any=0;
    if (!a || (a[0]&1)) return 0;
    for (unsigned i=0;i<6;i++) any|=a[i];
    return any!=0;
}
static int position(const struct TX_POSITION *p,unsigned depth)
{
    return p->Sequence<((RADIO_U64)-1)-1 && p->Slot==p->Sequence%depth &&
           p->Phase==((p->Sequence/depth)%2u ? 0u:0x80u) &&
           ((depth==64 && p->Epoch==(p->Sequence+1)%253u) || depth==TxStaDepth);
}

enum TX_OUTCOME TxStaOpen(struct TX_STA *s,const struct TX_PORT *p,RADIO_U64 run,
    RADIO_U64 association,RADIO_U32 flowIova,RADIO_U32 payloadIova,
    const RADIO_U8 mac[6], const RADIO_U8 peer[6],RADIO_U64 now)
{
    if (!s || s->Run || s->State!=TxCold || !p || !run || !association ||
        !flowIova || (flowIova&4095u) || !payloadIova || (payloadIova&4095u) ||
        (RADIO_U64)flowIova+(TxStaRingPages+1u)*MSG1_SMMU_PAGE!=payloadIova ||
        (RADIO_U64)payloadIova+2u*MSG1_SMMU_PAGE>((RADIO_U64)1<<32) ||
        !individual(mac) || !individual(peer) || !p->Owns || !p->PrepareFlow || !p->Peek ||
        !p->Publish || !p->WritePayload || !p->Source || !p->Commit || !p->Consumed || !p->Retire)
        return TxBadArgument;
#if defined(_MSC_VER) && defined(_M_ARM64)
    if (p->Owns(p->Context,run,association)!=1) return (Pulse425Fence(52u,TxOwnership,s?(unsigned)s->State:0),fence(s,TxOwnership));
#else
    if (p->Owns(p->Context,run,association)!=1) return fence(s,TxOwnership);
#endif
    struct TX_POSITION pos={0};
    int ready=p->Peek(p->Context,run,1,&pos);
    if (!ready) return TxWouldBlock;
#if defined(_MSC_VER) && defined(_M_ARM64)
    if (ready!=1 || !position(&pos,64)) return (Pulse425Fence(56u,TxOwnership,s?(unsigned)s->State:0),fence(s,TxOwnership));
#else
    if (ready!=1 || !position(&pos,64)) return fence(s,TxOwnership);
#endif
    s->Run=run;s->Association=association;s->Port=*p;s->FlowIova=flowIova;s->PayloadIova=payloadIova;
    if (!owned(s) || p->PrepareFlow(p->Context,run,flowIova,payloadIova)!=1)
#if defined(_MSC_VER) && defined(_M_ARM64)
        return (Pulse425Fence(59u,TxOwnership,s?(unsigned)s->State:0),fence(s,TxOwnership));
#else
        return fence(s,TxOwnership);
#endif
    RADIO_U8 m[40]={0};
    m[0]=FlowRequest;m[2]=pos.Phase;m[3]=pos.Epoch;
    for (unsigned i=0;i<6;i++) {m[8+i]=peer[i];m[14+i]=mac[i];}
    put16(m+22,TxStaFlowId);put16(m+28,TxStaDepth);put16(m+30,TxStaItem);put32(m+32,flowIova);
    s->Creating=1;s->State=TxCreating;s->StartMs=s->LastMs=now;
    s->IrqAtPost=pos.Irq;s->H2dEnd=pos.Sequence+1;
    if (!owned(s) || p->Publish(p->Context,run,1,&pos,m,sizeof(m))!=1)
#if defined(_MSC_VER) && defined(_M_ARM64)
        return (Pulse425Fence(67u,TxAmbiguous,s?(unsigned)s->State:0),fence(s,TxAmbiguous));
#else
        return fence(s,TxAmbiguous);
#endif
    return TxPending;
}

enum TX_OUTCOME TxStaPost(struct TX_STA *s,const RADIO_U8 *frame,RADIO_U16 bytes,RADIO_U64 now)
{
    if (!s || s->State!=TxOpen || !frame || bytes<=14 || bytes-14>TxStaPayload) return TxBadArgument;
    if (!live(s,now)) return TxLost;
#if defined(_MSC_VER) && defined(_M_ARM64)
    if (s->Serial>=0x0fffffffu) return (Pulse425Fence(75u,TxInvalid,s?(unsigned)s->State:0),fence(s,TxInvalid));
#else
    if (s->Serial>=0x0fffffffu) return fence(s,TxInvalid);
#endif
    struct TX_POSITION pos={0};
    int ready=s->Port.Peek(s->Port.Context,s->Run,0,&pos);
    if (!ready) return TxWouldBlock;
#if defined(_MSC_VER) && defined(_M_ARM64)
    if (ready!=1 || !position(&pos,TxStaDepth)) return (Pulse425Fence(79u,TxOwnership,s?(unsigned)s->State:0),fence(s,TxOwnership));
#else
    if (ready!=1 || !position(&pos,TxStaDepth)) return fence(s,TxOwnership);
#endif
    s->PacketId=0x60000000u|++s->Serial;
    s->PayloadBytes=(RADIO_U16)(bytes-14);
    if (s->Port.WritePayload(s->Port.Context,s->Run,frame+14,s->PayloadBytes)!=1)
#if defined(_MSC_VER) && defined(_M_ARM64)
        return (Pulse425Fence(83u,TxOwnership,s?(unsigned)s->State:0),fence(s,TxOwnership));
#else
        return fence(s,TxOwnership);
#endif
    RADIO_U8 m[TxStaItem]={0};
    // KOR12 data TX assigns phase. It does not assign the H2D control epoch.
    m[0]=TxPost;m[2]=pos.Phase;put32(m+4,s->PacketId);
    for (unsigned i=0;i<14;i++) m[8+i]=frame[i];
    m[22]=1;m[23]=1;put32(m+32,s->PayloadIova);put16(m+42,s->PayloadBytes);
    s->Creating=0;s->HaveStatus=0;s->State=TxInFlight;s->StartMs=s->LastMs=now;
    s->IrqAtPost=pos.Irq;s->H2dEnd=pos.Sequence+1;
    if (!owned(s) || s->Port.Publish(s->Port.Context,s->Run,0,&pos,m,sizeof(m))!=1)
#if defined(_MSC_VER) && defined(_M_ARM64)
        return (Pulse425Fence(92u,TxAmbiguous,s?(unsigned)s->State:0),fence(s,TxAmbiguous));
#else
        return fence(s,TxAmbiguous);
#endif
    return TxPending;
}

enum TX_OUTCOME TxStaReceive(struct TX_STA *s,const struct RX_RECEIPT *r,
                              const RADIO_U8 *m,RADIO_U16 len,RADIO_U64 now)
{
    if (!s || !r || !m || !len) return TxLost;
    if (m[0]!=TxStatus && m[0]!=FlowReply) return TxNotMine;
    if (s->State==TxFenced) return TxLost;
    if (!live(s,now)) return TxLost;
    if (len!=24 || r->ExpectedEpoch>=253 || r->Ring!=(m[0]==FlowReply?2:3) ||
        r->Slot>=(r->Ring==2?64:1024) || !r->IrqSerial ||
        s->Port.Source(s->Port.Context,s->Run,r)!=1)
#if defined(_MSC_VER) && defined(_M_ARM64)
        return (Pulse425Fence(106u,TxOwnership,s?(unsigned)s->State:0),fence(s,TxOwnership));
#else
        return fence(s,TxOwnership);
#endif
    RADIO_U32 xorValue=0;
    for (unsigned i=0;i<24;i+=4) xorValue^=get32(m+i);
    if (m[3]!=r->ExpectedEpoch || xorValue) return TxPending;
    if (r->IrqSerial<=s->IrqAtPost || s->HaveStatus || m[1] || get16(m+10)!=TxStaFlowId ||
        (m[0]==FlowReply ? s->State!=TxCreating :
                           (s->State!=TxInFlight || get32(m+4)!=s->PacketId)))
#if defined(_MSC_VER) && defined(_M_ARM64)
        return (Pulse425Fence(113u,TxWrongReceipt,s?(unsigned)s->State:0),fence(s,TxWrongReceipt));
#else
        return fence(s,TxWrongReceipt);
#endif
    RADIO_U16 common=get16(m+8);
    s->FirmwareStatus=common<0x8000u?(RADIO_I32)common:(RADIO_I32)common-65536;
    // Offset 14 belongs to a negotiated union. Keep its numeric value opaque
    // and predicate success on the matched common firmware status.
    s->LastWlanStatus=m[0]==TxStatus?get16(m+14):0;
#if defined(_MSC_VER) && defined(_M_ARM64)
    if (!owned(s) || s->Port.Commit(s->Port.Context,s->Run,r)!=1) return (Pulse425Fence(119u,TxAmbiguous,s?(unsigned)s->State:0),fence(s,TxAmbiguous));
#else
    if (!owned(s) || s->Port.Commit(s->Port.Context,s->Run,r)!=1) return fence(s,TxAmbiguous);
#endif
    s->HaveStatus=1;s->State=TxRetiring;
    return TxStaProgress(s,now);
}

enum TX_OUTCOME TxStaProgress(struct TX_STA *s,RADIO_U64 now)
{
    if (!s || (s->State!=TxCreating && s->State!=TxInFlight && s->State!=TxRetiring)) return TxLost;
    if (!live(s,now)) return TxLost;
    if (!s->HaveStatus) return TxPending;
    int consumed=s->Port.Consumed(s->Port.Context,s->Run,s->Creating,s->H2dEnd);
    if (consumed==0) return TxPending;
    if (consumed!=1 || !owned(s) || (!s->Creating &&
#if defined(_MSC_VER) && defined(_M_ARM64)
        s->Port.Retire(s->Port.Context,s->Run,s->PayloadBytes)!=1)) return (Pulse425Fence(132u,TxOwnership,s?(unsigned)s->State:0),fence(s,TxOwnership));
#else
        s->Port.Retire(s->Port.Context,s->Run,s->PayloadBytes)!=1)) return fence(s,TxOwnership);
#endif
    s->State=s->Creating && s->FirmwareStatus!=0 ? TxRejected:TxOpen;
    if (!s->Creating) {++s->Completed;s->PayloadBytes=0;}
    s->HaveStatus=0;
    return s->FirmwareStatus ? TxFirmwareRejected:TxAccepted;
}

void TxStaCancel(struct TX_STA *s)
{
#if defined(_MSC_VER) && defined(_M_ARM64)
    if (s && s->Run && s->State!=TxFenced) (void)(Pulse425Fence(141u,TxStopped,s?(unsigned)s->State:0),fence(s,TxStopped));
#else
    if (s && s->Run && s->State!=TxFenced) (void)fence(s,TxStopped);
#endif
}
