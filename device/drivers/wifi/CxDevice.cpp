#include "CxState.h"
#include "RxPath.h"
#include "FirstCx.h"
#define WifiRequestComplete FlComplete
#include "ResetCommand.h"
#include "WdiLife.inc"
#undef WifiRequestComplete

struct ADAPTER_LINK { WDFDEVICE Device; };
WDF_DECLARE_CONTEXT_TYPE_WITH_NAME(ADAPTER_LINK, AdapterLink)

// One N976N station per device. Publish counts, never addresses or frame bytes.
// All NetRx and diagnostic writes are under the existing adapter lock.
struct RX_NET_DIAGNOSTIC {
    unsigned Sequence, Format, Registered, Calls, Applied, Invalid, Stale, Zeros;
    unsigned LastRaw, LastData, OtherBits, LastCount, Closed, Bound, Seen, LastInvalid;
};
extern "C" {
volatile RX_NET_DIAGNOSTIC gN976nRxNet;
}

static void NetRxBegin()
{
    ++gN976nRxNet.Sequence;
    gN976nRxNet.Format=0x4190001u;
}

static void NetRxBindLocked(WIN_DEV *d, ULONGLONG run)
{
    NetRxBegin();
    d->NetRx={};
    d->NetRx.Run=run;
    if (run) ++gN976nRxNet.Registered;
    else ++gN976nRxNet.Closed;
    gN976nRxNet.Bound=run!=0;
    gN976nRxNet.Seen=0;
    ++gN976nRxNet.Sequence;
}

static EVT_NET_ADAPTER_SET_RECEIVE_FILTER SetNetRx;
_Use_decl_annotations_
static void NTAPI SetNetRx(NETADAPTER adapter, NETRECEIVEFILTER filter)
{
    auto d=WinDev(AdapterLink(adapter)->Device);
    const unsigned raw=static_cast<unsigned>(NetReceiveFilterGetPacketFilter(filter));
    const SIZE_T count=NetReceiveFilterGetMulticastAddressCount(filter);
    const auto list=count && count<=CxMaxMulticast ? NetReceiveFilterGetMulticastAddressList(filter) : nullptr;
    CX_RX_FILTER next{};
    // Native 802.11 can carry non-data flags. None grant a data permission.
    unsigned invalid=count>CxMaxMulticast?1u:(count && !list?2u:0u);
    for (SIZE_T i=0; !invalid && i<count; ++i) {
        if (list[i].Length!=6 || !(list[i].Address[0]&1)) invalid=3;
        else RtlCopyMemory(next.Multicast[i],list[i].Address,6);
    }
    if (!invalid) {
        next.Count=static_cast<unsigned>(count);
        next.PacketMask=raw & CxFilterMask;
    } else {
        // This callback cannot return failure. Never leave an older allow in force.
        next={};
    }

    KIRQL irql;
    KeAcquireSpinLock(&d->Lock,&irql);
    NetRxBegin();
    ++gN976nRxNet.Calls;
    if (d->Adapter!=adapter || !d->NetRx.Run) {
        ++gN976nRxNet.Stale;
    } else {
        d->NetRx.Policy=next;
        d->NetRx.Seen=TRUE;
        gN976nRxNet.Seen=1;
        if (invalid) ++gN976nRxNet.Invalid;
        else ++gN976nRxNet.Applied;
        if (!raw) ++gN976nRxNet.Zeros;
        gN976nRxNet.LastRaw=raw;
        gN976nRxNet.LastData=next.PacketMask;
        gN976nRxNet.OtherBits|=raw & ~static_cast<unsigned>(CxFilterMask);
        gN976nRxNet.LastCount=count>CxMaxMulticast?~0u:static_cast<unsigned>(count);
        gN976nRxNet.LastInvalid=invalid;
    }
    ++gN976nRxNet.Sequence;
    KeReleaseSpinLock(&d->Lock,irql);
}

static void RegisterNetRx(NETADAPTER adapter)
{
    constexpr unsigned supported=static_cast<unsigned>(NetPacketFilterFlagDirected) | static_cast<unsigned>(NetPacketFilterFlagMulticast) |
                                 static_cast<unsigned>(NetPacketFilterFlagAllMulticast) | static_cast<unsigned>(NetPacketFilterFlagBroadcast);
    static_assert(supported==CxFilterMask && NetPacketFilterFlagDirected==1 &&
                  NetPacketFilterFlagMulticast==2 && NetPacketFilterFlagAllMulticast==4 &&
                  NetPacketFilterFlagBroadcast==8, "NetAdapterCx data filter ABI");
    NET_ADAPTER_RECEIVE_FILTER_CAPABILITIES caps;
    NET_ADAPTER_RECEIVE_FILTER_CAPABILITIES_INIT(&caps,SetNetRx);
    caps.SupportedPacketFilters=static_cast<NET_PACKET_FILTER_FLAGS>(supported);
    caps.MaximumMulticastAddresses=CxMaxMulticast;
    NetAdapterSetReceiveFilterCapabilities(adapter,&caps);
}

static void AdapterCleanup(WDFOBJECT object)
{
    auto link = AdapterLink(object);
    if (!link->Device) return;
    ResetLifecycle(ResetAdapterCleanup);
    auto d = WinDev(link->Device);
    KIRQL irql;
    KeAcquireSpinLock(&d->Lock, &irql);
    if (d->Adapter == reinterpret_cast<NETADAPTER>(object)) { NetRxBindLocked(d,0); d->Adapter = nullptr; }
    KeReleaseSpinLock(&d->Lock, irql);
}

static NETADAPTER ReferenceAdapter(WIN_DEV *d)
{
    KIRQL irql;
    KeAcquireSpinLock(&d->Lock, &irql);
    auto adapter = d->Adapter;
    if (adapter) WdfObjectReference(adapter);
    KeReleaseSpinLock(&d->Lock, irql);
    return adapter;
}

extern "C" NETADAPTER CxWinReferenceAdapter(WDFDEVICE device)
{
    return ReferenceAdapter(WinDev(device));
}

VOID CxMedia(WIN_DEV *d, BOOLEAN connected)
{
    auto a = ReferenceAdapter(d);
    if (!a) return;
    NET_ADAPTER_LINK_STATE state;
    NET_ADAPTER_LINK_STATE_INIT(&state, NDIS_LINK_SPEED_UNKNOWN,
        connected ? MediaConnectStateConnected : MediaConnectStateDisconnected,
        MediaDuplexStateUnknown, NetAdapterPauseFunctionTypeUnsupported, NetAdapterAutoNegotiationFlagNone);
    NetAdapterSetLinkState(a, &state);
    WdfObjectDereference(a);
}

NTSTATUS CxPrepareEnd(WIN_DEV *d, const WDI_MESSAGE_HEADER *h, WDFMEMORY *out)
{
    if (*out) return STATUS_DEVICE_BUSY;
    WDF_OBJECT_ATTRIBUTES attr;
    WDF_OBJECT_ATTRIBUTES_INIT(&attr);
    attr.ParentObject = d->Device;
    PVOID bytes;
    NTSTATUS st = WdfMemoryCreate(&attr, NonPagedPoolNx, WinPoolTag, sizeof(*h), out, &bytes);
    if (NT_SUCCESS(st)) RtlCopyMemory(bytes,h,sizeof(*h));
    return st;
}

VOID CxFinishEnd(WIN_DEV *d, WDFMEMORY *end, USHORT indication, NTSTATUS status)
{
    auto memory = *end;
    if (!memory) return;
    *end = nullptr;
    auto header=static_cast<WDI_MESSAGE_HEADER *>(WdfMemoryGetBuffer(memory,nullptr));
    header->Status=status;
    const bool reset=indication==WDI_INDICATION_DOT11_RESET_COMPLETE;
    const auto stamp=ResetStamp(header);
    const bool tracked=reset || indication==WDI_INDICATION_DISCONNECT_COMPLETE ||
                       indication==WDI_INDICATION_CONNECT_COMPLETE;
    if (tracked) LifeEvent(d,LifeM4Enter,indication,stamp.Port,stamp.Transaction,status,0);
    if (reset) ResetEvent(ResetM4Enter,stamp,status);
    auto traceDevice=d->Device;
    FlEvent(traceDevice,LossM4Enter,indication,stamp.Transaction,(unsigned)status);
    WifiDeviceReceiveIndication(d->Device,indication,memory);
    FlEvent(traceDevice,LossM4Return,indication,stamp.Transaction,(unsigned)status);
    if (tracked) LifeEvent(d,LifeM4Returned,indication,stamp.Port,stamp.Transaction,status,0);
    if (reset) ResetEvent(ResetM4Returned,stamp,status);
    WdfObjectDelete(memory);
}

NTSTATUS CxSend(WIN_DEV *d, USHORT id, UCHAR *encoded, ULONG len, NTSTATUS status)
{
    if (!encoded || len < sizeof(WDI_MESSAGE_HEADER)) return STATUS_INVALID_BUFFER_SIZE;
    WDF_OBJECT_ATTRIBUTES attr;
    WDF_OBJECT_ATTRIBUTES_INIT(&attr);
    attr.ParentObject = d->Device;
    WDFMEMORY memory;
    PVOID bytes;
    NTSTATUS st = WdfMemoryCreate(&attr,NonPagedPoolNx,WinPoolTag,len,&memory,&bytes);
    if (!NT_SUCCESS(st)) return st;
    auto header = static_cast<WDI_MESSAGE_HEADER *>(bytes);
    *header = {};
    header->Status=status;
    header->PortId=d->PortId;
    RtlCopyMemory(header+1, encoded+sizeof(*header), len-sizeof(*header));
    WifiDeviceReceiveIndication(d->Device,id,memory);
    WdfObjectDelete(memory);
    return STATUS_SUCCESS;
}

static NTSTATUS Station(PVOID ctx, ULONGLONG *run, UCHAR (*mac)[6])
{
    auto d = static_cast<WIN_DEV *>(ctx);
    return d->Port.Station(d->Device,run,*mac);
}

static void StationRelease(PVOID,ULONGLONG) {} // Station() returned only a copied identity

static NTSTATUS Configure(PVOID ctx, ULONGLONG run, NETADAPTER adapter)
{
    auto d=static_cast<WIN_DEV *>(ctx);
    auto st=d->Port.ConfigureQueues(d->Device,run,adapter);
    if (!NT_SUCCESS(st)) return st;
    NET_ADAPTER_LINK_LAYER_CAPABILITIES link;
    NET_ADAPTER_LINK_LAYER_CAPABILITIES_INIT(&link,54000000,54000000); // 20 MHz legacy OFDM maximum
    NetAdapterSetLinkLayerCapabilities(adapter,&link);
    NetAdapterSetLinkLayerMtuSize(adapter,1500);
    NET_ADAPTER_TX_CAPABILITIES tx;
    NET_ADAPTER_RX_CAPABILITIES rx;
    NET_ADAPTER_TX_CAPABILITIES_INIT(&tx,1);
    NET_ADAPTER_RX_CAPABILITIES_INIT_SYSTEM_MANAGED(&rx,N976nRxSystemBufferBytes,1);
    NetAdapterSetDataPathCapabilities(adapter,&tx,&rx);
    WDF_OBJECT_ATTRIBUTES attr;
    WDF_OBJECT_ATTRIBUTES_INIT_CONTEXT_TYPE(&attr,ADAPTER_LINK);
    attr.EvtCleanupCallback=AdapterCleanup;
    PVOID storage;
    st=WdfObjectAllocateContext(adapter,&attr,&storage);
    if (st!=STATUS_SUCCESS) return NT_SUCCESS(st)?STATUS_INVALID_DEVICE_STATE:st;
    static_cast<ADAPTER_LINK *>(storage)->Device=d->Device;
    const auto portId = static_cast<WDI_PORT_ID>(WifiAdapterGetPortId(adapter));
    KIRQL irql;
    KeAcquireSpinLock(&d->Lock,&irql);
    if (d->Adapter) st=STATUS_DEVICE_BUSY;
    else {
        d->Adapter = adapter;
        NetRxBindLocked(d,run);
        d->PortId = portId;
    }
    KeReleaseSpinLock(&d->Lock,irql);
    if (NT_SUCCESS(st)) { RegisterNetRx(adapter); CxMedia(d,FALSE); }
    return st;
}

static EVT_WIFI_DEVICE_SEND_COMMAND SendCommand;
_Use_decl_annotations_
static VOID SendCommand(WDFDEVICE device,WIFIREQUEST req)
{
    auto d=WinDev(device);
    const auto life=LifeRequest(d,req);
    LifeRequestEvent(d,LifeReceived,life,STATUS_SUCCESS);
    const bool reset=life.Message==WDI_TASK_DOT11_RESET;
    RESET_STAMP stamp{};
    if (reset) {
        UINT in=0,out=0;
        auto h=static_cast<WDI_MESSAGE_HEADER *>(WifiRequestGetInOutBuffer(req,&in,&out));
        stamp=ResetStamp(h && in>=sizeof(*h) ? h : nullptr);
        ResetEvent(ResetReceived,stamp,STATUS_SUCCESS);
    }
    const bool filter=life.Message==WDI_SET_RECEIVE_PACKET_FILTER;
    if (filter) GateCommand(GateReceived,0);
    NTSTATUS status=d->Port.Queue(device,CxWinCommand,req);
    if (filter && !NT_SUCCESS(status)) GateCommand(GateQueueFailed,0);
    // The worker can already have returned a successfully queued request.
    LifeRequestEvent(d,LifeQueued,life,status); // req may have been completed
    if (reset) ResetEvent(ResetQueueReturned,stamp,status);
    if (!NT_SUCCESS(status)) {
        LifeComplete(d,req,status,0);
    }
}

// SPDX-License-Identifier: MIT
// Only requests actually delivered to this WiFiCx client are observable.
// One N976N device. Serialize all diagnostic updates with the adapter lock.
struct WDI_STATS_DIAGNOSTIC {
    ULONG Sequence, Format, Received, Queued, Entered, Returned, Active, Peak;
    ULONG NoSlot, ShortBuffer, Closed, BadPort, Unsupported, Stale, LastMessage, Slots;
    ULONG LastEntered, LastStatus, RunLow, RunHigh, LastReturned, LastDelayMs, LastTotalMs, MaxTotalMs;
};
static_assert(sizeof(WDI_STATS_DIAGNOSTIC)==96 && WDI_GET_STATISTICS==34,"WDI statistics ABI");
extern "C" {
volatile WDI_STATS_DIAGNOSTIC gN976nWdiStats;
}

static ULONG StatsMs(ULONGLONG start)
{
    const auto now=KeQueryInterruptTime();
    const auto elapsed=now>=start ? (now-start)/10000 : MAXULONG;
    return elapsed>MAXULONG ? MAXULONG : static_cast<ULONG>(elapsed);
}

static void StatsFinish(WIN_DEV *d,const STATS_PENDING &ticket,bool exhausted)
{
    UINT inBytes=0,outBytes=0;
    auto header=static_cast<WDI_MESSAGE_HEADER *>(
        WifiRequestGetInOutBuffer(ticket.Request,&inBytes,&outBytes));
    NTSTATUS status;
    UINT written=0;
    auto &r=gN976nWdiStats;
    KIRQL irql;
    KeAcquireSpinLock(&d->Lock,&irql);
    ++r.Sequence;
    if (exhausted) {
        ++r.NoSlot;
        status=STATUS_INSUFFICIENT_RESOURCES;
    } else if (!header || inBytes<sizeof(*header) || outBytes<sizeof(*header)) {
        ++r.ShortBuffer;
        status=STATUS_INVALID_BUFFER_SIZE;
    } else if (!ticket.Generation || !d->Adapter || !d->NetRx.Run) {
        ++r.Closed;
        status=STATUS_DEVICE_NOT_READY;
    } else if (ticket.Generation!=d->NetRx.Run) {
        ++r.Stale;
        status=STATUS_DEVICE_NOT_READY;
    } else if (header->PortId==WDI_PORT_ID_ADAPTER || header->PortId!=d->PortId) {
        ++r.BadPort;
        status=STATUS_INVALID_PARAMETER;
    } else {
        // Both per-peer MAC and per-port PHY TLVs are mandatory. Host queue
        // counters cannot account for retries, cipher failures or bad FCS.
        ++r.Unsupported;
        status=STATUS_NOT_SUPPORTED;
        static_assert(sizeof(WDI_MESSAGE_HEADER)==16, "Unexpected WDI header");
        written=sizeof(WDI_MESSAGE_HEADER);
    }
    ++r.Entered;
    r.LastEntered=ticket.Serial;
    r.LastStatus=static_cast<ULONG>(status);
    r.RunLow=static_cast<ULONG>(ticket.Generation);
    r.RunHigh=static_cast<ULONG>(ticket.Generation>>32);
    r.LastDelayMs=StatsMs(ticket.Start);
    ++r.Sequence;
    KeReleaseSpinLock(&d->Lock,irql);

    // Preserve the validated header on unsupported. No access after completion.
    (void)FlRequest(ticket.Request,LossDispatch,(unsigned)status);
    FlComplete(ticket.Request,status,written);

    KeAcquireSpinLock(&d->Lock,&irql);
    ++r.Sequence;
    ++r.Returned;
    --r.Active;
    r.LastReturned=ticket.Serial;
    const ULONG elapsed=StatsMs(ticket.Start);
    r.LastTotalMs=elapsed;
    if (elapsed>r.MaxTotalMs) r.MaxTotalMs=elapsed;
    ++r.Sequence;
    KeReleaseSpinLock(&d->Lock,irql);
}

static EVT_WDF_WORKITEM StatsComplete;
static void StatsComplete(WDFWORKITEM item)
{
    auto d=WinDev(reinterpret_cast<WDFDEVICE>(WdfWorkItemGetParentObject(item)));
    STATS_PENDING ticket{};
    KIRQL irql;
    KeAcquireSpinLock(&d->Lock,&irql);
    for (auto &slot : d->Stats) {
        if (slot.Work==item && slot.Busy) {
            ticket=slot;
            // This invocation owns a private copy before making the work
            // item reusable. KMDF permits another run during this callback.
            slot.Request=nullptr;
            slot.Busy=FALSE;
            break;
        }
    }
    KeReleaseSpinLock(&d->Lock,irql);
    if (ticket.Request) StatsFinish(d,ticket,false);
}

static void StatsInit(WIN_DEV *d)
{
    WDF_WORKITEM_CONFIG config;
    WDF_WORKITEM_CONFIG_INIT(&config,StatsComplete);
    config.AutomaticSerialization=FALSE;
    WDF_OBJECT_ATTRIBUTES attr;
    WDF_OBJECT_ATTRIBUTES_INIT(&attr);
    attr.ParentObject=d->Device;
    ULONG slots=0;
    for (auto &slot : d->Stats) {
        WDFWORKITEM item=nullptr;
        if (!NT_SUCCESS(WdfWorkItemCreate(&config,&attr,&item))) break;
        slot.Work=item;
        ++slots;
    }
    KIRQL irql;
    KeAcquireSpinLock(&d->Lock,&irql);
    ++gN976nWdiStats.Sequence;
    gN976nWdiStats.Format=0x04225354;
    gN976nWdiStats.Slots=slots;
    ++gN976nWdiStats.Sequence;
    KeReleaseSpinLock(&d->Lock,irql);
}

static EVT_WIFI_DEVICE_SEND_COMMAND RouteCommand;
_Use_decl_annotations_
static VOID RouteCommand(WDFDEVICE device,WIFIREQUEST req)
{
    const auto message=WifiRequestGetMessageId(req);
    UINT traceIn=0,traceOut=0;
    auto traceHeader=static_cast<WDI_MESSAGE_HEADER *>(WifiRequestGetInOutBuffer(req,&traceIn,&traceOut));
    FlCommand(device,req,message,traceHeader && traceIn>=sizeof(*traceHeader) ? traceHeader->TransactionId : ~0u);
    if (message!=WDI_GET_STATISTICS) {
        SendCommand(device,req);
        return;
    }
    auto d=WinDev(device);
    auto &r=gN976nWdiStats;
    STATS_PENDING ticket{};
    ticket.Request=req;
    ticket.Start=KeQueryInterruptTime();
    KIRQL irql;
    KeAcquireSpinLock(&d->Lock,&irql);
    ++r.Sequence;
    ticket.Generation=d->NetRx.Run;
    ticket.Serial=++r.Received;
    r.LastMessage=message;
    ++r.Active;
    if (r.Active>r.Peak) r.Peak=r.Active;
    for (auto &slot : d->Stats) {
        if (slot.Work && !slot.Busy) {
            ticket.Work=slot.Work;
            ticket.Busy=TRUE;
            slot=ticket;
            ++r.Queued;
            break;
        }
    }
    ++r.Sequence;
    KeReleaseSpinLock(&d->Lock,irql);
    // Same terminal failure rule as SendCommand on queue refusal. No transfer
    // to WinThread, no waiting, and no access to req after handing ownership off.
    if (ticket.Work) WdfWorkItemEnqueue(ticket.Work);
    else StatsFinish(d,ticket,true);
}

extern "C" NTSTATUS CxWinDeviceInit(PWDFDEVICE_INIT init)
{
    NTSTATUS st=NetDeviceInitConfig(init);
    return NT_SUCCESS(st)?WifiDeviceInitConfig(init):st;
}

extern "C" NTSTATUS CxWinDeviceAdd(WDFDEVICE device,const CX_WIN_PORT *port)
{
    if (!port || !port->Queue || !port->Station || !port->SetRadio || !port->Scan ||
        !port->StopScan || !port->Connect || !port->Disconnect || (port->PskCcmp && !port->Keys) ||
        !port->ConfigureQueues || !port->CreateTx || !port->CreateRx) return STATUS_INVALID_PARAMETER;
    WDF_OBJECT_ATTRIBUTES attr;
    WDF_OBJECT_ATTRIBUTES_INIT_CONTEXT_TYPE(&attr,WIN_DEV);
    PVOID storage;
    NTSTATUS st=WdfObjectAllocateContext(device,&attr,&storage);
    if (st!=STATUS_SUCCESS) return NT_SUCCESS(st)?STATUS_ALREADY_REGISTERED:st;
    auto d=static_cast<WIN_DEV *>(storage);
    KeInitializeSpinLock(&d->Lock);
    d->Device=device;
    LifeInit(d);
    StatsInit(d);
    d->Port=*port;
    N976N_CX_STATION_BACKEND station{d,Station,StationRelease,Configure,port->CreateTx,port->CreateRx};
    st=N976nCxRegisterStation(device,&station,RouteCommand);
    if (NT_SUCCESS(st)) d->Tlv.PeerVersion=WifiDeviceGetOsWdiVersion(device);
    return st;
}

extern "C" NTSTATUS CxWinD0Ready(WDFDEVICE device,ULONGLONG run,const UCHAR mac[6],BOOLEAN on)
{
    auto d=WinDev(device);
    if (!run || !mac || d->Run || (mac[0]&1) ||
        !(mac[0]|mac[1]|mac[2]|mac[3]|mac[4]|mac[5])) return STATUS_INVALID_DEVICE_STATE;
    NTSTATUS st=CxSetCapabilities(device,on,d->Port.PskCcmp);
    if (!NT_SUCCESS(st)) return st;
    FlEvent(device,LossReady,0,0,0);
    LifeEvent(d,LifeReady,0,~0u,0,STATUS_SUCCESS,run);
    ResetLifecycle(ResetReady);
    d->LinkCleanupFailed=FALSE;
    d->Run=run; d->SoftOn=on; d->NextScan=0;
    RtlCopyMemory(d->Mac,mac,6);
    CxMedia(d,FALSE);
    return st;
}

extern "C" VOID CxWinD0Closing(WDFDEVICE device,ULONGLONG run)
{
    auto d=WinDev(device);
    if (!run || d->Run!=run) return;
    KIRQL irql;
    KeAcquireSpinLock(&d->Lock,&irql);
    NetRxBindLocked(d,0);
    KeReleaseSpinLock(&d->Lock,irql);
    d->Filter={};
    d->WdiMaskSeen=d->WdiListSeen=FALSE;
    N976nCxCancelScan(&d->Scan,STATUS_DEVICE_POWER_FAILURE);
    CxFinishEnd(d,&d->ConnectM4,WDI_INDICATION_CONNECT_COMPLETE,STATUS_DEVICE_POWER_FAILURE);
    CxFinishEnd(d,&d->DisconnectM4,d->DisconnectIndication,STATUS_DEVICE_POWER_FAILURE);
    CxFinishEnd(d,&d->ResetM4,WDI_INDICATION_DOT11_RESET_COMPLETE,STATUS_DEVICE_POWER_FAILURE);
    CxFinishEnd(d,&d->RadioOffM4,WDI_INDICATION_SET_RADIO_STATE_COMPLETE,STATUS_DEVICE_POWER_FAILURE);
    CxForgetBss(d);
    CxMedia(d,FALSE);
    d->Run=0; d->SoftOn=d->Authorized=d->Associated=FALSE;
    d->Association=0; d->Pairwise=FALSE;
    WdiLifeBoundary(device,LifeFrontClosed);
    ResetLifecycle(ResetFrontClosed);
}

extern "C" VOID CxWinTick(WDFDEVICE device,ULONGLONG nowMs)
{
    N976nCxScanTick(&WinDev(device)->Scan,nowMs);
}
