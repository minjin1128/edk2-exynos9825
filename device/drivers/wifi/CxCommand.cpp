#include "CxState.h"
#include "RxPath.h"
#include "FirstCx.h"
#define WifiRequestComplete FlComplete
#include "ResetCommand.h"
#undef WifiRequestComplete

static NTSTATUS StartScan(PVOID ctx,ULONGLONG run,USHORT sync,const WDI_SCAN_PARAMETERS *p)
{
    auto d=static_cast<WIN_DEV *>(ctx);
    if(!d->SoftOn || d->Association) return STATUS_DEVICE_BUSY;
    static const UCHAR broadcast[6]={255,255,255,255,255,255};
    if((p->ScanModeParameters.AllowedScanType!=WDI_SCAN_TYPE_AUTO &&
        p->ScanModeParameters.AllowedScanType!=WDI_SCAN_TYPE_PASSIVE_ONLY) ||
       p->ScanModeParameters.ScanRepeatCount!=1 || p->Optional.VendorIEs_IsPresent ||
       p->BandChannelList.ElementCount || p->SixGHzBandChannelList.ElementCount ||
       RtlCompareMemory(p->BSSID.Address,broadcast,6)!=6) return STATUS_NOT_SUPPORTED;
    for(ULONG i=0;i<p->SSIDList.ElementCount;++i)
        if(p->SSIDList.pElements[i].ElementCount) return STATUS_NOT_SUPPORTED;
    return d->Port.Scan(d->Device,run,sync);
}

static NTSTATUS StopScan(PVOID ctx,ULONGLONG run,USHORT sync)
{
    auto d=static_cast<WIN_DEV *>(ctx);
    return d->Port.StopScan(d->Device,run,sync);
}

static void Radio(WIN_DEV *d,WIFIREQUEST request,const WDI_MESSAGE_HEADER *h,const UCHAR *bytes,ULONG length)
{
    WDI_SET_RADIO_STATE_PARAMETERS p{};
    if(ParseWdiTaskSetRadioState(length,bytes,&d->Tlv,&p)!=NDIS_STATUS_SUCCESS) {
        FlComplete(request,STATUS_INVALID_PARAMETER,sizeof(*h)); return;
    }
    const BOOLEAN on=p.SoftwareRadioState!=0;
    CleanupParsedWdiTaskSetRadioState(&p);
    if(d->RadioOffM4) { FlComplete(request,STATUS_DEVICE_BUSY,sizeof(*h)); return; }
    WDFMEMORY end=nullptr;
    auto st=CxPrepareEnd(d,h,&end);
    FlComplete(request,st,sizeof(*h));
    if(!NT_SUCCESS(st)) return;
    if(!on) {
        N976nCxCancelScan(&d->Scan,STATUS_CANCELLED);
        if(d->Association) {
            d->RadioOffM4=end;
            st=d->Port.Disconnect(d->Device,d->Run,d->Association);
            if(!NT_SUCCESS(st)) CxFinishEnd(d,&d->RadioOffM4,WDI_INDICATION_SET_RADIO_STATE_COMPLETE,st);
            return;
        }
    }
    CxApplyRadio(d,on,&end);
}

VOID CxApplyRadio(WIN_DEV *d,BOOLEAN on,WDFMEMORY *end)
{
    auto st=d->Port.SetRadio(d->Device,on);
    if(NT_SUCCESS(st)) {
        d->SoftOn=on;
        WDI_INDICATION_RADIO_STATUS_PARAMETERS state{};
        state.RadioState.HardwareState=TRUE;
        state.RadioState.SoftwareState=on;
        UCHAR *out=nullptr; ULONG n=0;
        if(GenerateWdiIndicationRadioStatus(&state,sizeof(WDI_MESSAGE_HEADER),&d->Tlv,&n,&out)==NDIS_STATUS_SUCCESS) {
            st=CxSend(d,WDI_INDICATION_RADIO_STATUS,out,n,STATUS_SUCCESS);
            FreeGenerated(out);
        } else st=STATUS_DATA_ERROR;
    }
    CxFinishEnd(d,end,WDI_INDICATION_SET_RADIO_STATE_COMPLETE,st);
}

static NTSTATUS Abort(WIN_DEV *d,const UCHAR *bytes,ULONG length)
{
    WDI_TASK_ABORT_PARAMETERS p{};
    if(ParseWdiAbortTask(length,bytes,&d->Tlv,&p)!=NDIS_STATUS_SUCCESS) return STATUS_INVALID_PARAMETER;
    const auto arg=p.CancelParameters;
    CleanupParsedWdiAbortTask(&p);
    if(N976nCxAbortScanRequest(&d->Scan,arg.OriginalPortId,arg.OriginalTaskOID,arg.OriginalTransactionId))
        return STATUS_SUCCESS;
    if(arg.OriginalTaskOID==OID_WDI_TASK_CONNECT && d->ConnectM4) {
        const auto h=static_cast<WDI_MESSAGE_HEADER *>(WdfMemoryGetBuffer(d->ConnectM4,nullptr));
        if(h->TransactionId==arg.OriginalTransactionId && h->PortId==arg.OriginalPortId) {
            d->AbortConnect=TRUE;
            return d->Port.Disconnect(d->Device,d->Run,d->Association);
        }
    }
    return STATUS_SUCCESS; // target generation already retired; no live task was changed
}

static NTSTATUS ConfigureAdapter(WIN_DEV *d,const UCHAR *bytes,ULONG length)
{
    WDI_SET_FIRMWARE_CONFIGURATION_PARAMETERS p{};
    if(ParseWdiSetAdapterConfiguration(length,bytes,&d->Tlv,&p)!=NDIS_STATUS_SUCCESS)
        return STATUS_INVALID_PARAMETER;
    // No WFD or NLO offloads are advertised. A requested MAC or prohibited band
    // must be enforced for this station; never accept an unapplied override.
    const bool supported=(!p.Optional.MacAddress_IsPresent || RtlCompareMemory(d->Mac,p.MacAddress.Address,6)==6) &&
        !p.DisallowedBandList.ElementCount;
    CleanupParsedWdiSetAdapterConfiguration(&p);
    return supported?STATUS_SUCCESS:STATUS_NOT_SUPPORTED;
}


static NTSTATUS SetFilter(WIN_DEV *d,USHORT id,const UCHAR *bytes,ULONG len)
{
    if(id==WDI_SET_RECEIVE_PACKET_FILTER) {
        WDI_SET_RECEIVE_PACKET_FILTER_PARAMETERS p{};
        if(ParseWdiSetReceivePacketFilter(len,bytes,&d->Tlv,&p)!=NDIS_STATUS_SUCCESS) {
            GateCommand(GateParseFailed,0); return STATUS_INVALID_PARAMETER;
        }
        const ULONG mask=p.PacketFilterType;
        CleanupParsedWdiSetReceivePacketFilter(&p);
        if(mask&~static_cast<ULONG>(CxFilterMask)) {
            GateCommand(GateUnsupported,mask); return STATUS_NOT_SUPPORTED;
        }
        d->Filter.PacketMask=mask; d->WdiMaskSeen=TRUE;
        GateCommand(GateApplied,mask);
    } else if(id==WDI_SET_MULTICAST_LIST) {
        WDI_SET_MULTICAST_LIST_PARAMETERS p{};
        if(ParseWdiSetMulticastList(len,bytes,&d->Tlv,&p)!=NDIS_STATUS_SUCCESS) return STATUS_INVALID_PARAMETER;
        const ULONG count=p.MulticastList.ElementCount;
        bool ok=count<=CxMaxMulticast;
        for(ULONG i=0;ok && i<count;++i) ok=(p.MulticastList.pElements[i].Address[0]&1)!=0;
        if(ok) {
            for(ULONG i=0;i<count;++i) RtlCopyMemory(d->Filter.Multicast[i],p.MulticastList.pElements[i].Address,6);
            d->Filter.Count=count; d->WdiListSeen=TRUE;
        }
        CleanupParsedWdiSetMulticastList(&p);
        if(!ok) return STATUS_NOT_SUPPORTED;
    } else {
        WDI_SET_PRIVACY_EXEMPTION_LIST_PARAMETERS p{};
        if(ParseWdiSetPrivacyExemptionList(len,bytes,&d->Tlv,&p)!=NDIS_STATUS_SUCCESS) return STATUS_INVALID_PARAMETER;
        UCHAR always=0,withoutKey=0;
        bool ok=true;
        for(ULONG i=0;i<p.PrivacyExemptionEntry.ElementCount && ok;++i) {
            const auto &e=p.PrivacyExemptionEntry.pElements[i];
            if(e.ExemptionActionType==WDI_EXEMPT_NO_EXEMPTION) continue;
            if(RtlUshortByteSwap(e.EtherType)!=0x888e ||
               e.ExemptionPacketType<WDI_EXEMPT_PACKET_TYPE_UNICAST || e.ExemptionPacketType>WDI_EXEMPT_PACKET_TYPE_BOTH) ok=false;
            else if(e.ExemptionActionType==WDI_EXEMPT_ALWAYS) always|=static_cast<UCHAR>(e.ExemptionPacketType);
            else if(e.ExemptionActionType==WDI_EXEMPT_ON_KEY_MAPPING_KEY_UNAVAILABLE) withoutKey|=static_cast<UCHAR>(e.ExemptionPacketType);
            else ok=false;
        }
        CleanupParsedWdiSetPrivacyExemptionList(&p);
        if(!ok) return STATUS_NOT_SUPPORTED;
        d->Filter.EapolAlways=always; d->Filter.EapolWithoutKey=withoutKey; GateCommand(GatePrivacy,0);
    }
    return STATUS_SUCCESS;
}

// Called by the serial RX worker. No NetCx pointers survive the callback.
// The lock protects only the snapshot. Compare and deliver outside it.
static void EffectiveFilter(WIN_DEV *d, CX_RX_FILTER *out)
{
    CX_NET_RECEIVE net;
    KIRQL irql;
    KeAcquireSpinLock(&d->Lock,&irql);
    net=d->NetRx;
    KeReleaseSpinLock(&d->Lock,irql);
    *out=d->Filter;
    if (!net.Run || net.Run!=d->Run) { out->PacketMask=0; return; }
    if (!net.Seen) return; // Original WDI policy, initially zero.
    const auto &p=net.Policy;
    out->PacketMask=d->WdiMaskSeen ? p.PacketMask & d->Filter.PacketMask : p.PacketMask;
    out->Count=0;
    if (!(out->PacketMask & CxFilterMulticast) || (out->PacketMask & CxFilterAllMulticast)) return;
    // If both lists were supplied, never extend either list.
    for (unsigned i=0;i<p.Count;++i) {
        bool ok=!d->WdiListSeen;
        for (unsigned j=0;!ok && j<d->Filter.Count;++j)
            ok=RtlEqualMemory(p.Multicast[i],d->Filter.Multicast[j],6)!=0;
        if (ok) {
            RtlCopyMemory(out->Multicast[out->Count],p.Multicast[i],6);
            ++out->Count;
        }
    }
}
extern "C" unsigned GateSample(void *device)
{
    auto d=WinDev(static_cast<WDFDEVICE>(device));
    CX_RX_FILTER f; EffectiveFilter(d,&f);
    return (f.PacketMask&15u) | ((unsigned)f.EapolAlways<<4) |
        ((unsigned)f.EapolWithoutKey<<6) | (d->Associated?256u:0u) |
        (d->Authorized?512u:0u) | (d->Pairwise?1024u:0u) |
        (d->Profile==WinLinkPskCcmp?2048u:0u);
}
extern "C" unsigned CxWinRxResult(WDFDEVICE dev,ULONGLONG run,ULONGLONG assoc,const UCHAR *eth,USHORT length)
{
    auto d=WinDev(dev);
    if(!run || d->Run!=run) return GateCxRun;
    if(!assoc || d->Association!=assoc) return GateCxAssociation;
    if(!d->Associated) return GateCxNotJoined;
    CX_RX_FILTER effective; EffectiveFilter(d,&effective);
    return CxFilterResult(&effective,d->Mac,d->Peer,d->Profile==WinLinkPskCcmp,d->Authorized,d->Pairwise,eth,length);
}

VOID CxWinCommand(WDFDEVICE dev,PVOID context,NTSTATUS dispatch)
{
    auto d=WinDev(dev);
    auto req=static_cast<WIFIREQUEST>(context);
    const auto id=WifiRequestGetMessageId(req);
    (void)FlRequest(req,LossDispatch,(unsigned)dispatch);
    LifeRequestEvent(d,LifeDispatch,LifeRequest(d,req),dispatch);
    const bool reset=id==WDI_TASK_DOT11_RESET;
    UINT in=0,out=0;
    auto h=static_cast<WDI_MESSAGE_HEADER *>(WifiRequestGetInOutBuffer(req,&in,&out));
    if (reset) ResetEvent(NT_SUCCESS(dispatch) && d->Run ? ResetDispatch : ResetDrain,
                          ResetStamp(h && in>=sizeof(*h) ? h : nullptr),dispatch);
    auto reject=[&](NTSTATUS status,UINT written) {
        if(id==WDI_SET_RECEIVE_PACKET_FILTER) GateCommand(GateDispatchFailed,0);
        LifeComplete(d,req,status,written);
    };
    if(!NT_SUCCESS(dispatch) || !d->Run) {
        reject(NT_SUCCESS(dispatch)?STATUS_DEVICE_NOT_READY:dispatch,0); return;
    }
    if(!h || in<sizeof(*h) || out<sizeof(*h)) { reject(STATUS_INVALID_BUFFER_SIZE,0); return; }
    if(h->PortId!=WDI_PORT_ID_ADAPTER && h->PortId!=d->PortId) {
        reject(STATUS_INVALID_PARAMETER,sizeof(*h)); return;
    }
    auto bytes=reinterpret_cast<const UCHAR *>(h+1);
    ULONG length=in-sizeof(*h);
    NTSTATUS st=STATUS_NOT_SUPPORTED;
    switch(id) {
    case WDI_SET_RECEIVE_PACKET_FILTER: case WDI_SET_MULTICAST_LIST: case WDI_SET_PRIVACY_EXEMPTION_LIST:
        st=SetFilter(d,id,bytes,length); break;
    case WDI_SET_ADAPTER_CONFIGURATION: st=ConfigureAdapter(d,bytes,length); break;
    case WDI_TASK_SET_RADIO_STATE: Radio(d,req,h,bytes,length); return;
    case WDI_TASK_SCAN:
        if(d->NextScan==MAXUSHORT) { st=STATUS_INTEGER_OVERFLOW; break; }
        N976nCxBeginScan(&d->Scan,dev,req,&d->Tlv,{d,StartScan,StopScan},d->Run,++d->NextScan,20000,
                         KeQueryInterruptTime()/10000);
        return;
    case WDI_TASK_CONNECT: CxConnectTask(d,req,h,bytes,length); return;
    case WDI_TASK_DISCONNECT: {
        WDI_TASK_DISCONNECT_PARAMETERS p{};
        if(ParseWdiTaskDisconnect(length,bytes,&d->Tlv,&p)!=NDIS_STATUS_SUCCESS) {st=STATUS_INVALID_PARAMETER;break;}
        bool peer=!d->Association || RtlCompareMemory(d->Peer,p.DisconnectParameters.MacAddress.Address,6)==6;
        CleanupParsedWdiTaskDisconnect(&p);
        if(!peer) {st=STATUS_INVALID_PARAMETER;break;}
        CxDisconnectTask(d,req,h,WDI_INDICATION_DISCONNECT_COMPLETE); return;
    }
    case WDI_TASK_DOT11_RESET: {
        WDI_TASK_DOT11_RESET_PARAMETERS p{};
        if(ParseWdiTaskDot11Reset(length,bytes,&d->Tlv,&p)!=NDIS_STATUS_SUCCESS) {st=STATUS_INVALID_PARAMETER;break;}
        bool supported=!p.Optional.ResetMloLinkMACAddresses_IsPresent &&
            (!p.Optional.ResetMACAddress_IsPresent || RtlCompareMemory(p.ResetMACAddress.Address,d->Mac,6)==6);
        const bool defaultMib=p.Dot11ResetParameters.SetDefaultMIB!=0;
        CleanupParsedWdiTaskDot11Reset(&p);
        if(!supported) break;
        if(d->LinkCleanupFailed) { st=STATUS_DEVICE_POWER_FAILURE; break; }
        st=CxPrepareEnd(d,h,&d->ResetM4);
        LifeComplete(d,req,st,sizeof(*h));
        if(!NT_SUCCESS(st)) return;
        // The accepted task owns its completion independently of CONNECT/DISCONNECT.
        N976nCxCancelScan(&d->Scan,STATUS_CANCELLED);
        CxForgetBss(d);
        if(defaultMib) { d->Filter={}; GateCommand(GateCleared,0); }
        if(!d->Association) {
            CxFinishEnd(d,&d->ResetM4,WDI_INDICATION_DOT11_RESET_COMPLETE,STATUS_SUCCESS);
        } else {
            st=d->Port.Disconnect(dev,d->Run,d->Association);
            if(!NT_SUCCESS(st)) CxFinishEnd(d,&d->ResetM4,WDI_INDICATION_DOT11_RESET_COMPLETE,st);
        }
        return;
    }
    case WDI_ABORT_TASK: st=Abort(d,bytes,length); break;
    case WDI_SET_FLUSH_BSS_ENTRY:
        CxForgetBss(d); st=STATUS_SUCCESS; break;
    case WDI_SET_ADD_CIPHER_KEYS: case WDI_SET_DELETE_CIPHER_KEYS:
        st=CxWinKeys(d,id==WDI_SET_ADD_CIPHER_KEYS,bytes,length);break;
    }
    reject(st,sizeof(*h));
}
