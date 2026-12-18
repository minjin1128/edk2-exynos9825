// Association indication layout adapted from Exynos9820WlanCx/CxConnect.cpp (LICENSE-9820.txt).
#include "CxState.h"
#include "FirstCx.h"
#define WifiRequestComplete FlComplete
#include "ResetCommand.h"
#undef WifiRequestComplete
#include "CxConnectPolicy.h"

static bool Matches(const UCHAR *a,const UCHAR *b,SIZE_T bytes)
{
    return RtlCompareMemory(a,b,bytes)==bytes;
}

VOID CxForgetBss(WIN_DEV *d)
{
    for(auto &b:d->Bss) {
        if(b.Ies) ExFreePoolWithTag(b.Ies,WinPoolTag);
        b={};
    }
}

static VOID CacheBss(WIN_DEV *d,const N976N_ESCAN_BSS &b)
{
    WIN_BSS *slot=&d->Bss[0];
    for(auto &old:d->Bss) {
        if(old.Seen && Matches(old.Peer,b.Bssid,6)) { slot=&old; break; }
        if(!old.Seen || (slot->Seen && old.Seen<slot->Seen)) slot=&old;
    }
    UCHAR *ies=nullptr;
    if(!b.IesMalformed && b.IesLength && b.IesLength<=MAXUSHORT) {
        ies=static_cast<UCHAR *>(ExAllocatePool2(POOL_FLAG_NON_PAGED,b.IesLength,WinPoolTag));
        if(ies) RtlCopyMemory(ies,b.Ies,b.IesLength);
    }
    if(slot->Ies) ExFreePoolWithTag(slot->Ies,WinPoolTag);
    *slot={};
    slot->Seen=++d->Observations;
    slot->SignalRun=d->Run;
    slot->Sample100ns=KeQueryInterruptTime();
    slot->RssiDbm=b.RssiDbm;
    slot->Length=b.SsidLength;
    RtlCopyMemory(slot->Ssid,b.Ssid,b.SsidLength);
    RtlCopyMemory(slot->Peer,b.Bssid,6);
    slot->Channel=b.ControlChannel;
    if(!slot->Channel && (b.Chanspec&0x3800)==0x1000) slot->Channel=static_cast<UCHAR>(b.Chanspec);
    slot->Chanspec=b.Chanspec; slot->Capability=b.Capability; slot->BeaconPeriod=b.BeaconPeriod;
    slot->Ies=ies; slot->IeLength=ies?static_cast<USHORT>(b.IesLength):0;
}

extern "C" VOID CxWinScanEvent(WDFDEVICE dev,ULONGLONG run,const UCHAR *bytes,ULONG length)
{
    auto d=WinDev(dev);
    if(!run || d->Run!=run || d->Scan.Run!=run || !d->Scan.Completion) return;
    N976N_ESCAN_EVENT event{};
    if(N976nDecodeEscanEvent(bytes,length,d->Scan.SyncId,&event)==N976nEscanOk) CacheBss(d,event.Bss);
    N976nCxScanEvent(&d->Scan,run,bytes,length,KeQueryInterruptTime()/10000);
}

template<class T> static bool Contains(const ArrayOfElements<T> &list,T sought)
{
    if (!list.pElements) return false;
    for (ULONG i=0;i<list.ElementCount;++i)
        if (list.pElements[i]==sought) return true;
    return false;
}

static bool Listed(const WDI_ADDRESS_LIST_CONTAINER &list,const UCHAR *peer,bool acceptBroadcast)
{
    static const UCHAR broadcast[]={255,255,255,255,255,255};
    for (ULONG i=0;i<list.ElementCount;++i) {
        auto address=list.pElements[i].Address;
        if (Matches(address,peer,6) || (acceptBroadcast && Matches(address,broadcast,6))) return true;
    }
    return false;
}

// The advertised 20 MHz primary channels in Capabilities.cpp, encoded like
// Samsung KOR12 wl_freq_to_chanspec for a targeted join (wl_cfg80211.c).
static USHORT PrimaryChanspec(WDI_BAND_ID band,ULONG channel)
{
    if (band==WDI_BAND_ID_2400 && channel>=1 && channel<=13)
        return static_cast<USHORT>(0x1000 | channel);
    if (band==WDI_BAND_ID_5000 &&
        ((((channel>=36 && channel<=64) || (channel>=100 && channel<=144)) && channel%4==0) ||
         (channel>=149 && channel<=165 && (channel-149)%4==0)))
        return static_cast<USHORT>(0xd000 | channel);
    return 0;
}

static bool MergeSsid(WIN_LINK_TARGET &target,const UCHAR *value,ULONG length)
{
    if (length>sizeof(target.Ssid) || (length && !value)) return false;
    ULONG i=0;
    while (i<length && !value[i]) ++i;
    if (i==length) return true; // A hidden beacon supplies no name.
    if (target.SsidLength) return length==target.SsidLength && Matches(target.Ssid,value,length);
    RtlCopyMemory(target.Ssid,value,length);
    target.SsidLength=static_cast<UCHAR>(length);
    return true;
}

// Every observation must independently admit the same security profile. Do not
// splice an RSN IE, SSID or capability bit from an incompatible observation.
static bool MergeIes(WIN_LINK_TARGET &target,USHORT capability,const UCHAR *ies,USHORT length,
                     UCHAR channel,bool requireSsidElement)
{
    const auto profile=WinLinkAdvertisedProfile(capability,ies,length);
    if (profile==WinLinkUnsupportedProfile || (target.BeaconIes && profile!=target.Profile)) return false;

    bool sawSsid=false;
    ULONG offset=0;
    while (offset<length) {
        if (length-offset<2) return false;
        UCHAR id=ies[offset], size=ies[offset+1];
        offset+=2;
        if (size>length-offset) return false;
        if (id==0) {
            if (sawSsid || !MergeSsid(target,ies+offset,size)) return false;
            sawSsid=true;
        }
        if ((id==3 && (size!=1 || ies[offset]!=channel)) ||
            (id==61 && (size!=22 || ies[offset]!=channel))) return false;
        offset+=size;
    }
    if (requireSsidElement && !sawSsid) return false;
    if (!target.BeaconIes) {
        target.Capability=capability;
        target.Profile=profile;
        target.BeaconIes=ies;
        target.BeaconBytes=length;
    }
    return true;
}

static bool MergeFrame(WIN_LINK_TARGET &target,const ArrayOfElements<UCHAR> &frame,UCHAR channel)
{
    constexpr ULONG fixed=12; // CxEscan.cpp emits TSF, interval, capabilities, then IEs (no MAC header).
    if (!frame.ElementCount) return true; // The host may have received only one frame type.
    if (!frame.pElements || frame.ElementCount<=fixed || frame.ElementCount>MAXUSHORT) return false;
    const auto bytes=frame.pElements;
    USHORT capability=static_cast<USHORT>(bytes[10] | (bytes[11]<<8));
    return MergeIes(target,capability,bytes+fixed,static_cast<USHORT>(frame.ElementCount-fixed),channel,true);
}

static bool AllowedSsid(const WDI_CONNECT_PARAMETERS_CONTAINER &p,const WIN_LINK_TARGET &target)
{
    if (!target.SsidLength || !p.SSIDList.pElements) return false;
    for (ULONG i=0;i<p.SSIDList.ElementCount;++i) {
        const auto &s=p.SSIDList.pElements[i];
        if (s.pElements && s.ElementCount==target.SsidLength && Matches(target.Ssid,s.pElements,s.ElementCount))
            return true;
    }
    return false;
}

static bool Select(WIN_DEV *d,const WDI_TASK_CONNECT_PARAMETERS &p,WIN_LINK_TARGET &target,UCHAR &channel)
{
    const auto &c=p.ConnectParameters;
    if (c.ConnectionSettings.RoamRequest || c.ConnectionSettings.MFPEnabled || c.ConnectionSettings.IsFIPSConnection ||
        c.ConnectionSettings.HostFIPSModeEnabled || c.ConnectionSettings.MloConnectionSupported ||
        c.Optional.HESSIDInfo_IsPresent || c.Optional.OWEDHIE_IsPresent ||
        c.Optional.AssociationRequestVendorIE_IsPresent || c.Optional.ActivePhyTypeList_IsPresent ||
        !p.PreferredBSSEntryList.pElements || (c.AllowedBSSIDs.ElementCount && !c.AllowedBSSIDs.pElements) ||
        (c.DisallowedBSSIDs.ElementCount && !c.DisallowedBSSIDs.pElements) ||
        (c.UnavailableBandList.ElementCount && !c.UnavailableBandList.pElements)) return false;
    const bool psk=d->Port.PskCcmp && Contains(c.AuthenticationAlgorithms,WDI_AUTH_ALGO_RSNA_PSK) &&
        Contains(c.UnicastCipherAlgorithms,WDI_CIPHER_ALGO_CCMP) &&
        Contains(c.MulticastCipherAlgorithms,WDI_CIPHER_ALGO_CCMP) && RsnaAllowsPskCcmp(c);
    const bool open=Contains(c.AuthenticationAlgorithms,WDI_AUTH_ALGO_80211_OPEN) &&
        Contains(c.UnicastCipherAlgorithms,WDI_CIPHER_ALGO_NONE) &&
        Contains(c.MulticastCipherAlgorithms,WDI_CIPHER_ALGO_NONE) && !c.ConnectionSettings.ExcludeUnencrypted;
    for (ULONG i=0;i<p.PreferredBSSEntryList.ElementCount;++i) {
        const auto &entry=p.PreferredBSSEntryList.pElements[i];
        if (entry.Optional.PMKID_IsPresent || entry.Optional.AssociationRequestVendorIE_IsPresent ||
            entry.Optional.FTInitialAssocParameters_IsPresent || entry.Optional.FTReAssocParameters_IsPresent) continue;
        const auto peer=entry.BSSID.Address;
        const auto band=entry.ChannelInfo.BandId;
        const auto chanspec=PrimaryChanspec(band,entry.ChannelInfo.ChannelNumber);
        if (!chanspec || Contains(c.UnavailableBandList,band) || Listed(c.DisallowedBSSIDs,peer,false) ||
            (c.AllowedBSSIDs.ElementCount && !Listed(c.AllowedBSSIDs,peer,true))) continue;

        WIN_LINK_TARGET candidate{};
        const auto primary=static_cast<UCHAR>(entry.ChannelInfo.ChannelNumber);
        candidate.Chanspec=chanspec;
        RtlCopyMemory(candidate.Bssid,peer,sizeof(candidate.Bssid));
        if ((entry.Optional.ProbeResponseFrame_IsPresent && !MergeFrame(candidate,entry.ProbeResponseFrame,primary)) ||
            (entry.Optional.BeaconFrame_IsPresent && !MergeFrame(candidate,entry.BeaconFrame,primary))) continue;

        const WIN_BSS *cached=nullptr;
        for (const auto &b:d->Bss) {
            if (b.Seen && Matches(b.Peer,peer,6)) { cached=&b; break; }
        }
        if (cached) {
            if (!cached->Chanspec || cached->Channel!=primary || ((cached->Chanspec ^ chanspec)&0xc000) ||
                !MergeSsid(candidate,cached->Ssid,cached->Length) ||
                !MergeIes(candidate,cached->Capability,cached->Ies,cached->IeLength,primary,false)) continue;
            candidate.Chanspec=cached->Chanspec;
        }
        if (!AllowedSsid(c,candidate) || (candidate.Profile==WinLinkPskCcmp ? !psk : !open) ||
            !WinLinkTargetAllowed(&candidate)) continue;
        target=candidate;
        channel=primary;
        return true;
    }
    return false;
}

VOID CxConnectTask(WIN_DEV *d,WIFIREQUEST request,const WDI_MESSAGE_HEADER *h,const UCHAR *bytes,ULONG length)
{
    if(d->Association || d->ConnectM4 || !d->SoftOn) {
        LifeComplete(d,request,STATUS_DEVICE_BUSY,sizeof(*h)); return;
    }
    WDI_TASK_CONNECT_PARAMETERS p{};
    if(ParseWdiTaskConnect(length,bytes,&d->Tlv,&p)!=NDIS_STATUS_SUCCESS) {
        LifeComplete(d,request,STATUS_INVALID_PARAMETER,sizeof(*h)); return;
    }
    WIN_LINK_TARGET target{};
    UCHAR channel=0;
    UCHAR *ownedIes=nullptr;
    NTSTATUS st=STATUS_NOT_SUPPORTED;
    if (d->NextAssociation!=MAXULONGLONG && Select(d,p,target,channel)) {
        // Both the parsed TLVs and the request buffer can disappear before the
        // firmware call. Keep only the selected IE bytes across cleanup and M3.
        ownedIes=static_cast<UCHAR *>(ExAllocatePool2(POOL_FLAG_NON_PAGED,target.BeaconBytes,WinPoolTag));
        if (ownedIes) {
            RtlCopyMemory(ownedIes,target.BeaconIes,target.BeaconBytes);
            target.BeaconIes=ownedIes;
            st=CxPrepareEnd(d,h,&d->ConnectM4);
        } else st=STATUS_INSUFFICIENT_RESOURCES;
    }
    CleanupParsedWdiTaskConnect(&p);
    if (!NT_SUCCESS(st)) {
        if (ownedIes) ExFreePoolWithTag(ownedIes,WinPoolTag);
        LifeComplete(d,request,st,sizeof(*h)); return;
    }
    d->Association=++d->NextAssociation;
    LifeEvent(d,LifeJoinOwner,WDI_TASK_CONNECT,h->PortId,h->TransactionId,
              STATUS_SUCCESS,d->Association);
    d->AbortConnect=FALSE; d->Pairwise=FALSE;
    RtlCopyMemory(d->Peer,target.Bssid,6);
    d->Channel=channel; d->Profile=target.Profile;
    LifeComplete(d,request,STATUS_SUCCESS,sizeof(*h));
    st=d->Port.Connect(d->Device,d->Run,d->Association,&target);
    ExFreePoolWithTag(ownedIes,WinPoolTag); // WinLinkConnect consumes the target synchronously.
    if(!NT_SUCCESS(st) && d->ConnectM4) {
        CxFinishEnd(d,&d->ConnectM4,WDI_INDICATION_CONNECT_COMPLETE,st);
        d->Association=0;
    }
}

VOID CxDisconnectTask(WIN_DEV *d,WIFIREQUEST request,const WDI_MESSAGE_HEADER *h,USHORT indication)
{
    auto st=CxPrepareEnd(d,h,&d->DisconnectM4);
    LifeComplete(d,request,st,sizeof(*h));
    if(!NT_SUCCESS(st)) return;
    d->DisconnectIndication=indication;
    if(!d->Association) {
        // A retired association can still have an unconfirmed cleanup in this D0.
        CxFinishEnd(d,&d->DisconnectM4,indication,d->LinkCleanupFailed?
                    STATUS_DEVICE_POWER_FAILURE:STATUS_SUCCESS);
        return;
    }
    st=d->Port.Disconnect(d->Device,d->Run,d->Association);
    if(!NT_SUCCESS(st)) CxFinishEnd(d,&d->DisconnectM4,indication,st);
}

static NTSTATUS AssocResult(WIN_DEV *d,const WIN_LINK_ASSOC *bodies,BOOLEAN success)
{
    if(success && (!bodies || bodies->RequestBytes<(bodies->Reassociation?10:4) ||
       bodies->ResponseBytes<6 || bodies->Response[2] || bodies->Response[3] ||
       bodies->RequestBytes>sizeof(bodies->Request) || bodies->ResponseBytes>sizeof(bodies->Response)))
        return STATUS_DATA_ERROR;
    WDI_INDICATION_ASSOCIATION_RESULT_LIST payload{};
    WDI_ASSOCIATION_RESULT_CONTAINER a{};
    RtlCopyMemory(a.BSSID.Address,d->Peer,6);
    auto &r=a.AssociationResultParameters;
    r.AssociationStatus=success?WDI_ASSOC_STATUS_SUCCESS:WDI_ASSOC_STATUS_FAILURE;
    r.ReAssociation=success && bodies->Reassociation;
    r.BandID=d->Channel>14?WDI_BAND_ID_5000:WDI_BAND_ID_2400;
    r.DSInfo=WDI_DS_UNKNOWN;
    r.AuthAlgorithm=d->Profile==WinLinkPskCcmp?WDI_AUTH_ALGO_RSNA_PSK:WDI_AUTH_ALGO_80211_OPEN;
    r.MulticastDataCipherAlgorithm=r.UnicastCipherAlgorithm=d->Profile==WinLinkPskCcmp?WDI_CIPHER_ALGO_CCMP:WDI_CIPHER_ALGO_NONE;
    r.MulticastMgmtCipherAlgorithm=WDI_CIPHER_ALGO_NONE;
    r.PortAuthorized=success && d->Profile==WinLinkOpen;
    WDI_PHY_TYPE phy=d->Channel>14?WDI_PHY_TYPE_OFDM:WDI_PHY_TYPE_ERP;
    if(success) {
        for(unsigned off=6;off+2<=bodies->ResponseBytes;) {
            UCHAR id=bodies->Response[off], len=bodies->Response[off+1];
            if(off+2u+len>bodies->ResponseBytes) return STATUS_DATA_ERROR;
            if(id==191) phy=WDI_PHY_TYPE_VHT;
            else if(id==45 && phy!=WDI_PHY_TYPE_VHT) phy=WDI_PHY_TYPE_HT;
            off+=2u+len;
        }
        a.Optional.AssociationRequestFrame_IsPresent=a.Optional.AssociationResponseFrame_IsPresent=1;
        a.AssociationRequestFrame.SimpleAssign(const_cast<UCHAR *>(bodies->Request),bodies->RequestBytes);
        a.AssociationResponseFrame.SimpleAssign(const_cast<UCHAR *>(bodies->Response),bodies->ResponseBytes);
    }
    a.ActivePhyTypeList.SimpleAssign(&phy,1);
    payload.AssociationResults.SimpleAssign(&a,1);
    UINT8 *out=nullptr; ULONG length=0;
    auto ns=GenerateWdiIndicationAssociationResult(&payload,sizeof(WDI_MESSAGE_HEADER),&d->Tlv,&length,&out);
    auto st=ns==NDIS_STATUS_SUCCESS?CxSend(d,WDI_INDICATION_ASSOCIATION_RESULT,out,length,STATUS_SUCCESS):STATUS_DATA_ERROR;
    if(out) FreeGenerated(out);
    return st;
}

// SPDX-License-Identifier: MIT
// Adapted from Exynos9820WlanCx/CxConnect.cpp, CxIndicateLinkState (LICENSE-9820.txt).
// One serialized station worker. This record never holds addresses or packets.
struct RX_LINK_QUALITY {
    LONG Sequence;
    ULONG Format, Attempts, Indicated, NoSample, Suppressed, Failed;
    ULONG LastStatus, LastQuality, LastAgeMs, PeerVersion, AssociationLow;
};
static_assert(sizeof(RX_LINK_QUALITY)==48, "link receipt");
extern "C" {
    volatile RX_LINK_QUALITY gN976nRxLinkQuality;
}

static NTSTATUS SendStationQuality(WIN_DEV *d,ULONG version,LONG rssi,ULONG tx,ULONG rx,ULONG &quality)
{
    NTSTATUS status;
    quality=static_cast<ULONG>(rssi<=-100 ? 0 : rssi>=-50 ? 100 : 2*(rssi+100));
    WDI_INDICATION_LINK_STATE_CHANGE_PARAMETERS message{};
    auto &state=message.LinkStateChangeParameters;
    RtlCopyMemory(state.PeerMACAddress.Address,d->Peer,6);
    state.LinkQuality=static_cast<UINT8>(quality);
    state.TxLinkSpeed=tx; state.RxLinkSpeed=rx;
    WDI_LINK_INFO_CONTAINER single{};
    if (version>=WDI_VERSION_2_0_3) {
        RtlCopyMemory(single.LocalLinkMACAddress.Address,d->Mac,6);
        RtlCopyMemory(single.PeerLinkMACAddress.Address,d->Peer,6);
        single.ChannelNumber=d->Channel;
        single.BandId=d->Channel>14 ? WDI_BAND_ID_5000 : WDI_BAND_ID_2400;
        single.RSSI=rssi;
        message.LinkInfo.SimpleAssign(&single,1);
    }
    UINT8 *out=nullptr;
    ULONG length=0;
    const auto generated=GenerateWdiIndicationLinkStateChange(
        &message,sizeof(WDI_MESSAGE_HEADER),&d->Tlv,&length,&out);
    status=generated==NDIS_STATUS_SUCCESS ?
        CxSend(d,WDI_INDICATION_LINK_STATE_CHANGE,out,length,STATUS_SUCCESS) : STATUS_DATA_ERROR;
    if (out) FreeGenerated(out);
    return status;
}

static VOID CxIndicateLink(WIN_DEV *d, ULONGLONG run, ULONGLONG association,
                           const UCHAR peer[6])
{
    // This callback is inside a successful CONNECT, after CxMedia and before M4.
    // Only a fresh scan result for the same peer/channel and D0 can supply RSSI.
    const ULONG version=static_cast<ULONG>(d->Tlv.PeerVersion);
    const bool current=run && association && d->Run==run && d->Association==association &&
        d->SoftOn && d->Associated && d->ConnectM4 && !d->AbortConnect && !d->ResetM4 &&
        !d->DisconnectM4 && !d->RadioOffM4 && d->Channel && peer && Matches(d->Peer,peer,6);
    ULONG quality=MAXULONG, age=MAXULONG;
    NTSTATUS status=current ? STATUS_NOT_FOUND : STATUS_CANCELLED;
    if (current) {
        const ULONGLONG now=KeQueryInterruptTime();
        for (const auto &b:d->Bss) {
            if (!b.Seen || b.SignalRun!=run || b.Channel!=d->Channel ||
                !Matches(b.Peer,peer,6) || now<b.Sample100ns) continue;
            const ULONGLONG elapsed=now-b.Sample100ns;
            if (elapsed>300000000ULL || b.RssiDbm<-127 || b.RssiDbm>=0) continue;
            age=static_cast<ULONG>(elapsed/10000);
            const LONG rssi=b.RssiDbm;
            status=SendStationQuality(d,version,rssi,0,0,quality);
            break;
        }
    }
    auto &r=gN976nRxLinkQuality;
    InterlockedIncrement(&r.Sequence);
    r.Format=0x04204c51;
    r.Attempts=r.Attempts+1;
    if (!current) r.Suppressed=r.Suppressed+1;
    else if (quality==MAXULONG) r.NoSample=r.NoSample+1;
    else if (!NT_SUCCESS(status)) r.Failed=r.Failed+1;
    else r.Indicated=r.Indicated+1;
    r.LastStatus=static_cast<ULONG>(status);
    r.LastQuality=quality;
    r.LastAgeMs=age;
    r.PeerVersion=version;
    r.AssociationLow=static_cast<ULONG>(association);
    InterlockedIncrement(&r.Sequence);
}

// The OS-facing updates share the same association guard. The immutable layer
// capability remains 54 Mbps. Never clamp a faster measured rate to that value.
extern "C" ULONG CxPublishRates(WDFDEVICE dev,ULONGLONG run,ULONGLONG assoc,
                               const UCHAR *peer,LONG dbm,ULONG tx,ULONG rx,ULONG age)
{
    auto d=WinDev(dev);
    if (!run || !assoc || d->Run!=run || d->Association!=assoc || !d->Associated ||
        !d->Authorized || !d->SoftOn || d->AbortConnect || d->ResetM4 || d->DisconnectM4 ||
        d->ConnectM4 || d->RadioOffM4 || !d->Channel || !peer || !Matches(d->Peer,peer,6) ||
        age>3000) return 256;
    auto a=CxWinReferenceAdapter(dev);
    if (!a) return 256;
    ULONG flags=0;
    if (tx && rx && tx<=54000 && rx<=54000) {
        NET_ADAPTER_LINK_STATE state;
        NET_ADAPTER_LINK_STATE_INIT(&state,1000ull*tx,MediaConnectStateConnected,
            MediaDuplexStateUnknown,NetAdapterPauseFunctionTypeUnsupported,NetAdapterAutoNegotiationFlagNone);
        state.RxLinkSpeed=1000ull*rx;
        NetAdapterSetLinkState(a,&state);
        flags|=64;
    }
    WdfObjectDereference(a);
    if (dbm>=-127 && dbm<0) {
        const ULONG version=static_cast<ULONG>(d->Tlv.PeerVersion);
        ULONG quality=MAXULONG;
        const NTSTATUS status=SendStationQuality(d,version,dbm,tx,rx,quality);
        auto &r=gN976nRxLinkQuality;
        InterlockedIncrement(&r.Sequence);
        r.Format=0x04204c51;
        r.Attempts=r.Attempts+1;
        if (!NT_SUCCESS(status)) {r.Failed=r.Failed+1;flags|=128;}
        else {r.Indicated=r.Indicated+1;flags|=32;}
        r.LastStatus=static_cast<ULONG>(status);
        r.LastQuality=quality;
        r.LastAgeMs=age;
        r.PeerVersion=version;
        r.AssociationLow=static_cast<ULONG>(assoc);
        InterlockedIncrement(&r.Sequence);
    }
    return flags;
}

extern "C" VOID CxWinLinkEvent(WDFDEVICE dev,ULONGLONG run,ULONGLONG association,
                          WIN_LINK_NOTICE kind,WIN_LINK_RESULT result,const UCHAR peer[6],const WIN_LINK_ASSOC *bodies,BOOLEAN reachedIdle)
{
    auto d=WinDev(dev);
    if(!run || d->Run!=run || !association || d->Association!=association ||
       !peer || !Matches(d->Peer,peer,6)) return;
    const bool terminal=kind==WinAssociationFailed || kind==WinDisconnected;
    if (terminal && !reachedIdle) d->LinkCleanupFailed=TRUE;
    if((kind==WinAssociation || kind==WinAssociationFailed) && d->ConnectM4) {
        BOOLEAN ok=kind==WinAssociation && result==WinLinkOk && !d->AbortConnect;
        auto st=AssocResult(d,bodies,ok);
        LifeEvent(d,LifeAssocResult,WDI_INDICATION_ASSOCIATION_RESULT,d->PortId,0,st,0);
        if(!ok && NT_SUCCESS(st)) st=d->AbortConnect?STATUS_CANCELLED:STATUS_CONNECTION_REFUSED;
        d->Associated=NT_SUCCESS(st);
        d->Authorized=d->Associated && d->Profile==WinLinkOpen;
        CxMedia(d,d->Associated); // associated bearer carries EAPOL with the controlled port closed
        if (ok && NT_SUCCESS(st)) CxIndicateLink(d,run,association,peer);
        CxFinishEnd(d,&d->ConnectM4,WDI_INDICATION_CONNECT_COMPLETE,st);
        if(!NT_SUCCESS(st)) {
            if(kind==WinAssociation) (void)d->Port.Disconnect(dev,run,association);
            // Terminal notices retire all owners below, even after CONNECT ended.
        }
    } else if(kind==WinPortAuthorized) {
        if(d->Associated && result==WinLinkOk) d->Authorized=TRUE;
    }
    if(terminal) {
        LifeEvent(d,reachedIdle?LifeIdle:LifeBlocked,0,d->PortId,0,
                  reachedIdle?STATUS_SUCCESS:STATUS_DEVICE_POWER_FAILURE,0);
        NTSTATUS noticeStatus=STATUS_SUCCESS;
        if(kind==WinDisconnected && d->Associated) {
            WDI_INDICATION_DISASSOCIATION_PARAMETERS p{};
            RtlCopyMemory(p.DisconnectIndicationParameters.MacAddress.Address,peer,6);
            p.DisconnectIndicationParameters.DisassociationWABIReason=d->ResetM4?
                WDI_ASSOC_STATUS_DISASSOCIATE_BY_DEVICE_RESET:d->DisconnectM4?
                WDI_ASSOC_STATUS_DISASSOCIATED_BY_HOST:WDI_ASSOC_STATUS_PEER_DEAUTHENTICATED;
            ULONG length=0; UINT8 *out=nullptr;
            if(GenerateWdiIndicationDisassociation(&p,sizeof(WDI_MESSAGE_HEADER),&d->Tlv,&length,&out)==NDIS_STATUS_SUCCESS)
                noticeStatus=CxSend(d,WDI_INDICATION_DISASSOCIATION,out,length,STATUS_SUCCESS);
            else noticeStatus=STATUS_DATA_ERROR;
            if(out) FreeGenerated(out);
            LifeEvent(d,LifeDisassocResult,WDI_INDICATION_DISASSOCIATION,d->PortId,0,noticeStatus,0);
        }
        d->Association=0; d->Authorized=d->Associated=d->Pairwise=FALSE;
        CxMedia(d,FALSE);
        CxFinishEnd(d,&d->ConnectM4,WDI_INDICATION_CONNECT_COMPLETE,STATUS_CANCELLED);
        const NTSTATUS cleanup=reachedIdle ? STATUS_SUCCESS : STATUS_DEVICE_POWER_FAILURE;
        CxFinishEnd(d,&d->DisconnectM4,d->DisconnectIndication,
                    NT_SUCCESS(cleanup)?noticeStatus:cleanup);
        CxFinishEnd(d,&d->ResetM4,WDI_INDICATION_DOT11_RESET_COMPLETE,cleanup);
        if(d->RadioOffM4) {
            if(reachedIdle) CxApplyRadio(d,FALSE,&d->RadioOffM4);
            else CxFinishEnd(d,&d->RadioOffM4,WDI_INDICATION_SET_RADIO_STATE_COMPLETE,STATUS_CONNECTION_DISCONNECTED);
        }
    }
}
