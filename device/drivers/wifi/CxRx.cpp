// Native station RX framing and the one-fragment queue adapt the pinned 9820
// CxData.cpp and CxAdapter.cpp. See LICENSE-9820.txt.
#include "CxRx.h"
#include "RxPath.h"
#include <net/virtualaddress.h>

struct RX_SLOT { USHORT Size; UCHAR Frame[N976nRxFrameBytes]; };
struct RX_ADAPTER {
    KSPIN_LOCK Lock;
    NETPACKETQUEUE Queue;
    BOOLEAN Notify, AllowGroup;
    N976N_RX_LINK Mode;
    ULONGLONG Run, Association;
    UCHAR IfId, Sta[6], Bssid[6];
    ULONG Head, Count;
    RX_SLOT Slots[N976nRxQueueLimit];
};
struct RX_QUEUE { RX_ADAPTER *Owner; NET_RING_COLLECTION const *Rings; NET_EXTENSION Va; };
WDF_DECLARE_CONTEXT_TYPE_WITH_NAME(RX_ADAPTER, RxAdapter)
WDF_DECLARE_CONTEXT_TYPE_WITH_NAME(RX_QUEUE, RxQueue)

static bool Unicast(const UCHAR *a) {
    return !(a[0]&1) && (a[0]|a[1]|a[2]|a[3]|a[4]|a[5]);
}
static void ClearFrames(RX_ADAPTER *a) {
    while (a->Count) {
        auto slot=&a->Slots[a->Head];
        RtlSecureZeroMemory(slot->Frame,slot->Size);
        slot->Size=0;
        a->Head=(a->Head+1)%N976nRxQueueLimit;
        --a->Count;
    }
}
NTSTATUS N976nRxConfigure(NETADAPTER adapter) {
    WDF_OBJECT_ATTRIBUTES attr;
    WDF_OBJECT_ATTRIBUTES_INIT_CONTEXT_TYPE(&attr,RX_ADAPTER);
    PVOID context=nullptr;
    NTSTATUS status=WdfObjectAllocateContext(adapter,&attr,&context);
    if (status!=STATUS_SUCCESS) return status==STATUS_OBJECT_NAME_EXISTS ? STATUS_ALREADY_REGISTERED : status;
    KeInitializeSpinLock(&static_cast<RX_ADAPTER *>(context)->Lock);
    return STATUS_SUCCESS;
}

BOOLEAN N976nRxSetPeer(NETADAPTER adapter, ULONGLONG run, ULONGLONG association, UCHAR ifId,
                      const UCHAR sta[6],const UCHAR bssid[6],N976N_RX_LINK mode) {
    if (!adapter || !run || !association || !sta || !bssid || !Unicast(sta) || !Unicast(bssid) ||
        (mode!=N976nRxOpen && mode!=N976nRxEapol)) return FALSE;
    auto a=RxAdapter(adapter);
    if (!a) return FALSE;
    KIRQL irql;
    KeAcquireSpinLock(&a->Lock,&irql);
    // The caller closes and drains the prior peer first. Even after Clear,
    // a stale SetPeer for that generation cannot reopen it.
    bool ok=a->Mode==N976nRxDisconnected && association>a->Association;
    if (ok) {
        a->Run=run; a->Association=association; a->IfId=ifId; a->Mode=mode; a->AllowGroup=FALSE;
        RtlCopyMemory(a->Sta,sta,6);
        RtlCopyMemory(a->Bssid,bssid,6);
    }
    KeReleaseSpinLock(&a->Lock,irql);
    return ok ? TRUE:FALSE;
}
VOID N976nRxClearPeer(NETADAPTER adapter, ULONGLONG run,ULONGLONG association) {
    if (!adapter) return;
    auto a=RxAdapter(adapter);
    if (!a) return;
    KIRQL irql;
    KeAcquireSpinLock(&a->Lock,&irql);
    if (a->Run==run && a->Association==association) {
        a->Mode=N976nRxDisconnected;
        a->Run=0;
        ClearFrames(a);
        RtlSecureZeroMemory(a->Sta,sizeof(a->Sta));
        RtlSecureZeroMemory(a->Bssid,sizeof(a->Bssid));
    }
    KeReleaseSpinLock(&a->Lock,irql);
}
static USHORT FrameForOs(RX_ADAPTER const *a,const UCHAR *eth,USHORT size,UCHAR *out) {
    if (size<=14 || size>2048 || !Unicast(eth+6)) return 0;
    if (!(eth[0]&1) && !RtlEqualMemory(eth,a->Sta,6)) return 0;
    USHORT type=(USHORT)((eth[12]<<8)|eth[13]);
    if (type<0x0600 || type==0x886c) return 0; // Firmware event and 802.3 length frames have separate formats.
    if (a->Mode==N976nRxEapol ||
        (a->Mode==N976nRxProtected && type==0x888e)) {
        static const UCHAR pae[6]={1,0x80,0xc2,0,0,3};
        if (type!=0x888e || size<18 ||
            (!RtlEqualMemory(eth,a->Sta,6)&&!RtlEqualMemory(eth,pae,6)) ||
            !RtlEqualMemory(eth+6,a->Bssid,6)) return 0;
        USHORT eapBytes=(USHORT)((eth[16]<<8)|eth[17]);
        if (eapBytes>size-18) return 0;
    }
    // Native 802.11 FromDS data plus RFC 1042 SNAP. AARP and IPX use
    // bridge-tunnel OUI (as in Linux net/wireless/util.c).
    RtlZeroMemory(out,32);
    if (a->Mode==N976nRxProtected && type!=0x888e && (eth[0]&1) && !a->AllowGroup) return 0;
    out[0]=0x08;
    out[1]=(a->Mode==N976nRxProtected && type!=0x888e) ? 0x42 : 0x02;
    RtlCopyMemory(out+4,eth,6); RtlCopyMemory(out+10,a->Bssid,6);
    RtlCopyMemory(out+16,eth+6,6);
    out[24]=out[25]=0xaa; out[26]=3;
    if (type==0x80f3 || type==0x8137) out[29]=0xf8;
    RtlCopyMemory(out+30,eth+12,size-12);
    return (USHORT)(size+18);
}
unsigned N976nRxDeliveryResult(void *context,ULONGLONG run,ULONGLONG association,
                                    UCHAR ifId,USHORT flags,const UCHAR *bytes,USHORT size) {
    if (!context || !bytes || (flags&7)>1) return GateQueueArgs;
    auto a=RxAdapter((NETADAPTER)context);
    if (!a) return GateAdapter;
    unsigned result=GateFrameForOs;
    KIRQL irql;
    KeAcquireSpinLock(&a->Lock,&irql);
    if (!a->Queue) result=GateNoQueue;
    else if (a->Mode==N976nRxDisconnected) result=GateDisconnected;
    else if (a->Run!=run) result=GateQueueRun;
    else if (a->Association!=association) result=GateQueueAssociation;
    else if (a->IfId!=ifId) result=GateQueueIf;
    else if (a->Count>=N976nRxQueueLimit) result=GateFull;
    else {
        auto slot=&a->Slots[(a->Head+a->Count)%N976nRxQueueLimit];
        slot->Size=FrameForOs(a,bytes,size,slot->Frame);
        if (slot->Size) {
            ++a->Count; result=GateAccepted;
            RxPathMark(a->Run,a->Association,RxAcceptedFrame,RxPathClassify(bytes,size,12));
            if (a->Notify) {
                a->Notify=FALSE;
                NetRxQueueNotifyMoreReceivedPacketsAvailable(a->Queue);
            }
        }
    }
    KeReleaseSpinLock(&a->Lock,irql);
    return result;
}
extern "C" void N976nRxDeliverRetired(void *context,ULONGLONG run,ULONGLONG association,
                                    UCHAR ifId,USHORT flags,const UCHAR *bytes,USHORT size) {
    (void)N976nRxDeliveryResult(context,run,association,ifId,flags,bytes,size);
}
static void Advance(NETPACKETQUEUE queue) {
    auto q=RxQueue(queue);
    auto a=q->Owner;
    auto packets=NetRingCollectionGetPacketRing(q->Rings);
    auto fragments=NetRingCollectionGetFragmentRing(q->Rings);
    KIRQL irql;
    KeAcquireSpinLock(&a->Lock,&irql);
    while (a->Queue==queue && a->Count && packets->BeginIndex!=packets->EndIndex &&
           fragments->BeginIndex!=fragments->EndIndex) {
        auto fi=fragments->BeginIndex;
        auto f=NetRingGetFragmentAtIndex(fragments,fi);
        auto p=NetRingGetPacketAtIndex(packets,packets->BeginIndex);
        auto dst=(UCHAR *)NetExtensionGetFragmentVirtualAddress(&q->Va,fi)->VirtualAddress;
        auto slot=&a->Slots[a->Head];
        f->Offset=0; // system-managed, no DMA/preallocated offset
        bool valid=dst && slot->Size<f->Capacity;
        f->ValidLength=valid ? slot->Size : 0;
        p->Ignore=valid ? 0u : 1u; p->FragmentIndex=valid ? fi : 0; p->FragmentCount=valid ? 1u : 0u;
        RtlZeroMemory(&p->Layout,sizeof(p->Layout));
        if (valid) {
            RtlCopyMemory(dst,slot->Frame,slot->Size);
            p->Layout.Layer2Type=NetPacketLayer2TypeIeee80211;
            p->Layout.Layer2HeaderLength=24;
        }
        unsigned ip=valid ? WifiIpFact(slot->Frame,slot->Size,30,0) : 0;
        unsigned eapol=valid ? RxPathClassify(slot->Frame,slot->Size,30) : 0;
        RtlSecureZeroMemory(slot->Frame,slot->Size);
        slot->Size=0; --a->Count;
        a->Head=(a->Head+1)%N976nRxQueueLimit;
        fragments->BeginIndex=NetRingIncrementIndex(fragments,fi);
        packets->BeginIndex=NetRingIncrementIndex(packets,packets->BeginIndex);
        RxPathMark(a->Run,a->Association,RxOsRingFrame,eapol);
        RxPathFact(a->Run,a->Association,ip);
    }
    KeReleaseSpinLock(&a->Lock,irql);
}
static void Notify(NETPACKETQUEUE queue,BOOLEAN enabled) {
    auto a=RxQueue(queue)->Owner; KIRQL irql;
    KeAcquireSpinLock(&a->Lock,&irql);
    if (a->Queue==queue) {
        a->Notify=enabled;
        if(enabled && a->Count) {
            a->Notify=FALSE;
            NetRxQueueNotifyMoreReceivedPacketsAvailable(queue);
        }
    }
    KeReleaseSpinLock(&a->Lock,irql);
}
static void Start(NETPACKETQUEUE queue) {
    auto a=RxQueue(queue)->Owner; KIRQL irql;
    KeAcquireSpinLock(&a->Lock,&irql);
    if (!a->Queue) {a->Queue=queue; a->Notify=FALSE;}
    KeReleaseSpinLock(&a->Lock,irql);
}
static void Stop(NETPACKETQUEUE queue) {
    auto a=RxQueue(queue)->Owner; KIRQL irql;
    KeAcquireSpinLock(&a->Lock,&irql);
    if (a->Queue==queue) {a->Queue=nullptr; a->Notify=FALSE; ClearFrames(a);}
    KeReleaseSpinLock(&a->Lock,irql);
}
static void Cancel(NETPACKETQUEUE queue) {
    Stop(queue); // precedes all returns, so no producer can refer to this queue.
    auto q=RxQueue(queue);
    auto p=NetRingCollectionGetPacketRing(q->Rings);
    auto f=NetRingCollectionGetFragmentRing(q->Rings);
    for (auto i=p->BeginIndex;i!=p->EndIndex;i=NetRingIncrementIndex(p,i)) {
        auto packet=NetRingGetPacketAtIndex(p,i);
        packet->Ignore=1;
    }
    p->BeginIndex=p->EndIndex;
    f->BeginIndex=f->EndIndex;
}
_Use_decl_annotations_
NTSTATUS N976nRxCreateQueue(NETADAPTER adapter,NETRXQUEUE_INIT *init) {
    auto owner=RxAdapter(adapter);
    if (!owner) return STATUS_INVALID_DEVICE_STATE;
    WDF_OBJECT_ATTRIBUTES attr;
    WDF_OBJECT_ATTRIBUTES_INIT_CONTEXT_TYPE(&attr,RX_QUEUE);
    NET_PACKET_QUEUE_CONFIG config;
    NET_PACKET_QUEUE_CONFIG_INIT(&config,Advance,Notify,Cancel);
    config.EvtStart=Start; config.EvtStop=Stop;
    NETPACKETQUEUE queue;
    NTSTATUS status=NetRxQueueCreate(init,&attr,&config,&queue);
    if (!NT_SUCCESS(status)) return status;
    auto q=RxQueue(queue);
    q->Owner=owner;
    q->Rings=NetRxQueueGetRingCollection(queue);
    NET_EXTENSION_QUERY query;
    NET_EXTENSION_QUERY_INIT(&query,NET_FRAGMENT_EXTENSION_VIRTUAL_ADDRESS_NAME,
            NET_FRAGMENT_EXTENSION_VIRTUAL_ADDRESS_VERSION_1,NetExtensionTypeFragment);
    NetRxQueueGetExtension(queue,&query,&q->Va);
    return q->Va.Enabled ? STATUS_SUCCESS:STATUS_NOT_SUPPORTED;
}

BOOLEAN N976nRxBindSink(NETADAPTER adapter,ULONGLONG run,ULONGLONG association,N976N_NET_RX_SINK *sink) {
    if (!sink || !adapter) return FALSE;
    RtlZeroMemory(sink,sizeof(*sink));
    auto a=RxAdapter(adapter); KIRQL irql;
    if (!a) return FALSE;
    KeAcquireSpinLock(&a->Lock,&irql);
    bool ok=a->Mode!=N976nRxDisconnected && a->Run==run && a->Association==association;
    if (ok) *sink={adapter,run,association,N976nRxDeliverRetired};
    KeReleaseSpinLock(&a->Lock,irql);
    return ok ? TRUE : FALSE;
}

static BOOLEAN UpdateRxPort(NETADAPTER adapter,ULONGLONG run,ULONGLONG assoc,
                            N976N_RX_LINK mode,BOOLEAN group) {
    if (!adapter || !run || !assoc) return FALSE;
    auto a=RxAdapter(adapter);
    if (!a) return FALSE;
    KIRQL irql;
    KeAcquireSpinLock(&a->Lock,&irql);
    bool current=a->Run==run && a->Association==assoc &&
                 (a->Mode==N976nRxEapol || a->Mode==N976nRxProtected);
    if (current) {
        if (mode!=a->Mode || (!group && a->AllowGroup)) ClearFrames(a);
        a->Mode=mode;
        a->AllowGroup=group;
    }
    KeReleaseSpinLock(&a->Lock,irql);
    return current?TRUE:FALSE;
}
BOOLEAN N976nRxAuthorizePeer(NETADAPTER adapter,ULONGLONG run,ULONGLONG assoc,BOOLEAN group) {
    return UpdateRxPort(adapter,run,assoc,N976nRxProtected,group);
}
BOOLEAN N976nRxRestrictPeer(NETADAPTER adapter,ULONGLONG run,ULONGLONG assoc) {
    return UpdateRxPort(adapter,run,assoc,N976nRxEapol,FALSE);
}
