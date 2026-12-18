#include "RxEvidence.h"
// SPDX-License-Identifier: MIT
// Included after the shared control-ring owner in CtrlTransport.c.
#include "RxCredits.h"
#include "EscanBss.h"

// 511 RX and eight event pages, with an unmapped page after each.
C_ASSERT((unsigned)TxPayloadPages == 547u && (unsigned)TxIovaPages == 1077u);
C_ASSERT(MSG1_SMMU_L2_PAGES == 5u && MSG1_SMMU_L2_PAGES < 32u);
C_ASSERT((unsigned)RxEventCount == (unsigned)RadioEventSlots &&
         (unsigned)RxDataMax == (unsigned)RadioRxSlots &&
         (unsigned)RadioCreditSlots <= 17u * RxBucketCount);
C_ASSERT((unsigned)TxIovaPages <= MSG1_SMMU_L2_PAGES * MSG1_SMMU_L2_WORDS);

extern const RADIO_U8 N976nStockClm[RadioStockClmBytes];
enum { RxScanBssMax = 12, RxScanWaitMs = 18000 };
typedef struct {
    UCHAR Bssid[6], SsidBytes, Channel, Ssid[32];
    SHORT RssiDbm;
    USHORT Chanspec;
} PROBE_BSS;
typedef struct {
    ULONG Signature, Version, Bytes, Token;
    ULONGLONG Run;
    ULONG Stage, Status, Terminal, Events, RxFrames, MarkerRetries;
    ULONG LastEventKind, LastEventStatus, LastEventReason, BssStored, BssOverflow;
    ULONG UncorrelatedDone, RadioStatus, PoolFault, PostedEvent, PostedData;
    ULONG EventCpl, DataCpl, FwRxBudget, EventBudget, RxBytes, RxOffset;
    ULONG LastPoolStatus;
    struct RADIO_RUN Radio;
    PROBE_BSS Bss[RxScanBssMax];
} SCAN_DISCOVERY_RECEIPT;
#include "ScanLayoutAssert.inc"
volatile SCAN_DISCOVERY_RECEIPT gN976nScanDiscovery;
typedef struct {
    void *Listener;
    void (*Deliver)(void *,RADIO_U64,const struct RX_FRAME *,const UCHAR *);
    RADIO_SESSION Session;
    struct RX_POOL Pool;
    struct RADIO_RUN Radio;
    struct RX_RECEIPT CurrentData;
    USHORT AdvertisedRxBudget;
    RADIO_U64 PumpRun;
    RX_PUMP_OBSERVATION Pump;
    ULONG IncompleteHeaders;
    ULONGLONG Rput, Rgot, Dgot, Dseen, Irq;
    UCHAR Scratch[RxBufferBytes], Work[RadioMaxControlBytes];
    BOOLEAN CurrentValid, Done, EventFailure, Configured;
} RX_LIVE;

static int RxIndex(CTRL_TRANSPORT *t, ULONG addr, ULONG depth, USHORT *out)
{
    if (!InTcm(addr,2) || !Gate(t,CtrlMaster)) return 0;
    *out = READ_REGISTER_USHORT((PUSHORT)(t->R.Tcm+addr));
    return *out < depth;
}

static int RxDomainOwns(void *v,RADIO_U64 run,enum RX_KIND kind,RADIO_U32 address)
{
    RADIO_SESSION *s = v;
    CTRL_TRANSPORT *t = s->Transport;
    if (!RadioRingOwns(v,run) || (address & (PAGE_SIZE-1))) return 0;
    unsigned first = RING1_DMA_PAGES + (kind == RxEvent ? 0 : RxEventCount);
    unsigned count = kind == RxEvent ? RxEventCount : RxDataMax;
    for (unsigned i=first; i<first+count; ++i) {
        const struct MSG1_PAGE_MAP *p = &t->R.Domain->Plan.Pages[i];
        if (p->Iova == address && p->PayloadPage == i && p->Access == Msg1DmaReadWrite)
            return PayloadAt(t,address,PAGE_SIZE) != NULL;
    }
    return 0;
}
static int RxPrepareBuffer(void *v,RADIO_U64 run,enum RX_KIND k,RADIO_U32 addr,RADIO_U16 bytes)
{
    RADIO_SESSION *s = v;
    if (!bytes || bytes > RxBufferBytes || !RxDomainOwns(v,run,k,addr) ||
        !TableIntact(s->Transport)) return 0;
    PULONG p=(PULONG)PayloadAt(s->Transport,addr,PAGE_SIZE);
    for (unsigned i=0;i<PAGE_SIZE/4;++i) WRITE_REGISTER_ULONG(p+i,0xa5a5a5a5u);
    return ChBarrier(s->Transport);
}
static int RxPeek(void *v,RADIO_U64 run,RADIO_U8 ring,struct RX_POST_POSITION *pos)
{
    RADIO_SESSION *s = v;
    if (ring == 0) return ScanCtlPeek(v,run,ring,pos);
    RX_LIVE *x=s->RxContext;
    if (ring != 1 || !RadioRingOwns(v,run) || !x) return -1;
    const struct RING1_COMMON_RING *r=&s->Transport->Layout.Ring[1];
    USHORT hp,hc;
    if (r->Depth != 512 || r->ItemBytes != 32 ||
        !RxIndex(s->Transport,r->Producer,r->Depth,&hp) ||
        !RxIndex(s->Transport,r->Consumer,r->Depth,&hc) || hp!=x->Rput%512u ||
        x->Rput > MAXULONGLONG-512u) return -1;
    ULONGLONG consumed=x->Rgot + (hc+512u-(unsigned)(x->Rgot%512u))%512u;
    if (consumed>x->Rput) return -1;
    x->Rgot=consumed;
    if (x->Rput-consumed >= 511u) return 0;
    pos->Slot=hp;
    pos->Phase=(UCHAR)(((x->Rput/512u)&1u) ? 0 : 0x80);
    pos->Epoch=(UCHAR)((x->Rput+1u)%253u);
    pos->IrqSerial=(ULONG)ReadAcquire(&s->Transport->Serial);
    return 1;
}
#include "RxBatchTransport.inc"

static int RxPublish(void *v,RADIO_U64 run,RADIO_U8 ring,const struct RX_POST_POSITION *pos,
                     const RADIO_U8 *bytes,RADIO_U16 count)
{
    RADIO_SESSION *s=v;
    if (ring==0) return ScanCtlPublish(v,run,ring,pos,bytes,count);
    RX_LIVE *x=s->RxContext;
    struct RX_POST_POSITION now;
    if (count!=32 || RxPeek(v,run,ring,&now)!=1 || now.Slot!=pos->Slot ||
        now.Phase!=pos->Phase || now.Epoch!=pos->Epoch) return 0;
    CTRL_TRANSPORT *t=s->Transport;
    ULONG words[8];
    PULONG p=(PULONG)PayloadAt(t,t->R.Domain->Plan.Control.RingIova[1]+pos->Slot*32u,32);
    if (!p) return 0;
    RtlCopyMemory(words,bytes,sizeof(words));
    WRITE_REGISTER_BUFFER_ULONG(p,words,8);
    if (!ChBarrier(t) || !Set16(t,t->Layout.Ring[1].Producer,(USHORT)((pos->Slot+1u)%512u),CtrlMaster) ||
        !ChBarrier(t) || !ChDoorbell(t)) return 0;
    ++x->Rput;
    return 1;
}
static int RxSource(void *v,RADIO_U64 run,const struct RX_RECEIPT *r)
{
    RADIO_SESSION *s=v;
    if (r->Ring==2) return ScanCtlSource(v,run,r);
    RX_LIVE *x=s->RxContext;
    USHORT consumer;
    return r->Ring==4 && RadioRingOwns(v,run) && x && x->CurrentValid &&
        r->Slot==x->CurrentData.Slot && r->ExpectedEpoch==x->CurrentData.ExpectedEpoch &&
        r->IrqSerial==x->CurrentData.IrqSerial && x->Dgot<x->Dseen &&
        RxIndex(s->Transport,s->Transport->Layout.Ring[4].Consumer,512,&consumer) &&
        consumer==r->Slot;
}
static int RxCopy(void *v,RADIO_U64 run,enum RX_KIND kind,RADIO_U32 addr,RADIO_U16 posted,
                  RADIO_U16 offset,RADIO_U16 bytes,RADIO_U8 *out)
{
    RADIO_SESSION *s=v;
    if (!RxDomainOwns(v,run,kind,addr) || !posted || posted>RxBufferBytes ||
        offset>=posted || bytes>posted-offset || !ChBarrier(s->Transport)) return 0;
    PULONG p=(PULONG)PayloadAt(s->Transport,addr,PAGE_SIZE);
    if (!p || !TableIntact(s->Transport)) return 0;
    /* The firmware may use any byte inside the posted extent, including its
       RX-offset prefix. The remainder of the private 4-KiB page is a canary. */
    for (unsigned i=offset/4;i<PAGE_SIZE/4;++i) {
        ULONG w=READ_REGISTER_ULONG(p+i);
        for (unsigned j=0;j<4;++j) {
            unsigned off=i*4+j;
            UCHAR b=(UCHAR)(w>>(8*j));
            if (off>=posted && b!=0xa5) return 0;
            if (off>=offset && off<(unsigned)offset+bytes) out[off-offset]=b;
        }
    }
    return ChBarrier(s->Transport) && StillFirmware(s->Transport);
}
static int RxCommit(void *v,RADIO_U64 run,const struct RX_RECEIPT *r)
{
    RADIO_SESSION *s=v;
    if (r->Ring==2) return ScanCtlCommit(v,run,r);
    RX_LIVE *x=s->RxContext;
    if (!RxSource(v,run,r) || !ChBarrier(s->Transport) ||
        !Set16(s->Transport,s->Transport->Layout.Ring[4].Consumer,
               (USHORT)((r->Slot+1u)%512u),CtrlMaster)) return 0;
    ++x->Dgot;
    x->CurrentValid=FALSE;
    return 1;
}
static void RxDeliver(void *v,RADIO_U64 run,const struct RX_FRAME *frame,const RADIO_U8 *bytes)
{
    RADIO_SESSION *s=v;
    RX_LIVE *x=s->RxContext;
    if (!RadioRingOwns(v,run)) { x->EventFailure=TRUE; return; }
    if (x->Deliver) { x->Deliver(x->Listener,run,frame,bytes); return; }
    if (frame->Kind==RxData) { ++gN976nScanDiscovery.RxFrames; return; }
    ++gN976nScanDiscovery.Events;
    if (x->Radio.Stage!=RadioSubmitScan && x->Radio.Stage!=RadioAwaitEvents) return;
    N976N_ESCAN_EVENT event={0};
    N976N_ESCAN_RESULT rc=N976nDecodeEscanEvent(bytes,frame->Bytes,x->Radio.SyncId,&event);
    gN976nScanDiscovery.LastEventKind=rc;
    gN976nScanDiscovery.LastEventStatus=event.Status;
    gN976nScanDiscovery.LastEventReason=event.Reason;
    if (rc==N976nEscanCompleted) { x->Done=TRUE; gN976nScanDiscovery.Terminal=1; return; }
    if (rc==N976nEscanFirmwareStatus) { x->EventFailure=TRUE; gN976nScanDiscovery.Terminal=2; return; }
    if (rc==N976nEscanUncorrelatedStatus) { ++gN976nScanDiscovery.UncorrelatedDone; return; }
    if (rc!=N976nEscanOk) return;
    const N976N_ESCAN_BSS *b=&event.Bss;
    ULONG count=gN976nScanDiscovery.BssStored;
    for (ULONG i=0;i<count;++i) {
        if (RtlCompareMemory((const void *)gN976nScanDiscovery.Bss[i].Bssid,b->Bssid,6)==6) return;
    }
    if (count>=RxScanBssMax) { ++gN976nScanDiscovery.BssOverflow; return; }
    PROBE_BSS entry={0};
    RtlCopyMemory(entry.Bssid,b->Bssid,6);
    entry.SsidBytes=b->SsidLength;
    RtlCopyMemory(entry.Ssid,b->Ssid,b->SsidLength);
    entry.Channel=b->ControlChannel; entry.Chanspec=b->Chanspec; entry.RssiDbm=b->RssiDbm;
    gN976nScanDiscovery.Bss[count]=entry;
    gN976nScanDiscovery.BssStored=count+1;
}

static int RxPumpData(void *context,RADIO_U64 run)
{
    RX_LIVE *x=context;
    RADIO_SESSION *s=&x->Session;
    CTRL_TRANSPORT *t=s->Transport;
    if (!RadioRingOwns(s,run)) return 0;
    if (!x->Configured) return 1;
    RX_PUMP_OBSERVATION *watch = (run && run == x->PumpRun) ? &x->Pump : NULL;
    if (watch && watch->Calls != 0xffffffffu) ++watch->Calls;
    ULONGLONG stamp=(ULONGLONG)InterlockedCompareExchange64(&t->IrqWatermark,0,0);
    ULONGLONG irq=stamp>>32;
    USHORT covered=(USHORT)(stamp>>16), dp,dc;
    const struct RING1_COMMON_RING *r=&t->Layout.Ring[4];
    if (r->Depth!=512 || r->ItemBytes!=40 || covered>=512 ||
        !RxIndex(t,r->Producer,512,&dp) || !RxIndex(t,r->Consumer,512,&dc) ||
        dc!=x->Dgot%512u || irq<x->Irq || x->Dgot>MAXULONGLONG-512u) return 0;
    if (watch) {
        if (watch->Positions != 0xffffffffu) ++watch->Positions;
        if (!watch->ProducerSeen && dp != dc) {
            watch->ProducerSeen=1;
            watch->ProducerMs=(ULONG)((KeQueryInterruptTime()-watch->Started100ns)/10000);
            watch->Producer=dp; watch->Consumer=dc;
            watch->IrqCovered=covered; watch->IrqSerial=(ULONG)irq;
        }
    }
    ULONGLONG written=x->Dgot+(dp+512u-dc)%512u;
    if (written<x->Dseen) return 0;
    if (irq==x->Irq) {
        if (covered!=x->Dseen%512u) return 0;
    } else {
        ULONGLONG seen=x->Dgot+(covered+512u-dc)%512u;
        if (seen<x->Dseen || seen>written) return 0;
        x->Dseen=seen;
        x->Irq=irq;
    }
    while (x->Dgot<x->Dseen) {
        int room=WinFrameRoom(s,run,0);
        if (!room) break;
        if (room!=1) return 0;
        if (watch && watch->IrqSlots != 0xffffffffu) ++watch->IrqSlots;
        ULONG words[10];
        ULONG slot=(ULONG)(x->Dgot%512u), offset=slot*40u;
        if (!ChBarrier(t)) return 0;
        /* 40-byte entries can straddle adjacent mapped ring pages. */
        for (unsigned i=0;i<RTL_NUMBER_OF(words);++i) {
            PULONG p=(PULONG)PayloadAt(t,t->R.Domain->Plan.Control.RingIova[4]+offset+4*i,4);
            if (!p) return 0;
            words[i]=READ_REGISTER_ULONG(p);
        }
        if (!ChBarrier(t)) return 0;
        x->CurrentData=(struct RX_RECEIPT){irq,(USHORT)slot,4,(UCHAR)((x->Dgot+1u)%253u)};
        x->CurrentValid=TRUE;
        enum RX_STATUS status=RxCreditsReceive(&x->Pool,&x->CurrentData,
                                               (const UCHAR *)words,sizeof(words),x->Scratch);
        x->CurrentValid=FALSE;
        if (watch && !watch->RetiredSeen && x->Dgot%512u != slot) {
            watch->RetiredSeen=1;
            watch->RetiredSlot=slot;
            watch->RetiredMs=(ULONG)((KeQueryInterruptTime()-watch->Started100ns)/10000);
        }
        if (watch && !watch->HeaderSeen) {
            watch->HeaderSeen=1; watch->Slot=slot;
            watch->Type=words[0]&255u; watch->Epoch=words[0]>>24;
            watch->ExpectedEpoch=x->CurrentData.ExpectedEpoch;
            ULONG parity=0;
            for (unsigned i=0;i<RTL_NUMBER_OF(words);++i) parity^=words[i];
            watch->XorValid=(parity==0);
            watch->FirstResult=(ULONG)status;
        }
        gN976nScanDiscovery.LastPoolStatus=status;
        if (status==RxMarkerPending) {
            if (((const UCHAR *)words)[0]!=0x12) ++x->IncompleteHeaders;
            ++gN976nScanDiscovery.MarkerRetries;
            return 1;
        }
        if (status!=RxOk && status!=RxRingFull) return 0;
    }
    if (!RxCreditsReady(&x->Pool)) {
        enum RX_STATUS status=RxCreditsFill(&x->Pool);
        gN976nScanDiscovery.LastPoolStatus=status;
        if (status!=RxOk && status!=RxRingFull) return 0;
    }
    return 1;
}

static int RxCreditsUsable(void *context,RADIO_U64 run)
{
    RADIO_SESSION *s=context;
    return RadioRingOwns(s,run) && RxCreditsReady(s->Rx);
}
static int RxStock(void *context,RADIO_U64 run,const RADIO_U8 *clm,RADIO_U32 count,
                   const RADIO_U8 digest[32])
{
    RADIO_SESSION *s=context;
    return RadioRingOwns(s,run) && CtrlScanVerifyClm(s->Transport,run,clm,count,digest)==1;
}

// One passive writer. Only a completed, even sequence is readable.
volatile struct RX_PRIME_TIMING {
    ULONG Sequence, Target, Staged, Committed, Millis, Result;
} gN976nRxPrimeTiming;
static int RxConfigureWith(RX_LIVE *x, struct RX_CONFIG *cfg);
static int RxConfigure(RX_LIVE *x)
{
    if (!x || KeGetCurrentIrql()!=PASSIVE_LEVEL) return 0;
    struct RX_CONFIG *cfg=ExAllocatePool2(POOL_FLAG_NON_PAGED,sizeof(*cfg),'7cRW');
    if (!cfg) return 0;
    int configured=RxConfigureWith(x,cfg);
    ExFreePoolWithTag(cfg,'7cRW');
    return configured;
}

static int RxConfigureWith(RX_LIVE *x, struct RX_CONFIG *cfg)
{
    RADIO_SESSION *s=&x->Session;
    CTRL_TRANSPORT *t=s->Transport;
    ULONG offset;
    USHORT maxRx, actual=0;
    RADIO_I32 fw=0;
    UCHAR value[16]={0};
    static const UCHAR name[]="rxbufpost_sz";
    if (!ExchangeAt(s,t->R.Run,262,name,sizeof(name),value,sizeof(value),&actual,&fw,ObsRxSetup,0)) return 0;
    if (fw==-23) cfg->DataBytes=RxBufferBytes; /* BCME_UNSUPPORTED: brcmfmac default */
    else if (fw!=0 || actual<2 || !(cfg->DataBytes=(USHORT)(value[0]|(value[1]<<8))) ||
             cfg->DataBytes>RxBufferBytes) return 0;
    if (!InTcm(t->Layout.Shared+0x22,2) || !Gate(t,CtrlMaster) ||
        !Chip32(t,t->Layout.Shared+0x24,&offset) || offset>MAXUSHORT) return 0;
    maxRx=READ_REGISTER_USHORT((PUSHORT)(t->R.Tcm+t->Layout.Shared+0x22));
    /* Samsung permits a zero max_host_rxbufs advertisement and then chooses
       its host default (>=256); the data reservation remains bounded by RadioRxSlots. */
    x->AdvertisedRxBudget=maxRx;
    cfg->FwRxBudget=maxRx ? maxRx : 256u;
    cfg->FwEventBudget=(t->Layout.Flags2 & 0x40) ? 64 : ((t->Layout.Flags2 & 0x80) ? 128 : 32);
    cfg->RxOffset=(USHORT)offset;
    cfg->RxPostDepth=(USHORT)t->Layout.Ring[1].Depth;
    cfg->DataReserved=RadioRxSlots;
    const struct MSG1_PAGE_MAP *pages=t->R.Domain->Plan.Pages+RING1_DMA_PAGES;
    for (unsigned i=0;i<RxEventCount;++i) cfg->EventIova[i]=pages[i].Iova;
    for (unsigned i=0;i<RxDataMax;++i) cfg->DataIova[i]=pages[RxEventCount+i].Iova;
    gN976nScanDiscovery.FwRxBudget=maxRx;
    gN976nScanDiscovery.EventBudget=cfg->FwEventBudget;
    gN976nScanDiscovery.RxBytes=cfg->DataBytes;
    gN976nScanDiscovery.RxOffset=offset;
    struct RX_PORT port={s,RxDomainOwns,RxPrepareBuffer,RxPeek,RxPublish,
                         RxSource,RxCopy,RxCommit,RxDeliver};
    if (!StillFirmware(t) || !TableIntact(t)) return 0;
    enum RX_STATUS st=RxCreditsInit(&x->Pool,t->R.Run,cfg,&port);
    if (st==RxOk) {
        USHORT hp,hc,dp,dc;
        if (!RxIndex(t,t->Layout.Ring[1].Producer,512,&hp) ||
            !RxIndex(t,t->Layout.Ring[1].Consumer,512,&hc) ||
            !RxIndex(t,t->Layout.Ring[4].Producer,512,&dp) ||
            !RxIndex(t,t->Layout.Ring[4].Consumer,512,&dc) || hp || hc || dp || dc) return 0;
        x->Configured=TRUE;
        InterlockedIncrement((volatile LONG *)&gN976nRxPrimeTiming.Sequence);
        ULONGLONG beginPrime=KeQueryInterruptTime();
        st=RxCreditsPrime(&x->Pool,&RxInitialData);
        gN976nRxPrimeTiming.Millis=(ULONG)((KeQueryInterruptTime()-beginPrime)/10000u);
        gN976nRxPrimeTiming.Target=x->Pool.DataTarget;
        gN976nRxPrimeTiming.Staged=x->Pool.InitialBatch.Staged;
        gN976nRxPrimeTiming.Committed=x->Pool.InitialBatch.Committed;
        gN976nRxPrimeTiming.Result=(ULONG)st;
        InterlockedIncrement((volatile LONG *)&gN976nRxPrimeTiming.Sequence);
    }
    gN976nScanDiscovery.LastPoolStatus=st;
    return st==RxOk && RxCreditsReady(&x->Pool);
}

NTSTATUS CtrlRadioScan(CTRL_TRANSPORT *t)
{
    if (!t || KeGetCurrentIrql()!=PASSIVE_LEVEL || !t->R.Run) return STATUS_INVALID_DEVICE_STATE;
    SCAN_DISCOVERY_RECEIPT empty={0};
    empty.Signature=0x314e4353u;
    empty.Version=1;
    empty.Bytes=sizeof(empty);
    empty.Token=t->Layout.Token;
    empty.Run=t->R.Run;
    empty.Stage=1;
    gN976nScanDiscovery=empty;
    RADIO_CONTROL_RECEIPT control={0};
    control.Signature=0x314d4352u; control.Version=1; control.Bytes=sizeof(control);
    control.Token=t->Layout.Token; control.RunLow=(ULONG)t->R.Run; control.RunHigh=(ULONG)(t->R.Run>>32);
    gN976nRadioControl=control;
    RX_LIVE *x=ExAllocatePool2(POOL_FLAG_NON_PAGED,sizeof(*x),'xScN');
    NTSTATUS status=STATUS_INSUFFICIENT_RESOURCES;
    if (!x) { gN976nScanDiscovery.Status=(ULONG)status; return status; }
    RtlZeroMemory(x,sizeof(*x));
    RADIO_SESSION *s=&x->Session;
    s->Transport=t;
    s->Completed=1;
    s->Rx=&x->Pool;
    s->RxContext=x;
    s->EventScratch=x->Scratch;
    s->ServiceOther=RxPumpData;
    struct RADIO_PORT port={s,RadioRingOwns,ScanExchange,RxCreditsUsable,RxStock};
    status=STATUS_DEVICE_PROTOCOL_ERROR;
    if (ScanCommonInit(&s->Cursor,t->R.Run)!=ScanOk) goto out;
    gN976nScanDiscovery.Stage=2;
    if (RadioReadMac(&x->Radio,&port,t->R.Run)!=RadioOk) goto out;
    gN976nScanDiscovery.Stage=3;
    if (!RxConfigure(x)) goto out;
    gN976nScanDiscovery.Stage=4;
    /* Exactly one escan during this freshly booted firmware session. Reserve
       the sync before issuing it because events can precede the IOCTL reply. */
    USHORT sync=(USHORT)(t->R.Run%65535u+1);
    if (RadioStartPassiveScan(&x->Radio,&port,N976nStockClm,RadioStockClmBytes,
                              sync,x->Work)!=RadioOk) goto out;
    gN976nScanDiscovery.Stage=5;
    ULONGLONG start=NowMs();
    while (!x->Done && !x->EventFailure && NowMs()-start<RxScanWaitMs) {
        if (ScanPumpControl(s)<0 || !RxPumpData(x,t->R.Run)) goto out;
        if (!x->Done && !x->EventFailure) {
            LARGE_INTEGER delay;
            delay.QuadPart=-10000;
            (void)KeWaitForSingleObject(&t->Work,Executive,KernelMode,FALSE,&delay);
        }
    }
    if (x->EventFailure || !RadioRingOwns(s,t->R.Run) || !TableIntact(t)) goto out;
    if (!x->Done) { status=STATUS_IO_TIMEOUT; goto out; }
    gN976nScanDiscovery.Stage=6;
    status=STATUS_SUCCESS;
out:
    gN976nScanDiscovery.Radio=x->Radio;
    gN976nScanDiscovery.RadioStatus=x->Radio.Status;
    gN976nScanDiscovery.PoolFault=x->Pool.Fault;
    gN976nScanDiscovery.PostedEvent=x->Pool.PostedEvents;
    gN976nScanDiscovery.PostedData=x->Pool.PostedData;
    gN976nScanDiscovery.EventCpl=x->Pool.EventCompletions;
    gN976nScanDiscovery.DataCpl=x->Pool.DataCompletions;
    gN976nScanDiscovery.Status=(ULONG)status;
    gN976nRadioControl.Radio=x->Radio;
    /* x has CPU bookkeeping only. The PCIe device knows only the private
       domain's allocations, which CtlFinish fences/pins after this return. */
    ExFreePoolWithTag(x,'xScN');
    return status;
}
