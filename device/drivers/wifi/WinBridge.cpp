// SPDX-License-Identifier: MIT
#include "WinBridge.h"
#if defined(_MSC_VER) && defined(_M_ARM64)
extern "C" void Pulse425Bridge(ULONGLONG,unsigned);
#endif

#include "CxWin.h"
#include "WinTransport.h"
#include "WinSecurity.h"
#include "WinTx.h"
#include "CxRx.h"
#include "RxPath.h"
#include "EscanBss.h"
#include <bcrypt.h>

struct STA_MEASURE {
    ULONGLONG Run, Assoc, Begin, At;
    ULONG Phase, Flags, Version, Length, Tx, Rx, StaStatus, RssiStatus;
    LONG Rssi;
};

struct WIN_BRIDGE {
    WIN_LINK Link;
    WIN_SEC_STATE Sec;
    NETADAPTER PeerAdapter;
    ULONGLONG Run, RekeyStart;
    UCHAR Mac[6];
    BOOLEAN Closing, FlowRequested, RxStarted, Restricted, Gated;
    ULONG ScanAccepted, ScanBss, ScanTerminal, Associations, PortAuthorizedCount, RxDataQueued, TxDataRetired;
    LONG LastLinkFailure; volatile LONG ConfigStatus;
    NTSTATUS ReadyStatus;
    USHORT ObservedSync;
    ULONGLONG LastSnapshot;
    STA_MEASURE Measurement;
};
WDF_DECLARE_CONTEXT_TYPE_WITH_NAME(WIN_BRIDGE,Bridge)

static_assert(sizeof(WIN_WIFI_STA_INFO)==100);
extern "C" {
volatile WIN_WIFI_STA_INFO gN976nWifiStaInfo={0x31545357,1,sizeof(WIN_WIFI_STA_INFO),0,0,0,
                                              STATUS_PENDING,STATUS_PENDING};
}
// Single writer: the D0 worker publishes transitions and at most ten periodic
// snapshots per second. ConfigStatus can be supplied by adapter creation.
static void Publish(WIN_BRIDGE *b) {
    auto &g=gN976nWifiStaInfo;
    auto &sec=b->Sec; auto &link=b->Link;
    g.Sequence=g.Sequence+1; KeMemoryBarrier();
    g.RunLow=(ULONG)b->Run;g.RunHigh=(ULONG)(b->Run>>32);
    g.D0ReadyStatus=(ULONG)b->ReadyStatus;g.QueueConfigureStatus=(ULONG)InterlockedCompareExchange(&b->ConfigStatus,0,0);
    g.ScanAccepted=b->ScanAccepted;g.ScanBss=b->ScanBss;g.ScanTerminal=b->ScanTerminal;
    g.Associations=b->Associations;g.LinkState=link.State;g.Profile=link.Profile;
    g.PrivacyConfirmed=sec.PrivacyConfirmed;g.M3Seen=sec.HaveM3;g.M4Retired=sec.HaveM4;
    g.PtkPresent=sec.Pairwise.Installed;ULONG mask=0;
    for(unsigned i=0;i<4;i++) if(sec.Group[i].Installed) mask|=1u<<i;
    g.GtkMask=mask;
    g.DataPortAllowed=!b->Closing && !b->Gated && !link.Lost && b->RxStarted &&
        link.State==WinLinkOnline && (link.Profile==WinLinkOpen ||
            (!b->Restricted && WinSecCanData(&sec,b->Run,link.Association,0)));
    g.RxDataQueued=b->RxDataQueued;g.TxDataRetired=b->TxDataRetired;g.LastLinkFailure=(ULONG)b->LastLinkFailure;
    g.Closing=b->Closing;g.PortAuthorizedCount=b->PortAuthorizedCount;
    KeMemoryBarrier();g.Sequence=g.Sequence+1;
}

extern "C" int WinJoinProgressRead(void *device, RADIO_U64 run, RADIO_U64 assoc, WIN_JOIN_PROGRESS *out)
{
    if (!device || !out || !run || !assoc) return 0;
    auto b = Bridge((WDFDEVICE)device);
    return b->Run == run && WinLinkReadProgress(&b->Link,run,assoc,out);
}

static ULONGLONG TimeMs() {return KeQueryInterruptTime()/10000;}
static int Owns(void *ctx,RADIO_U64 run,RADIO_U64 assoc) {
    auto b=Bridge((WDFDEVICE)ctx);
    return !b->Closing && b->Run==run && b->Link.Run==run && b->Link.Association==assoc &&
           b->Link.State!=WinLinkIdle && b->Link.State!=WinLinkBlocked;
}
static int Digest(void *,const RADIO_U8 key[16],RADIO_U8 out[32]) {
    return NT_SUCCESS(BCryptHash(BCRYPT_SHA256_ALG_HANDLE,nullptr,0,const_cast<PUCHAR>(key),16,out,32));
}
static int DrainTx(void *ctx,RADIO_U64 run,RADIO_U64 assoc) {
    auto d=(WDFDEVICE)ctx; auto b=Bridge(d);
    if (!b->PeerAdapter || !Owns(d,run,assoc)) return 0;
    ULONGLONG start=TimeMs();
    do {
        N976nTxPump(b->PeerAdapter,run,assoc);
        if (N976nTxQuiescent(b->PeerAdapter,run,assoc)) return 1;
        LARGE_INTEGER delay; delay.QuadPart=-10000;
        KeDelayExecutionThread(KernelMode,FALSE,&delay);
    } while (TimeMs()-start<1000 && Owns(d,run,assoc));
    return 0;
}
static int Cut(void *ctx,RADIO_U64 run,RADIO_U64 assoc) {
    return WinTransportCutRx((WDFDEVICE)ctx,run,assoc);
}
static void ClearNet(WIN_BRIDGE *b) {
    if (b->PeerAdapter) {
        N976nRxClearPeer(b->PeerAdapter,b->Run,b->Link.Association);
        N976nTxClearPeer(b->PeerAdapter,b->Run,b->Link.Association);
    }
    b->RxStarted=FALSE;
}
static void Forget(WIN_BRIDGE *b) {
    ClearNet(b);
    if (b->PeerAdapter) { WdfObjectDereference(b->PeerAdapter);b->PeerAdapter=nullptr; }
    b->FlowRequested=FALSE; b->Restricted=FALSE; b->Gated=FALSE; b->RekeyStart=0;
    WinSecForget(&b->Sec);
}
static int Restrict(WIN_BRIDGE *b) {
    if (!b->RxStarted || !b->PeerAdapter) return 0;
    const auto run=b->Run; const auto assoc=b->Link.Association;
    if (!N976nRxRestrictPeer(b->PeerAdapter,run,assoc) ||
        !N976nTxSetPeer(b->PeerAdapter,run,assoc,b->Mac,b->Link.Peer,WinTxEapol)) return 0;
    b->Restricted=TRUE;
    return 1;
}
static int DataMode(WIN_BRIDGE *b) {
    const auto run=b->Run; const auto assoc=b->Link.Association;
    if (!b->PeerAdapter || !b->RxStarted || !WinSecCanData(&b->Sec,run,assoc,0)) return 0;
    if (!N976nRxAuthorizePeer(b->PeerAdapter,run,assoc,WinSecCanData(&b->Sec,run,assoc,1)?TRUE:FALSE) ||
        !N976nTxSetPeer(b->PeerAdapter,run,assoc,b->Mac,b->Link.Peer,WinTxSecure)) return -1;
    b->Restricted=FALSE; b->RekeyStart=0; return 1;
}
static int Path(void *ctx,RADIO_U64 run,RADIO_U64 assoc,const RADIO_U8 peer[6],enum WIN_LINK_PATH op) {
    auto d=(WDFDEVICE)ctx; auto b=Bridge(d);
    if (op==WinPathGate) {
        if (b->Gated) return 1;
        b->Gated=TRUE;
        if (b->Closing) {ClearNet(b);return 1;}
        if (b->PeerAdapter && b->RxStarted) {
            N976nTxGatePeer(b->PeerAdapter,run,assoc);
            N976nRxClearPeer(b->PeerAdapter,run,assoc);
            if (!DrainTx(d,run,assoc)) return -1;
        }
        if (b->Sec.Run && WinSecClose(&b->Sec,run,assoc)!=1) return -1;
        ClearNet(b); return 1;
    }
    if (op==WinPathClose) {
        if (!b->Closing && b->FlowRequested) {
            int retired=WinTransportFlowClose(d,run,assoc);
            if (retired!=1) {
#if defined(_MSC_VER) && defined(_M_ARM64)
                if (retired<0) (Pulse425Bridge(run,138u),WinTransportFail(d,run));
#else
                if (retired<0) WinTransportFail(d,run);
#endif
                return retired<0?-1:0;
            }
        }
        Forget(b);return 1;
    }
    if (!Owns(d,run,assoc) || b->Gated) return -1;
    if (op==WinPathAuthorize) {
        int result=DataMode(b);
        RxPathFact(run,assoc,result==1?WifiPortOpened:WifiPortFailed);
        return result;
    }
    bool secure=(op==WinPathStartEapol);
    RxPathFact(run,assoc,secure?WifiProtectedProfile:WifiOpenProfile);
    if (!b->PeerAdapter) {
        b->PeerAdapter=CxWinReferenceAdapter(d);
        if (!b->PeerAdapter) return -1;
    }
    if (secure && !b->Sec.PrivacyConfirmed) {
        WIN_SEC_IO sec{d,WinTransportExchange,WinTransportSecretExchange,Owns,Digest,DrainTx,Cut};
        if (WinSecBind(&b->Sec,&sec,run,assoc,peer)!=1) return -1;
    }
    int flow;
    if (!b->FlowRequested) {
        flow=WinTransportFlowOpen(d,run,assoc,peer,d,Owns);
        if (flow==0 || flow==1) b->FlowRequested=TRUE;
    } else flow=WinTransportFlowPump(d,run,assoc);
    ++b->Link.Progress.FlowChecks;
    b->Link.Progress.FlowResult = flow;
    if (flow!=1) return (flow==0 || flow==4)?0:-1;
    if (!WinTransportCutRx(d,run,assoc) ||
        !N976nRxSetPeer(b->PeerAdapter,run,assoc,b->Link.IfId,b->Mac,peer,secure?N976nRxEapol:N976nRxOpen) ||
        !N976nTxSetPeer(b->PeerAdapter,run,assoc,b->Mac,peer,secure?WinTxEapol:WinTxOpen)) return -1;
    b->RxStarted=TRUE; b->Restricted=secure?TRUE:FALSE;
    if (!secure) RxPathFact(run,assoc,WifiPortOpened);
    return 1;
}
static void Notice(void *ctx,RADIO_U64 run,RADIO_U64 assoc,enum WIN_LINK_NOTICE what,
                   enum WIN_LINK_RESULT status,const RADIO_U8 peer[6],const WIN_LINK_ASSOC *bodies) {
    auto d=(WDFDEVICE)ctx;
    CxWinLinkEvent(d,run,assoc,what,status,peer,bodies,Bridge(d)->Link.State==WinLinkIdle);
    auto b=Bridge(d);
    if (what==WinAssociation) ++b->Associations;
    if (what==WinPortAuthorized) ++b->PortAuthorizedCount;
    if (status<0) b->LastLinkFailure=status;
    Publish(b);
#if defined(_MSC_VER) && defined(_M_ARM64)
    if (!b->Closing && b->Link.State==WinLinkBlocked) (Pulse425Bridge(run,184u),WinTransportFail(d,run));
#else
    if (!b->Closing && b->Link.State==WinLinkBlocked) WinTransportFail(d,run);
#endif
}
static int JoinExchange(void *ctx,RADIO_U64 run,RADIO_U32 cmd,const RADIO_U8 *input,
                        RADIO_U16 size,RADIO_U8 *out,RADIO_U16 cap,RADIO_U16 *actual,RADIO_I32 *fw)
{
    auto b=Bridge((WDFDEVICE)ctx);
    return WinJoinExchange(ctx,run,cmd,input,size,out,cap,actual,fw,b->Link.Association);
}
static NTSTATUS Connect(WDFDEVICE d,ULONGLONG run,ULONGLONG assoc,const WIN_LINK_TARGET *target) {
    auto b=Bridge(d); if(b->Closing || b->Run!=run) return STATUS_DEVICE_NOT_READY;
    WIN_LINK_IO io{d,JoinExchange,Path,Notice};
    auto result=WinLinkConnect(&b->Link,&io,run,assoc,target,TimeMs());
    if(result==WinLinkOk) return STATUS_SUCCESS;
    return result==WinLinkUnsupported?STATUS_NOT_SUPPORTED:result==WinLinkBusy?STATUS_DEVICE_BUSY:STATUS_INVALID_PARAMETER;
}
static NTSTATUS Disconnect(WDFDEVICE d,ULONGLONG run,ULONGLONG assoc) {
    auto b=Bridge(d); if(!Owns(d,run,assoc))return STATUS_INVALID_DEVICE_STATE;
    WinLinkDisconnect(&b->Link,run,assoc,TimeMs());return STATUS_SUCCESS;
}
static void CheckPort(WDFDEVICE d) {
    auto b=Bridge(d);auto &l=b->Link; auto &s=b->Sec;
    if (!b->PeerAdapter || b->Gated || l.Lost || l.Rejected ||
        (l.State!=WinLinkEapol && l.State!=WinLinkOnline) || l.Profile!=WinLinkPskCcmp) return;
    if (l.State==WinLinkOnline && !b->Restricted && s.OsAuthorized) return;
    if (!s.HaveM3 || !s.HaveM4 || !s.Pairwise.Installed || !s.KeyForM3) return;
    if (WinSecPort(&s,b->Run,l.Association,l.Peer,1)!=1) {
#if defined(_MSC_VER) && defined(_M_ARM64)
        RxPathFact(b->Run,l.Association,WifiPortFailed); (Pulse425Bridge(b->Run,210u),WinTransportFail(d,b->Run));return;
#else
        RxPathFact(b->Run,l.Association,WifiPortFailed); WinTransportFail(d,b->Run);return;
#endif
    }
    if (l.State==WinLinkEapol) (void)WinLinkAuthorize(&l,b->Run,l.Association);
#if defined(_MSC_VER) && defined(_M_ARM64)
    else if (DataMode(b)!=1) (Pulse425Bridge(b->Run,213u),WinTransportFail(d,b->Run));
#else
    else if (DataMode(b)!=1) WinTransportFail(d,b->Run);
#endif
}
static void Retired(WDFDEVICE d,ULONGLONG run,ULONGLONG assoc,const UCHAR *frame,USHORT bytes) {
    auto b=Bridge(d);
    // Notify only records the correlation. A later worker turn performs
    // the port authorization; no transport operation inside TX notification.
    if (Owns(d,run,assoc) && frame && bytes>=14) {
        if (frame[12]!=0x88 || frame[13]!=0x8e) {
            ++b->TxDataRetired;
            RxPathFact(run,assoc,WifiIpFact(frame,bytes,12,1));
        } else if (!b->Gated) {
            if (WinSecObserveEapolTxDone(&b->Sec,run,assoc,frame,bytes)==1)
                RxPathFact(run,assoc,WifiM4Retired);
            else if (WifiM2Shape(frame,bytes) && RtlEqualMemory(frame,b->Link.Peer,6))
                RxPathFact(run,assoc,WifiM2Retired);
        }
    }
}
static NTSTATUS Keys(WDFDEVICE d,ULONGLONG run,ULONGLONG assoc,const UCHAR peer[6],
                     const CX_WIN_KEY *keys,ULONG count) {
    auto b=Bridge(d); auto &s=b->Sec;
    if (!keys || !count || !Owns(d,run,assoc) || b->Gated || !b->RxStarted ||
        b->Link.Profile!=WinLinkPskCcmp || !RtlEqualMemory(peer,b->Link.Peer,6)) return STATUS_INVALID_DEVICE_STATE;
    // Freeze non-EAPOL input/output across the entire OS key batch. A newly
    // installed GTK and packets queued before its receive cutoff cannot mix.
    if (!b->Restricted && !Restrict(b)) goto fail;
    for (ULONG i=0;i<count;i++) {
        const auto &k=keys[i];
        // WinSecKey drains only already-owned TX before changing the chip key.
        // Windows can issue this command before it submits M4. Keep ordinary
        // traffic gated until that M4 is retired and matches this handshake.
        if (WinSecKey(&s,run,assoc,peer,k.Pairwise,k.Index,k.Present?k.Key:nullptr,k.HasRsc?k.Rsc:nullptr)!=1)
            goto fail;
        if (k.Present) RxPathFact(run,assoc,k.Pairwise?WifiPtkAccepted:WifiGtkAccepted);
        if (!WinSecCanData(&s,run,assoc,0) && !b->Restricted && !Restrict(b)) goto fail;
    }
    CheckPort(d);return STATUS_SUCCESS;
fail:
    RxPathFact(run,assoc,WifiKeyFailed);
    if (b->PeerAdapter) (void)Restrict(b);
#if defined(_MSC_VER) && defined(_M_ARM64)
    (Pulse425Bridge(run,253u),WinTransportFail(d,run));return STATUS_UNSUCCESSFUL;
#else
    WinTransportFail(d,run);return STATUS_UNSUCCESSFUL;
#endif
}
static NTSTATUS Queues(WDFDEVICE d,ULONGLONG run,NETADAPTER adapter) {
    ULONGLONG current; UCHAR mac[6];
    if (!NT_SUCCESS(WinTransportStation(d,&current,mac)) || current!=run) {
        InterlockedExchange(&Bridge(d)->ConfigStatus,STATUS_DEVICE_NOT_READY);return STATUS_DEVICE_NOT_READY;
    }
    NTSTATUS status=N976nRxConfigure(adapter);
    if (NT_SUCCESS(status)) status=N976nTxInitialize(adapter,d);
    if (NT_SUCCESS(status)) N976nTxSetObserver(adapter,Retired);
    InterlockedExchange(&Bridge(d)->ConfigStatus,status);
    return status;
}
static NTSTATUS Ready(WDFDEVICE d,ULONGLONG run,const UCHAR mac[6]) {
    auto b=Bridge(d);
    if (!run || b->Run || b->PeerAdapter) return STATUS_INVALID_DEVICE_STATE;
    b->Run=run; b->Closing=FALSE;
    b->ScanAccepted=b->ScanBss=b->ScanTerminal=b->Associations=b->PortAuthorizedCount=0;
    b->RxDataQueued=b->TxDataRetired=0;b->LastLinkFailure=0;b->ObservedSync=0;b->LastSnapshot=0;
    InterlockedExchange(&b->ConfigStatus,STATUS_PENDING);b->ReadyStatus=STATUS_PENDING;
    RtlZeroMemory(&b->Link,sizeof(b->Link)); RtlCopyMemory(b->Mac,mac,6);
    NTSTATUS status=CxWinD0Ready(d,run,mac,TRUE);
    b->ReadyStatus=status;Publish(b);
    if (!NT_SUCCESS(status)) {RtlSecureZeroMemory(b->Mac,6);b->Run=0;}
    return status;
}
static NTSTATUS Scan(WDFDEVICE d,ULONGLONG run,USHORT sync) {
    auto b=Bridge(d);
    if (!sync || b->Run!=run) return STATUS_INVALID_DEVICE_STATE;
    auto previous=b->ObservedSync;
    b->ObservedSync=sync;
    auto status=WinTransportScan(d,run,sync);
    if (NT_SUCCESS(status)) ++b->ScanAccepted;
    else b->ObservedSync=previous;
    return status;
}
// SPDX-License-Identifier: MIT
// Serialized worker only. No device identifiers or raw control replies in the receipt.
struct RX_STA_SAMPLE {
    LONG Sequence;
    ULONG Format, RunLow, RunHigh, AssociationLow, AssociationHigh, Phase, Flags;
    ULONG Version, Length, TxKbps, RxKbps, RssiDbm, AgeMs, StaStatus, RssiStatus;
};
static_assert(sizeof(RX_STA_SAMPLE)==64, "station receipt");
extern "C" {
    volatile RX_STA_SAMPLE gN976nStaSample;
}
extern "C" ULONG CxPublishRates(WDFDEVICE,ULONGLONG,ULONGLONG,const UCHAR *,LONG,ULONG,ULONG,ULONG);
enum { StaAwait=1, StaNeedSignal, StaDeliver, StaDone, StaExpired, StaTransport, StaMismatch };
enum { StaTried=1, StaValidated=2, StaSignal=4, StaSignalTried=8, StaFromIoctl=16,
       StaNotified=32, StaMediaSet=64, StaSendFailed=128, StaCxClosed=256 };

static void RecordSample(const STA_MEASURE &m,ULONGLONG now)
{
    auto &s=gN976nStaSample;
    InterlockedIncrement(&s.Sequence);
    s.Format=0x04215354;
    s.RunLow=(ULONG)m.Run; s.RunHigh=(ULONG)(m.Run>>32);
    s.AssociationLow=(ULONG)m.Assoc; s.AssociationHigh=(ULONG)(m.Assoc>>32);
    s.Phase=m.Phase; s.Flags=m.Flags; s.Version=m.Version; s.Length=m.Length;
    s.TxKbps=m.Tx; s.RxKbps=m.Rx; s.RssiDbm=(ULONG)m.Rssi;
    s.AgeMs=m.At && now>=m.At ? (ULONG)(now-m.At) : MAXULONG;
    s.StaStatus=m.StaStatus; s.RssiStatus=m.RssiStatus;
    InterlockedIncrement(&s.Sequence);
}
static ULONG StationU16(const UCHAR *p) {return p[0]|((ULONG)p[1]<<8);}
static ULONG StationU32(const UCHAR *p) {return StationU16(p)|(StationU16(p+2)<<16);}
static ULONG StationRate(ULONG kbps)
{
    // Reject the half-Mbit encoding of GET_RATE, zero and out-of-range sentinels.
    return kbps>=1000 && kbps<=10000000 ? kbps : 0;
}

// Adapted from b5696c14 WlanMsgStaInfo. KOR12 v4..v7, including the short v4.
// Samsung wl_cfg80211.c and wl_android.c consume these rates in kbps.
static bool StationDecode(STA_MEASURE &m,const UCHAR *p,USHORT n,const UCHAR peer[6])
{
    if (n<4) return false;
    m.Version=StationU16(p); m.Length=StationU16(p+2);
    if (m.Version<4 || m.Version>7 || m.Length<84 || m.Length>n ||
        !(StationU32(p+8)&0x10) || RtlCompareMemory(p+16,peer,6)!=6) return false;
    m.Flags|=StaValidated;
    m.Tx=StationRate(StationU32(p+68));
    m.Rx=StationRate(StationU32(p+72));
    if (m.Length>=148) {
        // Strongest valid antenna, never reinterpret zero or the -128 sentinel.
        for(unsigned i=144; i<148; ++i) {
            LONG dbm=(LONG)p[i]-256;
            if(dbm>=-127 && dbm<0 && (!m.Rssi || m.Rssi<dbm)) m.Rssi=dbm;
        }
        if(m.Rssi) m.Flags|=StaSignal;
    }
    return true;
}

static void StationTick(WDFDEVICE d,WIN_BRIDGE *b,ULONGLONG run,ULONGLONG now)
{
    auto &l=b->Link; auto &m=b->Measurement;
    if (!run || b->Run!=run || l.Run!=run || !l.Association || b->Closing || b->Gated ||
        !b->PeerAdapter || !b->RxStarted || b->Restricted || b->RekeyStart ||
        l.State!=WinLinkOnline || l.Lost || l.Rejected ||
        (l.Profile!=WinLinkOpen && !WinSecCanData(&b->Sec,run,l.Association,0))) return;
    if (m.Run!=run || m.Assoc!=l.Association) {
        m={}; m.Run=run; m.Assoc=l.Association; m.Begin=now; m.Phase=StaAwait;
        m.StaStatus=m.RssiStatus=MAXULONG;
        RecordSample(m,now);
        return;
    }
    if (m.Phase>=StaDone) return;
    if (now<m.Begin || now-m.Begin>15000 || (m.At && (now<m.At || now-m.At>3000))) {
        m.Phase=StaExpired; RecordSample(m,now); return;
    }
    // Never probe at JOIN, inside TX completion, during an active scan, with a
    // pending frame, or while a request is queued. Take at most one control
    // exchange per turn. Dispatch queued events before trusting its result.
    if (now-m.Begin<1500 || !WinStationIdle(d,run,m.Assoc) ||
        !N976nTxQuiescent(b->PeerAdapter,run,m.Assoc)) return;
    USHORT n=0; RADIO_I32 fw=0;
    if (m.Phase==StaAwait) {
        UCHAR request[15]={'s','t','a','_','i','n','f','o',0};
        RtlCopyMemory(request+9,l.Peer,6);
        UCHAR reply[512]={};
        m.Flags|=StaTried;
        m.At=now;
        if (!WinTransportExchange(d,run,262,request,sizeof(request),reply,sizeof(reply),&n,&fw))
            m.Phase=StaTransport;
        else {
            m.StaStatus=(ULONG)fw;
            if (fw) m.Phase=StaNeedSignal; // Retired negative response, no rates.
            else if (n>sizeof(reply) || !StationDecode(m,reply,n,l.Peer)) m.Phase=StaMismatch;
            else m.Phase=m.Rssi ? StaDeliver : StaNeedSignal;
        }
        RtlSecureZeroMemory(reply,sizeof(reply));
        RtlSecureZeroMemory(request,sizeof(request));
    } else if (m.Phase==StaNeedSignal) {
        // KOR12 wl_cfg80211.c 6958-66. WLC_GET_RSSI for this associated STA.
        UCHAR request[12]={}, reply[12]={};
        m.Flags|=StaSignalTried;
        if (!WinTransportExchange(d,run,127,request,sizeof(request),reply,sizeof(reply),&n,&fw))
            m.Phase=StaTransport;
        else {
            m.RssiStatus=(ULONG)fw;
            const UCHAR zero[6]={};
            if (!fw && n==12 && RtlCompareMemory(reply+4,zero,6)!=6 &&
                RtlCompareMemory(reply+4,l.Peer,6)!=6) m.Phase=StaMismatch;
            else {
                if (!fw && (n==4 || n==12)) {
                    const ULONG raw=StationU32(reply);
                    if (raw>=0xffffff81u) {
                        m.Rssi=(LONG)(raw&255u)-256;
                        m.Flags|=StaSignal|StaFromIoctl;
                    }
                }
                m.Phase=StaDeliver;
            }
        }
        RtlSecureZeroMemory(reply,sizeof(reply));
    } else if (m.Phase==StaDeliver) {
        m.Flags|=CxPublishRates(d,run,m.Assoc,l.Peer,m.Rssi,m.Tx,m.Rx,(ULONG)(now-m.At));
        m.Phase=StaDone;
    }
    RecordSample(m,now);
}

static void OnFrame(WDFDEVICE d,ULONGLONG run,BOOLEAN event,const UCHAR *frame,ULONG length) {
    auto b=Bridge(d);
    if(!event || b->Closing || b->Run!=run || length>MAXUSHORT)return;
    if (b->ObservedSync) {
        N976N_ESCAN_EVENT observed{};
        auto kind=N976nDecodeEscanEvent(frame,length,b->ObservedSync,&observed);
        if (kind==N976nEscanOk) ++b->ScanBss;
        if (kind==N976nEscanCompleted || kind==N976nEscanFirmwareStatus) {
            if (kind==N976nEscanCompleted) ++b->ScanTerminal;
            b->ObservedSync=0;
        }
    }
    WinLinkEvent(&b->Link,run,frame,(USHORT)length);
    CxWinScanEvent(d,run,frame,length);
}
static unsigned OnData(WDFDEVICE d,ULONGLONG run,UCHAR ifId,USHORT flags,const UCHAR *frame,ULONG length) {
    auto b=Bridge(d); auto &l=b->Link;
    if (b->Closing) return GateClosing;
    if (!b->PeerAdapter) return GateNoPeer;
    if (b->Gated) return GateGated;
    if (!b->RxStarted) return GateRxOff;
    if (b->Run!=run) return GateRun;
    if (ifId!=l.IfId) return GateIf;
    if ((flags&7)>1) return GateFlags;
    if (!frame || length<14 || length>2048) return GateLength;
    if (l.Lost) return GateLost;
    if (l.State!=WinLinkEapol && l.State!=WinLinkOnline) return GateLinkState;
    unsigned admission=CxWinRxResult(d,run,l.Association,frame,(USHORT)length);
    if (admission!=GateAccepted) return admission;
    auto &s=b->Sec;
    bool eapol=frame[12]==0x88 && frame[13]==0x8e;
    bool newM3=false;
    if (l.Profile==WinLinkPskCcmp) {
        if (eapol) {
            bool validDa=RtlEqualMemory(frame,b->Mac,6);
            static const UCHAR pae[]={1,0x80,0xc2,0,0,3};
            validDa=validDa || RtlEqualMemory(frame,pae,6);
            if (!validDa) return GateBridgeDestination;
            if (!RtlEqualMemory(frame+6,l.Peer,6)) return GateBridgeSource;
            UCHAR previous[8];RtlCopyMemory(previous,s.Replay,8);bool had=s.HaveM3!=0;
            if (WinSecObserveEapolRx(&s,run,l.Association,frame,(USHORT)length)==1) {
                RxPathFact(run,l.Association,WifiM3Observed);
                newM3=!had || !RtlEqualMemory(previous,s.Replay,8);
                if (newM3 && l.State==WinLinkOnline && !b->RekeyStart) b->RekeyStart=TimeMs();
#if defined(_MSC_VER) && defined(_M_ARM64)
                if (newM3 && !b->Restricted && !Restrict(b)) { (Pulse425Bridge(run,461u),WinTransportFail(d,run)); return GateRestrict; }
#else
                if (newM3 && !b->Restricted && !Restrict(b)) { WinTransportFail(d,run); return GateRestrict; }
#endif
            }
        } else if (!WinSecCanData(&s,run,l.Association,(frame[0]&1)!=0)) return GateDataDenied;
    }
    unsigned result=N976nRxDeliveryResult(b->PeerAdapter,run,l.Association,ifId,flags,frame,(USHORT)length);
    if (result==GateAccepted) {
        if (!eapol) ++b->RxDataQueued;
    } else if (newM3) {
        s.HaveM3=s.HaveM4=s.KeyForM3=0;
    }
    return result;
}
static void Tick(WDFDEVICE d,ULONGLONG run,ULONGLONG now) {
    auto b=Bridge(d);
    if (b->Closing || b->Run!=run) return;
    if (b->PeerAdapter) {
        auto current=CxWinReferenceAdapter(d);
        bool same=current==b->PeerAdapter;
        if (current) WdfObjectDereference(current);
#if defined(_MSC_VER) && defined(_M_ARM64)
        if (!same) {(Pulse425Bridge(run,480u),WinTransportFail(d,run));return;}
#else
        if (!same) {WinTransportFail(d,run);return;}
#endif
        if (b->RxStarted && !b->Gated) N976nTxPump(b->PeerAdapter,run,b->Link.Association);
    }
    CheckPort(d);
    if (b->RekeyStart && now>=b->RekeyStart && now-b->RekeyStart>=30000 && b->Restricted)
        WinLinkDisconnect(&b->Link,run,b->Link.Association,now);
    WinLinkTick(&b->Link,run,now);
    CxWinTick(d,now);
    StationTick(d,b,run,now);
    if (now-b->LastSnapshot>=100) {b->LastSnapshot=now;Publish(b);}
}
static void Closing(WDFDEVICE d,ULONGLONG run) {
    auto b=Bridge(d);
    if (b->Run!=run) return;
    b->Closing=TRUE;
    WinLinkRevoke(&b->Link,run); Forget(b);
    CxWinD0Closing(d,run);Publish(b);RtlSecureZeroMemory(b->Mac,6);b->Run=0;
}
// The normal tick remains authoritative for association, rekey,
 // authentication and shutdown. Only accelerate a live online data path.
extern "C" void N976nWinFastTx(WDFDEVICE d,ULONGLONG run)
{
    auto b=Bridge(d);
    const auto &link=b->Link;
    if (!run || b->Closing || b->Run!=run || link.Run!=run || !link.Association ||
        link.State!=WinLinkOnline || link.Lost || link.Rejected || b->Restricted ||
        b->Gated || !b->PeerAdapter || !b->RxStarted ||
        N976nTxQuiescent(b->PeerAdapter,run,link.Association)) return;
    auto current=CxWinReferenceAdapter(d);
    bool same=current==b->PeerAdapter;
    if (current) WdfObjectDereference(current);
#if defined(_MSC_VER) && defined(_M_ARM64)
    if (!same) {(Pulse425Bridge(run,511u),WinTransportFail(d,run));return;}
#else
    if (!same) {WinTransportFail(d,run);return;}
#endif
    N976nTxPump(b->PeerAdapter,run,link.Association);
}

extern "C" NTSTATUS N976nWinBeforeCreate(PWDFDEVICE_INIT init) {return CxWinDeviceInit(init);}
extern "C" NTSTATUS N976nWinAfterCreate(WDFDEVICE d) {
    WDF_OBJECT_ATTRIBUTES attr; WDF_OBJECT_ATTRIBUTES_INIT_CONTEXT_TYPE(&attr,WIN_BRIDGE);
    PVOID storage;
    NTSTATUS st=WdfObjectAllocateContext(d,&attr,&storage);
    if (st!=STATUS_SUCCESS) return NT_SUCCESS(st)?STATUS_ALREADY_REGISTERED:st;
    CX_WIN_PORT port{WinTransportQueue,WinTransportStation,WinTransportSetRadio,Scan,
        WinTransportStopScan,Connect,Disconnect,Keys,Queues,N976nTxCreateQueue,N976nRxCreateQueue,TRUE};
    st=CxWinDeviceAdd(d,&port);
    if (!NT_SUCCESS(st)) return st;
    WIN_PORT_HOOKS hooks{Ready,OnFrame,OnData,Tick,Closing};
    return WinTransportSetHooks(d,&hooks);
}
