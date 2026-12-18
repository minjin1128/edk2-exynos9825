// SPDX-License-Identifier: MIT
// Included after RxTransport.inc in the future network stage. No scan callback
// constructs this object. A station owner supplies a verified association and
// serializes these calls at PASSIVE_LEVEL with RX/scan, teardown, and sends.
#include "TxSta.h"
#include "FlowDelete.h"
typedef struct {
    struct TX_STA Sta;
    enum TX_OUTCOME LastOutcome;
    RADIO_SESSION *Session;
    void *Station;
    int (*Associated)(void *, RADIO_U64, RADIO_U64);
    RADIO_U64 Link, FlowPut, FlowGot, TxGot, TxVisible, TxIrq;
    ULONG Fp,Fc;
    struct WIN_FLOW_DELETE Delete;
    BOOLEAN Closing, Reopen;
    USHORT OldWr;
    // Native send owner retains a stable linear frame until an explicit TxAccepted,
    // TxFirmwareRejected, or fenced completion. Never exposed in diagnostic receipts.
    const UCHAR *Frame;
    USHORT FrameBytes;
} TX_LIVE;

static int TxOwned(void *v,RADIO_U64 run,RADIO_U64 association)
{
    TX_LIVE *x=v;
    return x && x->Session && KeGetCurrentIrql()==PASSIVE_LEVEL && x->Associated &&
        !x->Session->Terminal && !x->Session->Cursor.Fault && association==x->Link &&
        RadioRingOwns(x->Session,run) &&
        (x->Closing || x->Associated(x->Station,run,association)==1);
}

static int TxPreparePrivate(void *v,RADIO_U64 run,RADIO_U32 flow,RADIO_U32 data)
{
    TX_LIVE *x=v;
    CTRL_TRANSPORT *t=x->Session->Transport;
    ULONG counts;
    USHORT w,r;
    if (!TxOwned(x,run,x->Link) || flow!=t->R.Domain->Plan.FlowIova ||
        data!=t->R.Domain->Plan.PayloadIova || !StillFirmware(t) || !TableIntact(t) ||
        !Chip32(t,t->Layout.RingInfo+0x34,&counts) || !(counts&0xffffu) ||
        (counts>>16)<=TxStaFlowId || !t->Layout.IndexStride) return 0;
    // Ring1Discover bounded both full TCM index tables against this firmware's
    // actual submission count. Revalidate the live pointer tables/generation.
    x->Fp=t->Layout.Ring[0].Producer + TxStaFlowId*t->Layout.IndexStride;
    x->Fc=t->Layout.Ring[0].Consumer + TxStaFlowId*t->Layout.IndexStride;
    if (!RxIndex(t,x->Fp,TxStaDepth,&w) || !RxIndex(t,x->Fc,TxStaDepth,&r) ||
        (x->Reopen ? (w!=x->OldWr || (r!=0 && r!=x->OldWr)) : (w || r)))
        return 0;
    for (ULONG page=0;page<TxStaRingPages;page++) {
        if (!TxOwned(x,run,x->Link)) return 0;
        PULONG p=(PULONG)PayloadAt(t,flow+page*PAGE_SIZE,PAGE_SIZE);
        if (!p) return 0;
        for (ULONG i=0;i<PAGE_SIZE/4;i++) WRITE_REGISTER_ULONG(p+i,0);
    }
    return ChBarrier(t) && Set16(t,x->Fp,0,CtrlMaster);
}

static int TxPeekRing(void *v,RADIO_U64 run,int control,struct TX_POSITION *pos)
{
    TX_LIVE *x=v;
    CTRL_TRANSPORT *t=x->Session->Transport;
    if (!TxOwned(x,run,x->Link)) return -1;
    if (control) {
        struct RX_POST_POSITION p;
        int rc=ScanCtlPeek(x->Session,run,0,&p);
        if (rc==1) *pos=(struct TX_POSITION){x->Session->Cursor.Hput,p.IrqSerial,p.Slot,p.Phase,p.Epoch};
        return rc;
    }
    USHORT hp,hc;
    if (!RxIndex(t,x->Fp,TxStaDepth,&hp) || !RxIndex(t,x->Fc,TxStaDepth,&hc) ||
        hp!=x->FlowPut%TxStaDepth || x->FlowGot>x->FlowPut || x->FlowPut-x->FlowGot>=TxStaDepth ||
        x->FlowPut>(RADIO_U64)-1-TxStaDepth) return -1;
    unsigned n=(unsigned)((hc+TxStaDepth-x->FlowGot%TxStaDepth)%TxStaDepth);
    if (n>x->FlowPut-x->FlowGot) return -1;
    x->FlowGot+=n;
    if (x->FlowPut-x->FlowGot+1>=TxStaDepth) return 0;
    *pos=(struct TX_POSITION){x->FlowPut,(ULONG)ReadAcquire(&t->Serial),hp,
        (UCHAR)((x->FlowPut/TxStaDepth)%2?0:0x80),0};
    return 1;
}

static int TxPayloadIo(TX_LIVE *x,const UCHAR *src,USHORT n,int retire)
{
    CTRL_TRANSPORT *t=x->Session->Transport;
    PULONG buf=(PULONG)PayloadAt(t,t->R.Domain->Plan.PayloadIova,PAGE_SIZE);
    if (!buf || !src || !n || n>TxStaPayload || !x->Frame || x->Frame+14!=src ||
        x->FrameBytes!=n+14 || !TableIntact(t)) return 0;
    for (ULONG i=0;i<PAGE_SIZE;i+=4) {
        ULONG word=0xa5a5a5a5u;
        if (i<n) {
            ULONG size=n-i;
            RtlCopyMemory(&word,src+i,size<4?size:4);
        }
        if (retire) {
            if (READ_REGISTER_ULONG(buf+i/4)!=word) return 0;
            WRITE_REGISTER_ULONG(buf+i/4,0);
        } else WRITE_REGISTER_ULONG(buf+i/4,word);
    }
    return ChBarrier(t) && TxOwned(x,t->R.Run,x->Link);
}
static int TxWriteBuffer(void *v,RADIO_U64 run,const UCHAR *src,USHORT n)
{
    TX_LIVE *x=v;
    return TxOwned(x,run,x->Link) && TxPayloadIo(x,src,n,0);
}

static int TxFlowSlot(TX_LIVE *x,USHORT slot,const UCHAR *m,int retire)
{
    CTRL_TRANSPORT *t=x->Session->Transport;
    if (slot>=TxStaDepth || !TxOwned(x,t->R.Run,x->Link)) return 0;
    ULONG base=t->R.Domain->Plan.FlowIova+slot*TxStaItem;
    // 48-byte work items can span adjacent pages. Translate every dword.
    for (ULONG k=0;k<TxStaItem;k+=4) {
        PULONG p=(PULONG)PayloadAt(t,base+k,4);
        ULONG word;
        if (!p) return 0;
        RtlCopyMemory(&word,m+k,4);
        if (retire) {
            if (READ_REGISTER_ULONG(p)!=word) return 0;
            WRITE_REGISTER_ULONG(p,0);
        } else WRITE_REGISTER_ULONG(p,word);
    }
    return ChBarrier(t);
}

static int TxPublishRing(void *v,RADIO_U64 run,int ctrl,const struct TX_POSITION *p,
                         const UCHAR *item,USHORT bytes)
{
    TX_LIVE *x=v;
    CTRL_TRANSPORT *t=x->Session->Transport;
    struct TX_POSITION current;
    if (!item || TxPeekRing(x,run,ctrl,&current)!=1 || current.Sequence!=p->Sequence ||
        current.Phase!=p->Phase || current.Slot!=p->Slot || current.Epoch!=p->Epoch) return 0;
    if (ctrl) {
        struct RX_POST_POSITION saved={p->Slot,p->Phase,p->Epoch,p->Irq};
        if (bytes!=40 || (item[0]!=3 && item[0]!=5) || !RadioPutSlot(t,p->Slot,item) || !ChBarrier(t) ||
            !Set16(t,t->Layout.Ring[0].Producer,RadioAdvance(p->Slot,1),CtrlMaster) ||
            !ChBarrier(t) || !ChDoorbell(t)) return 0;
        return ScanPublished(&x->Session->Cursor,&saved,1)==ScanOk;
    }
    if (bytes!=TxStaItem || item[0]!=15 || !TxFlowSlot(x,p->Slot,item,0) ||
        !Set16(t,x->Fp,(USHORT)((p->Slot+1)%TxStaDepth),CtrlMaster) || !ChBarrier(t) ||
        !ChDoorbell(t)) return 0;
    ++x->FlowPut;return 1;
}

static int TxSource(void *v,RADIO_U64 run,const struct RX_RECEIPT *r)
{
    TX_LIVE *x=v;
    CTRL_TRANSPORT *t=x->Session->Transport;
    if (!TxOwned(x,run,x->Link)) return 0;
    if (r->Ring==2) return ScanCtlSource(x->Session,run,r);
    USHORT dc;
    return r->Ring==3 && r->IrqSerial==x->TxIrq && x->TxGot<x->TxVisible &&
        r->Slot==x->TxGot%1024u && r->ExpectedEpoch==(x->TxGot+1)%253 &&
        RxIndex(t,t->Layout.Ring[3].Consumer,1024,&dc) && dc==r->Slot;
}
static int TxCommit(void *v,RADIO_U64 run,const struct RX_RECEIPT *r)
{
    TX_LIVE *x=v;
    CTRL_TRANSPORT *t=x->Session->Transport;
    if (!TxSource(x,run,r)) return 0;
    if (r->Ring==2) return ScanCtlCommit(x->Session,run,r);
    if (!ChBarrier(t) ||
        !Set16(t,t->Layout.Ring[3].Consumer,(USHORT)((r->Slot+1)%1024),CtrlMaster)) return 0;
    ++x->TxGot;return 1;
}
static int TxConsumed(void *v,RADIO_U64 run,int ctrl,RADIO_U64 end)
{
    TX_LIVE *x=v;
    struct TX_POSITION dummy;
    if (TxPeekRing(x,run,ctrl,&dummy)<0) return -1;
    return (ctrl?x->Session->Cursor.Hgot:x->FlowGot)>=end;
}
static int TxRetireFrame(void *v,RADIO_U64 run,USHORT n)
{
    TX_LIVE *x=v;
    if (!TxOwned(x,run,x->Link) || !x->Frame || !x->Sta.H2dEnd || x->FrameBytes!=n+14)
        return 0;
    RADIO_U64 seq=x->Sta.H2dEnd-1;
    UCHAR m[TxStaItem]={0};
    m[0]=15;m[2]=(UCHAR)(seq/TxStaDepth%2?0:0x80);RtlCopyMemory(m+4,&x->Sta.PacketId,4);
    RtlCopyMemory(m+8,x->Frame,14);m[22]=1;m[23]=1;RtlCopyMemory(m+32,&x->Sta.PayloadIova,4);
    RtlCopyMemory(m+42,&n,2);
    if (!TxFlowSlot(x,(USHORT)(seq%TxStaDepth),m,1) || !TxPayloadIo(x,x->Frame+14,n,1)) return 0;
    x->Frame=NULL;x->FrameBytes=0;
#if defined(_MSC_VER) && defined(_M_ARM64)
    P425Ack(x->Sta.StartMs,x->Sta.FirmwareStatus==0);
#endif

    return 1;
}

int TxSharedCompletion(void *,RADIO_U64,const struct RX_RECEIPT *,const UCHAR *);

enum TX_OUTCOME TxOpenStation(TX_LIVE *x,RADIO_SESSION *session,void *station,
                              int (*associated)(void *,RADIO_U64,RADIO_U64),RADIO_U64 link,
                              const UCHAR mac[6],const UCHAR peer[6])
{
    if (!x || !session || !session->Transport || !station || !associated || !link ||
        x->Sta.Run || session->FlowContext) return TxBadArgument;
    CTRL_TRANSPORT *t=session->Transport;
    x->Session=session;x->Station=station;x->Associated=associated;x->Link=link;
    struct TX_PORT p={x,TxOwned,TxPreparePrivate,TxPeekRing,TxPublishRing,TxWriteBuffer,
                      TxSource,TxCommit,TxConsumed,TxRetireFrame};
    x->LastOutcome=TxStaOpen(&x->Sta,&p,t->R.Run,link,t->R.Domain->Plan.FlowIova,
                            t->R.Domain->Plan.PayloadIova,mac,peer,NowMs());
    if (x->Sta.Run && x->LastOutcome==TxPending) {
        session->FlowContext=x;
        session->FlowReceive=TxSharedCompletion;
#if defined(_MSC_VER) && defined(_M_ARM64)
    } else if (x->LastOutcome==TxLost) session->Terminal=(P425Fault(2208,0),TRUE);
#else
    } else if (x->LastOutcome==TxLost) session->Terminal=TRUE;
#endif
    return x->LastOutcome;
}
enum TX_OUTCOME TxSubmitFrame(TX_LIVE *x,const UCHAR *frame,USHORT n)
{
    if (!x || x->Frame || x->Sta.State!=TxOpen || x->LastOutcome==TxAccepted ||
        x->LastOutcome==TxFirmwareRejected || !frame || n<=14 || n-14>TxStaPayload)
        return TxBadArgument;
    x->Frame=frame;x->FrameBytes=n;
    enum TX_OUTCOME ret=TxStaPost(&x->Sta,frame,n,NowMs());
#if defined(_MSC_VER) && defined(_M_ARM64)
    P425Submit((int)ret,n);
#endif

    if (ret==TxWouldBlock || ret==TxBadArgument) {x->Frame=NULL;x->FrameBytes=0;}
    x->LastOutcome=ret;
#if defined(_MSC_VER) && defined(_M_ARM64)
    if (ret==TxLost) x->Session->Terminal=(P425Fault(2220,0),TRUE);
#else
    if (ret==TxLost) x->Session->Terminal=TRUE;
#endif
    return ret;
}

int TxSharedCompletion(void *v,RADIO_U64 run,const struct RX_RECEIPT *r,const UCHAR *item)
{
    TX_LIVE *x=v;
    if (!TxOwned(x,run,x->Link) || r->Ring!=2) return ScanBad;
    if (item[0]==6) {
        enum TX_OUTCOME reply=WinFlowDeleteReply(&x->Delete,&x->Sta,r,item,NowMs());
        return reply==TxAccepted?ScanOk:reply==TxPending?ScanWait:ScanBad;
    }
    if (item[0]!=4) return ScanBad;
    enum TX_OUTCOME rc=TxStaReceive(&x->Sta,r,item,24,NowMs());
    if (rc==TxLost || rc==TxNotMine || rc==TxBadArgument) return ScanBad;
    if (rc==TxPending && !x->Sta.HaveStatus) return ScanWait;
    x->LastOutcome=rc;
    return ScanOk; // TxCommit already advanced physical D2H slot exactly once
}

enum TX_OUTCOME TxPumpStation(TX_LIVE *x)
{
    if (!x || !x->Session || !x->Sta.Run || x->Session->FlowContext!=x) return TxBadArgument;
    CTRL_TRANSPORT *t=x->Session->Transport;

#if defined(_MSC_VER) && defined(_M_ARM64)
    if (!TxOwned(x,t->R.Run,x->Link)) { P425Fault(2244,1); goto lost; }
    if (ScanPumpControl(x->Session)==ScanBad) { P425Fault(2244,2); goto lost; }
    if (x->Session->ServiceOther && x->Session->ServiceOther(x->Session->RxContext,t->R.Run)!=1)
        { P425Fault(2244,3); goto lost; }
#else
    if (!TxOwned(x,t->R.Run,x->Link) || ScanPumpControl(x->Session)==ScanBad ||
        (x->Session->ServiceOther && x->Session->ServiceOther(x->Session->RxContext,t->R.Run)!=1))
        goto lost;
#endif

    ULONGLONG stamp=(ULONGLONG)InterlockedCompareExchange64(&t->TxIrqWatermark,0,0);
    RADIO_U64 serial=stamp>>32; USHORT cover=(USHORT)stamp,dp,dc;
#if defined(_MSC_VER) && defined(_M_ARM64)
    if (P425Mine()) { P425R.tx_irq=(unsigned)serial; P425R.tx_cover=cover; P425R.tx_read_mask=0; }
#endif

    const struct RING1_COMMON_RING *ring=&t->Layout.Ring[3];

#if defined(_MSC_VER) && defined(_M_ARM64)
    if (ring->Depth!=1024 || ring->ItemBytes!=24 || cover>=1024)
        { P425Fault(2250,1); goto lost; }
    if (!RxIndex(t,ring->Consumer,1024,&dc)) { P425Fault(2250,2); goto lost; }
    if (P425Mine()) { P425R.tx_dc=dc; P425R.tx_read_mask=1; }
    if (!RxIndex(t,ring->Producer,1024,&dp)) { P425Fault(2250,3); goto lost; }
    if (P425Mine()) { P425R.tx_dp=dp; P425R.tx_read_mask=3; }
    if (dc!=x->TxGot%1024 || serial<x->TxIrq || x->TxGot>(RADIO_U64)-1-1024)
        { P425Fault(2250,4); goto lost; }
#else
    if (ring->Depth!=1024 || ring->ItemBytes!=24 || cover>=1024 ||
        !RxIndex(t,ring->Consumer,1024,&dc) || !RxIndex(t,ring->Producer,1024,&dp) ||
        dc!=x->TxGot%1024 || serial<x->TxIrq || x->TxGot>(RADIO_U64)-1-1024)
        goto lost;
#endif

    RADIO_U64 written=x->TxGot+(dp+1024u-dc)%1024u;
#if defined(_MSC_VER) && defined(_M_ARM64)
    if (P425Mine()) {
        if (written==x->TxGot) ++P425R.pump_empty;
        else if (cover==dc) ++P425R.pump_uncovered;
        else ++P425R.pump_visible;
    }
#endif

#if defined(_MSC_VER) && defined(_M_ARM64)
    if (written<x->TxVisible) { P425Fault(2255,0); goto lost; }
#else
    if (written<x->TxVisible) goto lost;
#endif
    if (serial==x->TxIrq) {
#if defined(_MSC_VER) && defined(_M_ARM64)
        if (cover!=x->TxVisible%1024) { P425Fault(2257,0); goto lost; }
#else
        if (cover!=x->TxVisible%1024) goto lost;
#endif
    } else {
        RADIO_U64 visible=x->TxGot+(cover+1024u-dc)%1024u;
#if defined(_MSC_VER) && defined(_M_ARM64)
        if (visible<x->TxVisible || visible>written) { P425Fault(2260,0); goto lost; }
#else
        if (visible<x->TxVisible || visible>written) goto lost;
#endif
        x->TxVisible=visible;x->TxIrq=serial;
    }
    while (x->TxGot<x->TxVisible) {
        ULONG words[6];
        USHORT slot=(USHORT)(x->TxGot%1024);
        ULONG iova=t->R.Domain->Plan.Control.RingIova[3]+slot*24u;
#if defined(_MSC_VER) && defined(_M_ARM64)
        if (!ChBarrier(t)) { P425Fault(2267,0); goto lost; }
#else
        if (!ChBarrier(t)) goto lost;
#endif
        for (ULONG i=0;i<RTL_NUMBER_OF(words);i++) {
            PULONG p=(PULONG)PayloadAt(t,iova+4*i,4);
#if defined(_MSC_VER) && defined(_M_ARM64)
            if (!p) { P425Fault(2270,0); goto lost; }
#else
            if (!p) goto lost;
#endif
            words[i]=READ_REGISTER_ULONG(p);
        }
#if defined(_MSC_VER) && defined(_M_ARM64)
        if (!ChBarrier(t)) { P425Fault(2273,0); goto lost; }
#else
        if (!ChBarrier(t)) goto lost;
#endif
        struct RX_RECEIPT r={serial,slot,3,(UCHAR)((x->TxGot+1)%253)};
        // The PCIe IRQ may precede cache-visible descriptor bytes. An old
        // slot can have any type, so acquire and validate its ABI7 marker
        // before classifying it as a foreign message.
        ULONG sum=0;
        for (ULONG i=0;i<RTL_NUMBER_OF(words);i++) sum^=words[i];

#if defined(_MSC_VER) && defined(_M_ARM64)
        if (sum || ((const UCHAR *)words)[3]!=r.ExpectedEpoch) {
            P425Marker(sum,((const UCHAR *)words)[3],r.ExpectedEpoch,slot);
            break;
        }
#else
        if (sum || ((const UCHAR *)words)[3]!=r.ExpectedEpoch) break;
#endif

        RADIO_U64 old=x->TxGot;
        enum TX_OUTCOME rc=TxStaReceive(&x->Sta,&r,(UCHAR *)words,24,NowMs());
#if defined(_MSC_VER) && defined(_M_ARM64)
        if (P425Mine()) P425R.ring_rc=(unsigned)rc;
#endif

#if defined(_MSC_VER) && defined(_M_ARM64)
        if (rc==TxLost || rc==TxNotMine || rc==TxBadArgument) { P425Fault(2283,0); goto lost; }
#else
        if (rc==TxLost || rc==TxNotMine || rc==TxBadArgument) goto lost;
#endif
        if (x->TxGot==old) break;
        x->LastOutcome=rc;
    }
    if (x->Sta.State==TxCreating || x->Sta.State==TxRetiring || x->Sta.State==TxInFlight) {
        x->LastOutcome=TxStaProgress(&x->Sta,NowMs());
#if defined(_MSC_VER) && defined(_M_ARM64)
        if (x->LastOutcome==TxLost) { P425Fault(2289,0); goto lost; }
#else
        if (x->LastOutcome==TxLost) goto lost;
#endif
    }
    enum TX_OUTCOME result=x->LastOutcome;
    x->LastOutcome=TxPending;
    return result;
lost:
    TxStaCancel(&x->Sta);
#if defined(_MSC_VER) && defined(_M_ARM64)
    x->Session->Terminal=(P425Fault(2296,0),TRUE); // caller must join CtlFinish, stop/pin, and fail pending NBLs
#else
    x->Session->Terminal=TRUE; // caller must join CtlFinish, stop/pin, and fail pending NBLs
#endif
    return TxLost;
}
