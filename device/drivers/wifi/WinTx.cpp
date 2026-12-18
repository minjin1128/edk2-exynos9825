// SPDX-License-Identifier: MIT
// One OS-owned packet at a time. Its fragments are returned by Advance only
// after the worker records actual radio retirement, discard or cancellation.
#include "WinTx.h"
#include "WinTransport.h"
#include "TxSta.h"
#include <net/virtualaddress.h>
enum { FrameBytes=2048 };
enum PacketState { Empty,Queued,InFlight,Finished };
struct TX_ADAPTER {
    KSPIN_LOCK Lock;
    WDFDEVICE Device;
    NETPACKETQUEUE Queue;
    WIN_TX_RETIRED Observer;
    ULONGLONG Run,Association;
    UCHAR Sta[6],Peer[6],Frame[FrameBytes];
    WIN_TX_MODE Mode;
    PacketState State;
    BOOLEAN Notify,Discarded,Detached;
    USHORT Bytes;
    UINT32 PacketIndex,FragmentEnd;
    ULONGLONG PacketRun,PacketAssociation;
    ULONGLONG QueuedAt,SubmittedAt;
};

// SPDX-License-Identifier: MIT
// A single D0 worker records these counters. No packet or network identities.
// Units are microseconds except for the last completion in interrupt-time units.
struct TX_PACE {
    LONG Sequence;
    ULONG Format, RunLo, RunHi, AssocLo, AssocHi;
    ULONG SubmitCalls, PollCalls, WouldBlock, Pending, Failed, Detached;
    ULONG Accepted, BytesLo, BytesHi, LastQueueUs, PeakQueueUs;
    ULONG LastDoneUs, PeakDoneUs, Under10ms, LastGapUs, Under20ms;
    ULONG LastDone100nsLo, LastDone100nsHi;
};
static_assert(sizeof(TX_PACE)==96, "TX pace receipt");
extern "C" {
    volatile TX_PACE gN976nTxPace;
}
static ULONGLONG PaceNow()
{
    ULONGLONG stamp;
    return KeQueryInterruptTimePrecise(&stamp);
}
static ULONG PaceUs(ULONGLONG first,ULONGLONG last)
{
    const auto delta=(last-first)/10;
    return last>=first && delta<MAXULONG ? static_cast<ULONG>(delta) : MAXULONG;
}
static void PaceRecord(ULONGLONG run, ULONGLONG assoc, bool submit, int rc,
                       bool detached, USHORT bytes, ULONGLONG queued,
                       ULONGLONG submitted, ULONGLONG returned)
{
    auto &p=gN976nTxPace;
    InterlockedIncrement(&p.Sequence);
    if (p.RunLo!=static_cast<ULONG>(run) || p.RunHi!=static_cast<ULONG>(run>>32) ||
        p.AssocLo!=static_cast<ULONG>(assoc) || p.AssocHi!=static_cast<ULONG>(assoc>>32)) {
        p.Format=0x04215458;
        p.RunLo=static_cast<ULONG>(run); p.RunHi=static_cast<ULONG>(run>>32);
        p.AssocLo=static_cast<ULONG>(assoc); p.AssocHi=static_cast<ULONG>(assoc>>32);
        p.SubmitCalls=0; p.PollCalls=0; p.WouldBlock=0; p.Pending=0; p.Failed=0; p.Detached=0;
        p.Accepted=0; p.BytesLo=0; p.BytesHi=0; p.LastQueueUs=0; p.PeakQueueUs=0;
        p.LastDoneUs=0; p.PeakDoneUs=0; p.Under10ms=0; p.LastGapUs=0; p.Under20ms=0;
        p.LastDone100nsLo=0; p.LastDone100nsHi=0;
    }
    if (submit) p.SubmitCalls=p.SubmitCalls+1;
    else p.PollCalls=p.PollCalls+1;
    if (rc==TxPending) p.Pending=p.Pending+1;
    else if (rc==TxWouldBlock) p.WouldBlock=p.WouldBlock+1;
    else if (rc==TxAccepted) {
        const auto queueUs=PaceUs(queued,submitted);
        const auto doneUs=PaceUs(submitted,returned);
        const auto previous=(static_cast<ULONGLONG>(p.LastDone100nsHi)<<32)|p.LastDone100nsLo;
        if (previous) {
            p.LastGapUs=PaceUs(previous,returned);
            if (p.LastGapUs<20000) p.Under20ms=p.Under20ms+1;
        }
        p.LastDone100nsLo=static_cast<ULONG>(returned);
        p.LastDone100nsHi=static_cast<ULONG>(returned>>32);
        p.LastQueueUs=queueUs; p.LastDoneUs=doneUs;
        if (queueUs>p.PeakQueueUs) p.PeakQueueUs=queueUs;
        if (doneUs>p.PeakDoneUs) p.PeakDoneUs=doneUs;
        if (doneUs<10000) p.Under10ms=p.Under10ms+1;
        const ULONG lo=p.BytesLo+bytes;
        if (lo<p.BytesLo) p.BytesHi=p.BytesHi+1;
        p.BytesLo=lo;
        p.Accepted=p.Accepted+1;
    } else p.Failed=p.Failed+1;
    if (detached && rc!=TxPending && (rc!=TxWouldBlock || submit)) p.Detached=p.Detached+1;
    InterlockedIncrement(&p.Sequence);
}
struct TX_QUEUE { TX_ADAPTER *Owner; NET_RING_COLLECTION const *Rings; NET_EXTENSION Va; };
WDF_DECLARE_CONTEXT_TYPE_WITH_NAME(TX_ADAPTER,TxContext)
WDF_DECLARE_CONTEXT_TYPE_WITH_NAME(TX_QUEUE,TxQueue)
static VOID Forget(TX_ADAPTER *a)
{
    RtlSecureZeroMemory(a->Frame,a->Bytes);
    a->State=Empty;a->Bytes=0;a->PacketRun=a->PacketAssociation=0;a->Detached=FALSE;
}

static USHORT ToEthernet(TX_ADAPTER *a,UCHAR *frame,USHORT size,UINT32 layer)
{
    if (layer==NetPacketLayer2TypeUnspecified && size>=32 &&
        (frame[0]==0x08 || frame[0]==0x88) && (frame[1]&3)==1 &&
        RtlEqualMemory(frame+4,a->Peer,6) && RtlEqualMemory(frame+10,a->Sta,6))
        layer=NetPacketLayer2TypeIeee80211;
    if (layer==NetPacketLayer2TypeIeee80211) {
        if (size<32 || (frame[0]!=0x08 && frame[0]!=0x88) || (frame[1]&3)!=1 ||
            (frame[1]&0x84) || !RtlEqualMemory(frame+4,a->Peer,6) ||
            !RtlEqualMemory(frame+10,a->Sta,6)) return 0;
        unsigned h=(frame[0]&0x80)?26:24;
        if (size<=h+8 || (h==26 && (frame[24]&0x80)) ||
            frame[h]!=0xaa || frame[h+1]!=0xaa || frame[h+2]!=3 ||
            frame[h+3] || frame[h+4] || (frame[h+5] && frame[h+5]!=0xf8)) return 0;
        UCHAR da[6]; RtlCopyMemory(da,frame+16,6);
        RtlMoveMemory(frame+12,frame+h+6,size-h-6);
        RtlCopyMemory(frame,da,6);RtlCopyMemory(frame+6,a->Sta,6);
        size=(USHORT)(size-h+6);
    } else if (layer!=NetPacketLayer2TypeEthernet && layer!=NetPacketLayer2TypeUnspecified) return 0;
    if (size<=14 || size>1518 || !RtlEqualMemory(frame+6,a->Sta,6)) return 0;
    unsigned type=((unsigned)frame[12]<<8)|frame[13];
    if (type<0x600 || type==0x8100 || type==0x88a8 || a->Mode==WinTxDisabled) return 0;
    if (type==0x888e) {
        static const UCHAR pae[]={1,0x80,0xc2,0,0,3};
        return (RtlEqualMemory(frame,a->Peer,6) || RtlEqualMemory(frame,pae,6))?size:0;
    }
    return a->Mode==WinTxEapol?0:size;
}

static VOID NotifyIfReady(TX_ADAPTER *a)
{
    KIRQL irql;
    NETPACKETQUEUE q=nullptr;
    KeAcquireSpinLock(&a->Lock,&irql);
    if (a->Queue && a->Notify && a->State==Finished && !a->Detached) {
        q=a->Queue;WdfObjectReference(q);
        a->Notify=FALSE;
    }
    KeReleaseSpinLock(&a->Lock,irql);
    if (q) { NetTxQueueNotifyMoreCompletedPacketsAvailable(q); WdfObjectDereference(q); }
}

static EVT_PACKET_QUEUE_ADVANCE Advance;
static EVT_PACKET_QUEUE_CANCEL Cancel;
static EVT_PACKET_QUEUE_SET_NOTIFICATION_ENABLED Notify;
static EVT_PACKET_QUEUE_START Start;
static EVT_PACKET_QUEUE_STOP Stop;

_Use_decl_annotations_
static VOID Advance(NETPACKETQUEUE queue)
{
    auto q=TxQueue(queue);auto a=q->Owner;
    auto pr=NetRingCollectionGetPacketRing(q->Rings);auto fr=NetRingCollectionGetFragmentRing(q->Rings);
    KIRQL irql;KeAcquireSpinLock(&a->Lock,&irql);
    if (a->Queue!=queue) {KeReleaseSpinLock(&a->Lock,irql);return;}
    ULONGLONG wakeRun=0;
    if (a->State==Finished && !a->Detached && pr->BeginIndex==a->PacketIndex && pr->BeginIndex!=pr->EndIndex) {
        auto p=NetRingGetPacketAtIndex(pr,pr->BeginIndex);
        if (a->Discarded) p->Ignore=1;
        fr->BeginIndex=a->FragmentEnd;
        pr->BeginIndex=NetRingIncrementIndex(pr,pr->BeginIndex);
        Forget(a);
    }
    while (a->State==Empty && pr->BeginIndex!=pr->EndIndex) {
        auto p=NetRingGetPacketAtIndex(pr,pr->BeginIndex);
        UINT32 fi=fr->BeginIndex;
        // Ignored TX descriptors have no fragment semantics.
        if (p->Ignore) {
            pr->BeginIndex=NetRingIncrementIndex(pr,pr->BeginIndex);
            continue;
        }
        if (p->FragmentIndex!=fi || !p->FragmentCount) {
            p->Ignore=1;pr->BeginIndex=NetRingIncrementIndex(pr,pr->BeginIndex);
            continue;
        }
        USHORT gathered=0;
        bool ok=a->Mode!=WinTxDisabled;
        for (UINT32 n=0;n<p->FragmentCount;++n) {
            if (fi==fr->EndIndex) {ok=false;break;}
            auto f=NetRingGetFragmentAtIndex(fr,fi);
            auto va=(const UCHAR *)NetExtensionGetFragmentVirtualAddress(&q->Va,fi)->VirtualAddress;
            if (!va || f->Offset>f->Capacity || f->ValidLength>f->Capacity-f->Offset ||
                f->ValidLength>(UINT32)FrameBytes-gathered) ok=false;
            if (ok) {
                RtlCopyMemory(a->Frame+gathered,va+f->Offset,f->ValidLength);
                gathered=(USHORT)(gathered+f->ValidLength);
            }
            fi=NetRingIncrementIndex(fr,fi);
        }
        USHORT bytes=ok?ToEthernet(a,a->Frame,gathered,p->Layout.Layer2Type):0;
        if (!bytes) {
            RtlSecureZeroMemory(a->Frame,gathered);p->Ignore=1;
            fr->BeginIndex=fi;pr->BeginIndex=NetRingIncrementIndex(pr,pr->BeginIndex);continue;
        }
        if (gathered>bytes) RtlSecureZeroMemory(a->Frame+bytes,gathered-bytes);
        a->PacketIndex=pr->BeginIndex;a->FragmentEnd=fi;a->Bytes=bytes;a->Discarded=FALSE;
        a->PacketRun=a->Run;a->PacketAssociation=a->Association;a->State=Queued;
        a->QueuedAt=PaceNow();
        wakeRun=a->Run;
    }
    KeReleaseSpinLock(&a->Lock,irql);
    if (wakeRun) WinTransportTxWake(a->Device,wakeRun);
}

_Use_decl_annotations_
static VOID Notify(NETPACKETQUEUE queue,BOOLEAN enabled)
{
    auto a=TxQueue(queue)->Owner;KIRQL irql;KeAcquireSpinLock(&a->Lock,&irql);
    if (a->Queue==queue) a->Notify=enabled;
    KeReleaseSpinLock(&a->Lock,irql);
    if (enabled) NotifyIfReady(a);
}
_Use_decl_annotations_
static VOID Start(NETPACKETQUEUE queue)
{
    auto a=TxQueue(queue)->Owner;KIRQL irql;KeAcquireSpinLock(&a->Lock,&irql);
    if (!a->Queue) a->Queue=queue;
    KeReleaseSpinLock(&a->Lock,irql);
}
_Use_decl_annotations_
static VOID Cancel(NETPACKETQUEUE queue)
{
    auto q=TxQueue(queue);auto a=q->Owner;KIRQL irql;
    auto pr=NetRingCollectionGetPacketRing(q->Rings);auto fr=NetRingCollectionGetFragmentRing(q->Rings);
    KeAcquireSpinLock(&a->Lock,&irql);
    if (a->Queue==queue) {
        if (a->State==InFlight) a->Detached=TRUE;
        else Forget(a);
    }
    for (UINT32 i=pr->BeginIndex;i!=pr->EndIndex;i=NetRingIncrementIndex(pr,i))
        NetRingGetPacketAtIndex(pr,i)->Ignore=1;
    pr->BeginIndex=pr->EndIndex;fr->BeginIndex=fr->EndIndex;
    KeReleaseSpinLock(&a->Lock,irql);
}
_Use_decl_annotations_
static VOID Stop(NETPACKETQUEUE queue)
{
    Cancel(queue);
    auto a=TxQueue(queue)->Owner;KIRQL irql;KeAcquireSpinLock(&a->Lock,&irql);
    if (a->Queue==queue) {a->Queue=nullptr;a->Notify=FALSE;}
    KeReleaseSpinLock(&a->Lock,irql);
}

extern "C" NTSTATUS N976nTxInitialize(NETADAPTER adapter,WDFDEVICE device)
{
    WDF_OBJECT_ATTRIBUTES attr;WDF_OBJECT_ATTRIBUTES_INIT_CONTEXT_TYPE(&attr,TX_ADAPTER);
    TX_ADAPTER *a=nullptr;NTSTATUS s=WdfObjectAllocateContext(adapter,&attr,(PVOID *)&a);
    if (s!=STATUS_SUCCESS) return s==STATUS_OBJECT_NAME_EXISTS?STATUS_ALREADY_REGISTERED:s;
    KeInitializeSpinLock(&a->Lock);a->Device=device;return STATUS_SUCCESS;
}
_Use_decl_annotations_
extern "C" NTSTATUS N976nTxCreateQueue(NETADAPTER adapter,NETTXQUEUE_INIT *init)
{
    WDF_OBJECT_ATTRIBUTES attr;WDF_OBJECT_ATTRIBUTES_INIT_CONTEXT_TYPE(&attr,TX_QUEUE);
    NET_PACKET_QUEUE_CONFIG cfg;NET_PACKET_QUEUE_CONFIG_INIT(&cfg,Advance,Notify,Cancel);
    cfg.EvtStart=Start;cfg.EvtStop=Stop;
    NETPACKETQUEUE queue;NTSTATUS s=NetTxQueueCreate(init,&attr,&cfg,&queue);
    if (!NT_SUCCESS(s)) return s;
    auto q=TxQueue(queue);q->Owner=TxContext(adapter);q->Rings=NetTxQueueGetRingCollection(queue);
    NET_EXTENSION_QUERY query;NET_EXTENSION_QUERY_INIT(&query,NET_FRAGMENT_EXTENSION_VIRTUAL_ADDRESS_NAME,
        NET_FRAGMENT_EXTENSION_VIRTUAL_ADDRESS_VERSION_1,NetExtensionTypeFragment);
    NetTxQueueGetExtension(queue,&query,&q->Va);
    return q->Va.Enabled?STATUS_SUCCESS:STATUS_NOT_SUPPORTED;
}

extern "C" BOOLEAN N976nTxSetPeer(NETADAPTER adapter,ULONGLONG run,ULONGLONG assoc,
                                  const UCHAR sta[6],const UCHAR peer[6],WIN_TX_MODE mode)
{
    if (!adapter || !run || !assoc || !sta || !peer || mode<WinTxOpen || mode>WinTxSecure) return FALSE;
    auto a=TxContext(adapter);KIRQL irql;KeAcquireSpinLock(&a->Lock,&irql);
    bool ok=(!a->Run || (a->Run==run && a->Association==assoc &&
             RtlEqualMemory(a->Sta,sta,6) && RtlEqualMemory(a->Peer,peer,6)));
    if (ok) {
        a->Run=run;a->Association=assoc;a->Mode=mode;
        RtlCopyMemory(a->Sta,sta,6);RtlCopyMemory(a->Peer,peer,6);
        if (mode==WinTxEapol && a->State==Queued &&
            !(a->Frame[12]==0x88 && a->Frame[13]==0x8e)) {
            a->State=Finished;a->Discarded=TRUE;
        }
    }
    KeReleaseSpinLock(&a->Lock,irql);
    if (ok) NotifyIfReady(a);
    return ok?TRUE:FALSE;
}

extern "C" void N976nTxSetObserver(NETADAPTER adapter,WIN_TX_RETIRED callback)
{
    auto a=TxContext(adapter);KIRQL irql;KeAcquireSpinLock(&a->Lock,&irql);
    a->Observer=callback;KeReleaseSpinLock(&a->Lock,irql);
}
extern "C" void N976nTxGatePeer(NETADAPTER adapter,ULONGLONG run,ULONGLONG assoc)
{
    if (!adapter) return;
    auto a=TxContext(adapter);KIRQL irql;KeAcquireSpinLock(&a->Lock,&irql);
    if (a->Run==run && a->Association==assoc) {
        a->Mode=WinTxDisabled;
        if (a->State==Queued) {a->Discarded=TRUE;a->State=Finished;}
    }
    KeReleaseSpinLock(&a->Lock,irql);NotifyIfReady(a);
}
extern "C" void N976nTxClearPeer(NETADAPTER adapter,ULONGLONG run,ULONGLONG assoc)
{
    if (!adapter) return;
    auto a=TxContext(adapter);KIRQL irql;KeAcquireSpinLock(&a->Lock,&irql);
    if (a->Run==run && a->Association==assoc) {
        a->Mode=WinTxDisabled;a->Run=a->Association=0;
        if (a->State!=Empty) {
            if (a->Detached) Forget(a);
            else {a->State=Finished;a->Discarded=TRUE;}
        }
    }
    KeReleaseSpinLock(&a->Lock,irql);NotifyIfReady(a);
}
extern "C" BOOLEAN N976nTxQuiescent(NETADAPTER adapter,ULONGLONG run,ULONGLONG assoc)
{
    if (!adapter) return FALSE;
    auto a=TxContext(adapter);KIRQL irql;KeAcquireSpinLock(&a->Lock,&irql);
    bool quiet=a->Run==run && a->Association==assoc && (a->State==Empty || a->State==Finished);
    KeReleaseSpinLock(&a->Lock,irql);return quiet?TRUE:FALSE;
}

extern "C" void N976nTxPump(NETADAPTER adapter,ULONGLONG run,ULONGLONG assoc)
{
    if (!adapter) return;
    // Called only on the port worker. A private copy spans a concurrent queue
    // cancellation; the transport itself holds its own buffer until retirement.
    auto a=TxContext(adapter);KIRQL irql;UCHAR data[FrameBytes];USHORT bytes=0;
    KeAcquireSpinLock(&a->Lock,&irql);
    if (a->Run!=run || a->Association!=assoc || (a->State!=Queued && a->State!=InFlight)) {
        KeReleaseSpinLock(&a->Lock,irql);return;
    }
    bool submit=a->State==Queued;
    if (submit) {
        a->State=InFlight;
        a->SubmittedAt=PaceNow();
    }
    const ULONGLONG queuedAt=a->QueuedAt, submittedAt=a->SubmittedAt;
    bytes=a->Bytes;RtlCopyMemory(data,a->Frame,bytes);
    KeReleaseSpinLock(&a->Lock,irql);
    int rc=submit?WinTransportFlowSubmit(a->Device,run,assoc,data,bytes):WinTransportFlowPump(a->Device,run,assoc);
    WIN_TX_RETIRED observer=nullptr;
    const ULONGLONG returnedAt=PaceNow();
    bool detached=false;
    KeAcquireSpinLock(&a->Lock,&irql);
    if (a->State==InFlight && a->PacketRun==run && a->PacketAssociation==assoc) {
        detached=a->Detached!=FALSE;
        if (rc==TxWouldBlock && submit) {
            if (a->Detached) Forget(a);
            else a->State=Queued;
        } else if (rc!=TxPending && rc!=TxWouldBlock) {
            if (!a->Detached && rc==TxAccepted) observer=a->Observer;
            if (a->Detached) Forget(a);
            else {a->State=Finished;a->Discarded=(BOOLEAN)(rc!=TxAccepted);}
        }
    }
    KeReleaseSpinLock(&a->Lock,irql);
    PaceRecord(run,assoc,submit,rc,detached,bytes,queuedAt,submittedAt,returnedAt);
    if (observer) observer(a->Device,run,assoc,data,bytes);
    RtlSecureZeroMemory(data,bytes);NotifyIfReady(a);
}
