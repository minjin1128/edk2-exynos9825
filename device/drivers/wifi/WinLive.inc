// SPDX-License-Identifier: MIT
// Compiled in CtrlTransport.c after SCAN1 RX and NETTX. All MMIO/ring operations
// are serialized on the one thread for this ACPI port. WDF owns the IRQs.
#include "WinOwner.h"
#include "RxSaved.h"
#include "RingDiag.h"
#include "ResetTrace.h"
#include "WdiBoundary.h"
enum RADIO_STATUS WinRadioPrepare(struct RADIO_RUN *,const struct RADIO_PORT *,
                                 const UCHAR *,ULONG,USHORT,UCHAR *);
enum RADIO_STATUS WinRadioScan(struct RADIO_RUN *,const struct RADIO_PORT *,USHORT,UCHAR *);
enum { WinQueueLimit=64, WinFrameLimit=96, WinScanDrainMs=20000 };
typedef struct { LIST_ENTRY List; WIN_PORT_WORK Work; void *Arg; } WIN_REQUEST;
typedef struct { LIST_ENTRY List; ULONG Bytes; BOOLEAN Event; UCHAR IfId; USHORT Flags; ULONGLONG Seq; unsigned GateAttempt,GateKind; UCHAR Data[1]; } WIN_FRAME;
typedef struct {
    RX_LIVE Rx;
    TX_LIVE Tx;
    struct RADIO_PORT RadioPort;
    LIST_ENTRY Frames;
    ULONG FramesQueued;
    ULONG LastIrq;
    ULONGLONG RetryAt, LastTick;
    USHORT ActiveScan;
    BOOLEAN Cancelled, SecretDirty;
    UCHAR UsedSync[0x10000/8], FrameCopy[TxStaPayload+14];
    PULONG SecretPages[3];
    ULONGLONG ScanAt, RxCut, RxAssociation, ClosedLink, OpenDeadline;
    WIN_RING_DIAG RingDiag;
    RX_EVIDENCE Evidence;
    ULONGLONG EvidenceStartCursor;
    ULONG EvidenceInitial[10];
    ULONG SavedFacts;
    ULONGLONG LastFactCheck;
    RX_TRACE_RECORD *Trace;
    ULONGLONG TraceStart, TracePollAt, TraceAssoc, JoinStartUtc;
    ULONG TraceAttempt, TraceHeaderBase;
    BOOLEAN TraceProgressSaved, TraceLateSaved, CounterEndPending;
    FW_RX_COUNTERS BeforeCounters;
    RX_SAVED CounterEnd;
    UCHAR CounterReply[RctlMaxOutput];
    BOOLEAN OpenResetPending;
    ULONG BurstLeft, BurstDeferred;
    ULONGLONG BurstAt[3], BurstSlot[3];
} WIN_LIVE;
#if defined(_MSC_VER) && defined(_M_ARM64)
// SPDX-License-Identifier: MIT
// Called only on the one serializing worker, before WinExitGate. Never walk
// adapter pointers or mapped I/O here. ISR watermarks are independent samples.
static WIN_LIVE *P425Live;
static CTRL_TRANSPORT *P425Transport;
static void P425Begin(WIN_OWNER *o,WIN_LIVE *x)
{
    if (ReadAcquire(&P425Life)!=1 || P425Run!=o->Run || P425Device!=o->Device ||
        InterlockedCompareExchange(&P425Life,-2,1)!=1) return;
    P425Owner=PsGetCurrentThread();
    P425Live=x; P425Transport=o->Transport;
    P425Lp=P425Cpu();
    P425R.worker_ms=P425Ms();
    P425Since=P425Now();
    InterlockedExchange(&P425Life,2);
}
static void P425Point(P425_POINT *p)
{
    WIN_LIVE *x=P425Live;
    CTRL_TRANSPORT *t=P425Transport;
    p->ms=P425Ms(); p->phase=P425R.phase; p->lp=P425Cpu(); p->loops=P425R.loops;
    if (t) {
        ULONGLONG a=(ULONGLONG)ReadAcquire64(&t->IrqWatermark);
        ULONGLONG b=(ULONGLONG)ReadAcquire64(&t->TxIrqWatermark);
        p->irq=(unsigned)ReadAcquire(&t->Serial);
        p->irq_tx=(unsigned)(b>>32); p->covered_tx=(unsigned)b&0xffffu;
        p->irq_rx=(unsigned)(a>>32); p->covered_rx=(unsigned)(a>>16)&0xffffu;
        p->covered_control=(unsigned)a&0xffffu;
    }
    if (!x) return;
    TX_LIVE *tx=&x->Tx;
    struct TX_STA *s=&tx->Sta;
    p->control_got=(unsigned)x->Rx.Session.Cursor.Hgot;
    p->control_fault=x->Rx.Session.Cursor.Fault;
    p->rx_got=(unsigned)x->Rx.Dgot; p->rx_seen=(unsigned)x->Rx.Dseen;
    p->rx_data=(unsigned)x->Rx.Pool.DataCompletions; p->rx_posted=(unsigned)x->Rx.Pool.PostedData;
    p->rx_short=x->Rx.IncompleteHeaders; p->rx_queued=x->FramesQueued;
    p->tx_state=(unsigned)s->State; p->tx_reason=(unsigned)s->Reason;
    p->tx_status=(unsigned)s->FirmwareStatus; p->tx_wlan=s->LastWlanStatus;
    p->tx_last_rc=(unsigned)tx->LastOutcome;
    p->tx_serial=s->Serial; p->tx_completed=s->Completed;
    p->tx_pending=(s->State==TxCreating || s->State==TxInFlight || s->State==TxRetiring);
    p->tx_age_ms=s->StartMs ? p->ms-(unsigned)s->StartMs:0;
    p->tx_last_ms=(unsigned)s->LastMs; p->tx_have_status=(unsigned)s->HaveStatus;
    p->tx_creating=(unsigned)s->Creating; p->tx_irq_at_post=(unsigned)s->IrqAtPost;
    p->tx_end=(unsigned)s->H2dEnd;
    p->flow_put=(unsigned)tx->FlowPut; p->flow_got=(unsigned)tx->FlowGot;
    p->tx_got=(unsigned)tx->TxGot; p->tx_visible=(unsigned)tx->TxVisible;
    p->tx_seen_irq=(unsigned)tx->TxIrq; p->tx_close=tx->Closing;
    p->tx_reopen=tx->Reopen; p->frame_held=(tx->Frame!=NULL);
}
static unsigned P425Total(unsigned i)
{
    return (unsigned)((((ULONGLONG)P425R.times[i].ticks_hi<<32)|P425R.times[i].ticks_lo)/10u);
}
static void P425Sample(int final)
{
    if (!P425Mine()) return;
    unsigned ms=(unsigned)(P425Since/10000u);
    if (!final && P425R.sample_count && ms-P425SampleAt<1000u) return;
    P425SampleAt=ms;
    P425_POINT point={0};
    P425Point(&point);
    P425_SAMPLE *p=&P425R.samples[P425R.sample_count%16u];
    p->ms=point.ms; p->lp=point.lp; p->loops=point.loops; p->irq=point.irq;
    p->rx_got=point.rx_got; p->flow_put=point.flow_put; p->flow_got=point.flow_got;
    p->tx_got=point.tx_got; p->tx_visible=point.tx_visible; p->tx_state=point.tx_state;
    p->tx_age_ms=point.tx_pending?point.tx_age_ms:0;
    p->marker_retries=P425R.marker_sum+P425R.marker_epoch+P425R.marker_both;
    p->table_count=P425R.times[10].count;
    p->table_us=P425Total(10); p->active_us=P425Total(9); p->wait_us=P425Total(8);
    ++P425R.sample_count;
}
static void P425Freeze(WIN_OWNER *o,NTSTATUS status,unsigned step,unsigned ready)
{
    if (!P425Mine() || o->Run!=P425Run) return;
    P425Point(&P425R.last);
    P425Phase(0);
    P425R.status=(unsigned)status; P425R.exit_step=step;
    P425R.terminal=P425Live ? P425Live->Rx.Session.Terminal:0;
    P425R.bad_link=(unsigned)ReadAcquire(&o->Transport->BadLink);
    P425R.closing=(unsigned)ReadAcquire(&o->Closing);
    P425R.ready=ready;
    P425R.flags=P425Live?1u:0u;
    P425Sample(1);
    P425R.stop_ms=P425Ms();
    P425Live=NULL; P425Transport=NULL;
    KeMemoryBarrier();
    P425R.frozen=1;
    InterlockedExchange(&P425Life,3);
}
#endif


// SPDX-License-Identifier: MIT
// Single PASSIVE owner only. This snapshot survives WIN_LIVE teardown.
// No packet content, device pointers or network identifiers.
enum { WinRxQuantum=16 };
C_ASSERT(WinFrameLimit >= WinRxQuantum+63);
typedef struct {
    ULONG Version, RunLow, RunHigh, HighWater;
    ULONG BudgetStops, DataStops, EventStops, FullGuard;
    ULONG SameIrq, DataQueued, EventsQueued, AllocFail;
    ULONG Fault, PoolStatus, PendingData, PendingControl;
} WIN_RX_BURST;
volatile WIN_RX_BURST gN976nRxBurst;
C_ASSERT(sizeof(WIN_RX_BURST)==16*sizeof(ULONG));

static void WinBurstCount(volatile ULONG *count)
{
    if (*count!=MAXULONG) *count=*count+1;
}

static void WinBurstStart(WIN_LIVE *x,ULONGLONG run)
{
    WIN_RX_BURST fresh={0};
    fresh.Version=0x04220001u;
    fresh.RunLow=(ULONG)run;
    fresh.RunHigh=(ULONG)(run>>32);
    gN976nRxBurst=fresh;
    x->BurstLeft=WinRxQuantum;
    x->BurstDeferred=0;
}

// Called after the physical IRQ window has been checked, before a completion
// can be consumed. Never call WinFrames from inside a scan/TX/control callback.
// The legacy scan-only probe has no Windows delivery queue.
static int WinFrameRoom(void *context,RADIO_U64 run,int eventSlot)
{
    RADIO_SESSION *s=context;
    RX_LIVE *rx=s->RxContext;
    if (!rx || !rx->Deliver) return 1;
    WIN_OWNER *o=rx->Listener;
    WIN_LIVE *x=o ? o->Live : NULL;
    if (!x || &x->Rx!=rx || &rx->Session!=s || run!=o->Run ||
        x->FramesQueued>WinFrameLimit) return -1;
    if (eventSlot) {
        if (x->FramesQueued<WinFrameLimit) return 1;
        if (!(x->BurstDeferred&2u)) WinBurstCount(&gN976nRxBurst.EventStops);
        x->BurstDeferred|=2u;
    } else {
        // Keep at least one complete control ring in reserve. Account even
        // for pre-association data, so a burst of rejected data stays finite.
        if (x->BurstLeft && x->FramesQueued<WinRxQuantum) {
            --x->BurstLeft;
            return 1;
        }
        if (!(x->BurstDeferred&1u))
            WinBurstCount(x->BurstLeft?&gN976nRxBurst.DataStops:&gN976nRxBurst.BudgetStops);
        x->BurstDeferred|=1u;
    }
    return 0;
}

static BOOLEAN WinBurstFail(RX_LIVE *rx,ULONG reason)
{
#if defined(_MSC_VER) && defined(_M_ARM64)
    P425Fault(1106,reason);
#endif

    gN976nRxBurst.Fault=reason;
    gN976nRxBurst.PoolStatus=(ULONG)rx->Pool.Fault;
    gN976nRxBurst.PendingData=(ULONG)(rx->Dseen-rx->Dgot);
    gN976nRxBurst.PendingControl=(ULONG)(rx->Session.Cursor.Dvisible-rx->Session.Cursor.Dgot);
    return FALSE;
}

// A later partial slot must not inherit the previous slot's deadline. Keep
// the control, data and credit clocks separate so unrelated progress cannot
// hide a stalled ring. Voluntary deferral does not renew an existing deadline.
static BOOLEAN WinBurstDeadline(WIN_LIVE *x,ULONGLONG now)
{
    RX_LIVE *rx=&x->Rx;
    ULONGLONG oldest=0;
    for (unsigned i=0;i<3;++i) {
        ULONGLONG slot=(i==0)?rx->Dgot:((i==1)?rx->Session.Cursor.Dgot:0);
        int pending=(i==0)?slot<rx->Dseen:
                    ((i==1)?slot<rx->Session.Cursor.Dvisible:!RxCreditsReady(&rx->Pool));
        if (!pending || slot!=x->BurstSlot[i]) x->BurstAt[i]=0;
        if (!pending) continue;
        if (!x->BurstAt[i]) {
            if (x->BurstDeferred&(1u<<i)) continue;
            x->BurstAt[i]=now;
            x->BurstSlot[i]=slot;
        }
        ULONGLONG start=x->BurstAt[i];
        if (now<start || now-start>=MSG1_DEADLINE_MS) return WinBurstFail(rx,4);
        if (!oldest || start<oldest) oldest=start;
    }
    x->RetryAt=oldest;
    return TRUE;
}


void WinPortInit(WIN_OWNER *o,WDFDEVICE device)
{
    KeInitializeSpinLock(&o->Lock);
    KeInitializeEvent(&o->Started,NotificationEvent,FALSE);
    KeInitializeEvent(&o->Published,NotificationEvent,FALSE);
    KeInitializeEvent(&o->Wake,SynchronizationEvent,FALSE);
    InitializeListHead(&o->Queue);
    o->Device=device;
}
NTSTATUS WinTransportSetHooks(WDFDEVICE d,const WIN_PORT_HOOKS *hooks)
{
    if (!d || !hooks || !hooks->OnReady || !hooks->OnFrame || !hooks->OnClosing) return STATUS_INVALID_PARAMETER;
    WIN_OWNER *o=WinPortOwner(d);
    KIRQL irql;
    KeAcquireSpinLock(&o->Lock,&irql);
    NTSTATUS s=STATUS_INVALID_DEVICE_STATE;
    if (!o->Registered && !o->Run && !o->Closing) {
        o->Hooks=*hooks; o->Registered=TRUE; s=STATUS_SUCCESS;
    }
    KeReleaseSpinLock(&o->Lock,irql);
    return s;
}
// Wake is a synchronization event embedded in the WDF device, independent
// of the per-run worker allocation. A signal before WaitAny remains pending.
// A stale kick owns nothing and cannot make a packet valid.
void WinTransportTxWake(WDFDEVICE d,ULONGLONG run)
{
    if (!d || !run || KeGetCurrentIrql()>DISPATCH_LEVEL) return;
    WIN_OWNER *o=WinPortOwner(d);
    KIRQL irql;
    KeAcquireSpinLock(&o->Lock,&irql);
    if (o->Ready && !o->Closing && o->Run==run)
        KeSetEvent(&o->Wake,IO_NO_INCREMENT,FALSE);
    KeReleaseSpinLock(&o->Lock,irql);
}

NTSTATUS WinTransportQueue(WDFDEVICE d,WIN_PORT_WORK work,void *arg)
{
    if (!d || !work || KeGetCurrentIrql()>DISPATCH_LEVEL) return STATUS_INVALID_PARAMETER;
    WIN_OWNER *o=WinPortOwner(d);
    WIN_REQUEST *r=ExAllocatePool2(POOL_FLAG_NON_PAGED,sizeof(*r),'qWcN');
    if (!r) return STATUS_INSUFFICIENT_RESOURCES;
    r->Work=work; r->Arg=arg;
    NTSTATUS s=STATUS_DEVICE_NOT_READY;
    KIRQL irql;
    KeAcquireSpinLock(&o->Lock,&irql);
    if (o->Ready && !o->Closing) {
        if (o->Queued<WinQueueLimit) {
            InsertTailList(&o->Queue,&r->List); ++o->Queued;
            KeSetEvent(&o->Wake,IO_NO_INCREMENT,FALSE);
            s=STATUS_SUCCESS;
        } else s=STATUS_DEVICE_BUSY;
    }
    KeReleaseSpinLock(&o->Lock,irql);
    if (s!=STATUS_SUCCESS) ExFreePoolWithTag(r,'qWcN');
    return s;
}
static WIN_REQUEST *PopRequest(WIN_OWNER *o)
{
    WIN_REQUEST *r=NULL;
    KIRQL irql;
    KeAcquireSpinLock(&o->Lock,&irql);
    if (!IsListEmpty(&o->Queue)) {
        PLIST_ENTRY e=RemoveHeadList(&o->Queue);
        --o->Queued; r=CONTAINING_RECORD(e,WIN_REQUEST,List);
    }
    KeReleaseSpinLock(&o->Lock,irql);
    return r;
}
NTSTATUS WinTransportStation(WDFDEVICE d,ULONGLONG *run,UCHAR mac[6])
{
    if (!d || !run || !mac) return STATUS_INVALID_PARAMETER;
    WIN_OWNER *o=WinPortOwner(d);
    KIRQL irql;
    KeAcquireSpinLock(&o->Lock,&irql);
    NTSTATUS s=STATUS_DEVICE_NOT_READY;
    if (o->Ready && !o->Closing) { *run=o->Run; RtlCopyMemory(mac,o->Mac,6); s=STATUS_SUCCESS; }
    KeReleaseSpinLock(&o->Lock,irql);
    return s;
}
static WIN_LIVE *WinCurrent(WDFDEVICE d,ULONGLONG run)
{
    if (!d || !run || KeGetCurrentIrql()!=PASSIVE_LEVEL) return NULL;
    WIN_OWNER *o=WinPortOwner(d);
    if (PsGetCurrentThread()!=o->Worker || o->Run!=run || ReadAcquire(&o->Closing) ||
        !o->Live) return NULL;
    WIN_LIVE *x=o->Live;
    return x->Rx.Session.Terminal ? NULL : x;
}
static int WinExchangeAt(void *d,RADIO_U64 run,RADIO_U32 cmd,const RADIO_U8 *input,
                         RADIO_U16 size,RADIO_U8 *out,RADIO_U16 cap,RADIO_U16 *actual,RADIO_I32 *fw,
                         ULONG site,RADIO_U64 assoc)
{
    WIN_LIVE *x=WinCurrent((WDFDEVICE)d,run);
    if (!x || !actual || !fw || x->SecretDirty) return 0;
    return ExchangeAt(&x->Rx.Session,run,cmd,input,size,out,cap,actual,fw,site,
                      site==ObsStation ? x->RxAssociation : assoc);
}
#include "RxSave.inc"
#include "WinRxTrace.inc"

static void WinCopyFrame(void *context,ULONGLONG run,const struct RX_FRAME *frame,const UCHAR *bytes)
{
    WIN_OWNER *o=context;
    WIN_LIVE *x=o->Live;
    if (!x || run!=o->Run || !frame->Bytes || frame->Bytes>RxBufferBytes) {
#if defined(_MSC_VER) && defined(_M_ARM64)
        if (x) x->Rx.Session.Terminal=(P425Fault(1248,0),TRUE);
#else
        if (x) x->Rx.Session.Terminal=TRUE;
#endif
        return;
    }
    if (!o->Registered || ReadAcquire(&o->Closing) || (frame->Kind==RxEvent && frame->IfId)) return;
    unsigned kind=0,attempt=0;
    if (frame->Kind==RxData && x->Trace && !x->Trace->Finished) {
        kind=RxPathClassify(bytes,frame->Bytes,12);
        attempt=x->TraceAttempt;
        RxPathMark(run,x->TraceAssoc,RxRetiredFrame,kind);
    }
    if (frame->Kind==RxData && (!x->RxAssociation || x->Rx.Dgot<=x->RxCut)) {
        if (kind) GateRecord(run,attempt,kind,!x->RxAssociation?GateNoAssociation:GateCut,GateSample(o->Device));
        return;
    }
    if (x->FramesQueued>=WinFrameLimit) {
        WinBurstCount(&gN976nRxBurst.FullGuard);
        if (kind) GateRecord(run,attempt,kind,GateFrameLimit,GateSample(o->Device));
#if defined(_MSC_VER) && defined(_M_ARM64)
        x->Rx.Session.Terminal=(P425Fault(1265,0),TRUE); return;
#else
        x->Rx.Session.Terminal=TRUE; return;
#endif
    }
    WIN_FRAME *f=ExAllocatePool2(POOL_FLAG_NON_PAGED,FIELD_OFFSET(WIN_FRAME,Data)+frame->Bytes,'fWcN');
    if (!f) {
        if (kind) GateRecord(run,attempt,kind,GateAllocate,GateSample(o->Device));
        WinBurstCount(&gN976nRxBurst.AllocFail);
#if defined(_MSC_VER) && defined(_M_ARM64)
        x->Rx.Session.Terminal=(P425Fault(1271,0),TRUE); return;
#else
        x->Rx.Session.Terminal=TRUE; return;
#endif
    }
    f->GateKind=kind; f->GateAttempt=attempt;
    f->Bytes=frame->Bytes; f->Event=frame->Kind==RxEvent;
    f->Seq=x->Rx.Dgot; f->IfId=frame->IfId; f->Flags=frame->Flags;
    RtlCopyMemory(f->Data,bytes,f->Bytes);
    InsertTailList(&x->Frames,&f->List); ++x->FramesQueued;
    if (x->FramesQueued>gN976nRxBurst.HighWater) gN976nRxBurst.HighWater=x->FramesQueued;
    WinBurstCount(f->Event?&gN976nRxBurst.EventsQueued:&gN976nRxBurst.DataQueued);
}
static void WinFrames(WIN_OWNER *o,BOOLEAN deliver)
{
    WIN_LIVE *x=o->Live;
    // A subscriber may launch a serialized control operation, appending new
    // frames. Limit this pass to the original batch so tasks/teardown progress.
    ULONG count=x->FramesQueued;
    while (count--) {
        PLIST_ENTRY e=RemoveHeadList(&x->Frames);
        WIN_FRAME *f=CONTAINING_RECORD(e,WIN_FRAME,List);
        --x->FramesQueued;
        BOOLEAN show=deliver && !ReadAcquire(&o->Closing) && !x->Rx.Session.Terminal;
        if (f->Event && x->ActiveScan) {
            N976N_ESCAN_EVENT result;
            N976N_ESCAN_RESULT kind=N976nDecodeEscanEvent(f->Data,f->Bytes,x->ActiveScan,&result);
            if (kind==N976nEscanOk || kind==N976nEscanCompleted || kind==N976nEscanFirmwareStatus) {
                if (x->Cancelled) show=FALSE;
                if (kind!=N976nEscanOk) FlEvent(o->Device,LossRadioTerminal,x->ActiveScan,0,(unsigned)(NowMs()-x->ScanAt));
                if (kind!=N976nEscanOk) { x->ActiveScan=0; x->Cancelled=FALSE; }
            }
        }
        if (show && f->Event && o->Hooks.OnFrame) o->Hooks.OnFrame(o->Device,o->Run,TRUE,f->Data,f->Bytes);
        if (!f->Event) {
            unsigned sample=f->GateKind?GateSample(o->Device):0u;
            unsigned reason;
            if (!show) reason=GateHidden;
            else if (!x->RxAssociation) reason=GateLateNoAssociation;
            else if (f->Seq<=x->RxCut) reason=GateLateCut;
            else if (!o->Hooks.OnData) reason=GateNoHook;
            else reason=o->Hooks.OnData(o->Device,o->Run,f->IfId,f->Flags,f->Data,f->Bytes);
            if (f->GateKind) GateRecord(o->Run,f->GateAttempt,f->GateKind,reason,sample);
        }
        RtlSecureZeroMemory(f->Data,f->Bytes);
        ExFreePoolWithTag(f,'fWcN');
    }
}
NTSTATUS WinTransportScan(WDFDEVICE d,ULONGLONG run,USHORT sync)
{
    WIN_LIVE *x=WinCurrent(d,run);
    if (!x || !sync || !x->Rx.Radio.UpConfirmed) return STATUS_DEVICE_NOT_READY;
    if (x->ActiveScan) return STATUS_DEVICE_BUSY;
    UCHAR mask=(UCHAR)(1u<<(sync%8));
    if (x->UsedSync[sync/8]&mask) return STATUS_INVALID_PARAMETER;
    x->UsedSync[sync/8]|=mask;
    x->ActiveScan=sync; x->Cancelled=FALSE; x->ScanAt=NowMs();
    FlEvent(d,LossRadioBegin,sync,0,0);
    enum RADIO_STATUS rc=WinRadioScan(&x->Rx.Radio,&x->RadioPort,sync,x->Rx.Work);
    if (rc==RadioOk) return STATUS_SUCCESS;
    FlEvent(d,LossRadioRejected,sync,0,(unsigned)(NowMs()-x->ScanAt));
    x->ActiveScan=0;
    // A retired explicit FW rejection cannot have partially committed the escan.
#if defined(_MSC_VER) && defined(_M_ARM64)
    if (rc!=RadioFirmwareError) x->Rx.Session.Terminal=(P425Fault(1331,0),TRUE);
#else
    if (rc!=RadioFirmwareError) x->Rx.Session.Terminal=TRUE;
#endif
    return rc==RadioFirmwareError ? STATUS_UNSUCCESSFUL : STATUS_DEVICE_PROTOCOL_ERROR;
}
NTSTATUS WinTransportStopScan(WDFDEVICE d,ULONGLONG run,USHORT sync)
{
    WIN_LIVE *x=WinCurrent(d,run);
    if (!x) return STATUS_DEVICE_NOT_READY;
    if (!sync || x->ActiveScan!=sync) return STATUS_NOT_FOUND;
    // The caller may now finish the Windows request. Retain the firmware sync
    // and consume its final event before launching another scan on the radio.
    if (x->Cancelled) return STATUS_SUCCESS;
    x->Cancelled=TRUE;
    FlEvent(d,LossRadioCancelled,sync,0,(unsigned)(NowMs()-x->ScanAt));
    // KOR12 wl_cfgscan_scan_abort uses WLC_SCAN and a one-channel list
    // containing the -1 sentinel. The v2 header length includes C struct pad.
    UCHAR req[74]={0};
    USHORT n=x->Rx.Radio.ScanVersion==2 ? 74 : 66;
    if (n==74) req[2]=76;
    req[n-6]=1;
    req[n-2]=0xff; req[n-1]=0xff;
    USHORT got=0; INT32 fw=0;
    if (!WinTransportExchange(d,run,50,req,n,NULL,0,&got,&fw)) return STATUS_DEVICE_PROTOCOL_ERROR;
    // A firmware rejection can race normal completion. Retain the old ID and
    // drain its attributed terminal before reuse in either case.
    return fw ? STATUS_UNSUCCESSFUL : STATUS_SUCCESS;
}
int WinStationIdle(WDFDEVICE d,ULONGLONG run,ULONGLONG association)
{
    WIN_LIVE *x=WinCurrent(d,run);
    if (!x || !association || x->RxAssociation!=association || x->ActiveScan ||
        x->FramesQueued || x->RetryAt || x->SecretDirty || x->CounterEndPending ||
        x->Tx.Link!=association || x->Tx.Closing || x->OpenResetPending ||
        x->Tx.Frame || x->Tx.Sta.State!=TxOpen) return 0;
    WIN_OWNER *o=WinPortOwner(d);
    KIRQL irql;
    KeAcquireSpinLock(&o->Lock,&irql);
    int idle=o->Ready && !o->Closing && !o->Queued;
    KeReleaseSpinLock(&o->Lock,irql);
    return idle;
}

int WinTransportExchange(void *d,RADIO_U64 run,RADIO_U32 cmd,const RADIO_U8 *input,
                         RADIO_U16 size,RADIO_U8 *out,RADIO_U16 cap,RADIO_U16 *actual,RADIO_I32 *fw)
{
    return WinExchangeAt(d,run,cmd,input,size,out,cap,actual,fw,ObsStation,0);
}
int WinJoinExchange(void *d,RADIO_U64 run,RADIO_U32 cmd,const RADIO_U8 *input,
                    RADIO_U16 size,RADIO_U8 *out,RADIO_U16 cap,RADIO_U16 *actual,RADIO_I32 *fw,
                    RADIO_U64 assoc)
{
    return WinExchangeAt(d,run,cmd,input,size,out,cap,actual,fw,ObsJoin,assoc);
}
static BOOLEAN WinSecretPages(WIN_LIVE *x,BOOLEAN acquire)
{
    CTRL_TRANSPORT *t=x->Rx.Session.Transport;
    if (!RadioRingOwns(&x->Rx.Session,t->R.Run) || !TableIntact(t)) return FALSE;
    for (ULONG i=0;i<3;i++) {
        ULONG off=i ? MSG1_RESPONSE_OFFSET+(i-1)*PAGE_SIZE : MSG1_INPUT_OFFSET;
        PULONG p=(PULONG)PayloadAt(t,t->R.Domain->Lease.FirstIova+off,PAGE_SIZE);
        if (!p || (!acquire && p!=x->SecretPages[i])) return FALSE;
        if (acquire) x->SecretPages[i]=p;
    }
    return TRUE;
}
static void WinWipePages(WIN_LIVE *x)
{
    for (ULONG i=0;i<3;i++) {
        PULONG p=x->SecretPages[i];
        for (ULONG j=0;j<PAGE_SIZE/sizeof(ULONG);j++) WRITE_REGISTER_ULONG(p+j,0);
    }
    KeMemoryBarrier();
    x->SecretDirty=FALSE;
    RtlZeroMemory(x->SecretPages,sizeof(x->SecretPages));
}
int WinTransportSecretExchange(void *d,RADIO_U64 run,RADIO_U32 cmd,const RADIO_U8 *input,
                               RADIO_U16 size,RADIO_U8 *out,RADIO_U16 cap,
                               RADIO_U16 *actual,RADIO_I32 *fw)
{
    WIN_LIVE *x=WinCurrent((WDFDEVICE)d,run);
    // Secret SETs have no CPU response output. No helper allocates a response
    // scratch for capacity zero. The upper producer owns and scrubs its key blob.
    if (!x || !actual || !fw || !input || !size || out || cap || cmd!=263 ||
        x->SecretDirty || !WinSecretPages(x,TRUE)) return 0;
    x->SecretDirty=TRUE;
    if (!ExchangeAt(&x->Rx.Session,run,cmd,input,size,NULL,0,actual,fw,ObsProtected,x->RxAssociation) ||
        !WinSecretPages(x,FALSE)) {
#if defined(_MSC_VER) && defined(_M_ARM64)
        x->Rx.Session.Terminal=(P425Fault(1417,0),TRUE);
#else
        x->Rx.Session.Terminal=TRUE;
#endif
        return 0;
    }
    WinWipePages(x); // The private credit has retired and has not been reposted.
    return 1;
}
void WinPortScrubFenced(WIN_OWNER *o,BOOLEAN contained)
{
    WIN_LIVE *x=o->Live;
    // Pinned allocations outlive WDF. VAs were saved while plan, token and
    // guard table agreed, before DMA publication; Pin has cleared the plan.
    if (contained && x && x->SecretDirty) WinWipePages(x);
}
NTSTATUS WinTransportSetRadio(WDFDEVICE d,BOOLEAN up)
{
    if (!d) return STATUS_INVALID_PARAMETER;
    WIN_OWNER *o=WinPortOwner(d);
    WIN_LIVE *x=WinCurrent(d,o->Run);
    if (!x) return STATUS_DEVICE_NOT_READY;
    if (x->Rx.Radio.UpConfirmed==(UCHAR)!!up) return STATUS_SUCCESS;
    if (x->ActiveScan || x->Tx.Sta.Run) return STATUS_DEVICE_BUSY;
    UCHAR arg[4]={(UCHAR)!!up}, observed[4]={0};
    USHORT n=0; INT32 fw=0;
    if (!WinTransportExchange(d,o->Run,up?2:3,arg,4,NULL,0,&n,&fw) || fw) return STATUS_UNSUCCESSFUL;
    arg[0]=0;
    if (!WinTransportExchange(d,o->Run,162,arg,4,observed,4,&n,&fw) || fw || n!=4 ||
        observed[0]!=(UCHAR)!!up || observed[1] || observed[2] || observed[3]) {
#if defined(_MSC_VER) && defined(_M_ARM64)
        x->Rx.Session.Terminal=(P425Fault(1444,0),TRUE); return STATUS_DEVICE_PROTOCOL_ERROR;
#else
        x->Rx.Session.Terminal=TRUE; return STATUS_DEVICE_PROTOCOL_ERROR;
#endif
    }
    x->Rx.Radio.UpConfirmed=(UCHAR)!!up;
    return STATUS_SUCCESS;
}
int WinTransportFlowOpen(WDFDEVICE d,ULONGLONG run,ULONGLONG link,const UCHAR peer[6],
                         void *ctx,WIN_PORT_ASSOCIATED associated)
{
    WIN_LIVE *x=WinCurrent(d,run);
    if (!x || !x->Rx.Radio.UpConfirmed || link==x->ClosedLink) return TxBadArgument;
    return TxOpenStation(&x->Tx,&x->Rx.Session,ctx,associated,link,x->Rx.Radio.Mac,peer);
}
int WinTransportFlowSubmit(WDFDEVICE d,ULONGLONG run,ULONGLONG link,const UCHAR *frame,USHORT bytes)
{
    WIN_LIVE *x=WinCurrent(d,run);
    if (!x || x->Tx.Closing || x->OpenResetPending || !frame || x->Tx.Link!=link || !link || bytes<=14 || bytes>sizeof(x->FrameCopy))
        return TxBadArgument;
    if (x->Tx.Frame) return TxWouldBlock;
    RtlCopyMemory(x->FrameCopy,frame,bytes);
    enum TX_OUTCOME rc=TxSubmitFrame(&x->Tx,x->FrameCopy,bytes);
    if (rc==TxBadArgument || rc==TxWouldBlock) RtlSecureZeroMemory(x->FrameCopy,bytes);
    return rc;
}
int WinTransportFlowPump(WDFDEVICE d,ULONGLONG run,ULONGLONG link)
{
    WIN_LIVE *x=WinCurrent(d,run);
    if (!x || !link || x->Tx.Link!=link) return TxBadArgument;
    if (x->Tx.Closing) return TxPending;
    enum TX_OUTCOME rc=TxPumpStation(&x->Tx);
    if (rc==TxAccepted && x->Tx.Reopen && !x->Tx.Sta.Completed) {
        x->OpenResetPending=TRUE;
        x->OpenDeadline=NowMs()+MSG1_DEADLINE_MS;
        x->Tx.Reopen=FALSE;
    }
    if (x->OpenResetPending && rc!=TxLost) {
        USHORT wr,rd;
        CTRL_TRANSPORT *t=x->Rx.Session.Transport;
        if (NowMs()>=x->OpenDeadline || !RxIndex(t,x->Tx.Fp,TxStaDepth,&wr) || wr ||
            !RxIndex(t,x->Tx.Fc,TxStaDepth,&rd) || (rd && rd!=x->Tx.OldWr)) {
#if defined(_MSC_VER) && defined(_M_ARM64)
            x->Rx.Session.Terminal=(P425Fault(1483,0),TRUE); return TxLost;
#else
            x->Rx.Session.Terminal=TRUE; return TxLost;
#endif
        }
        if (rd) return TxPending;
        x->OpenResetPending=FALSE; rc=TxAccepted;
    }
    if (!x->Tx.Frame) RtlSecureZeroMemory(x->FrameCopy,sizeof(x->FrameCopy));
    return rc;
}
int WinTransportFlowClose(WDFDEVICE d,ULONGLONG run,ULONGLONG link)
{
    WIN_LIVE *x=WinCurrent(d,run);
    if (!x || !link) return -1;
    TX_LIVE *tx=&x->Tx;
    if (!tx->Sta.Run) return 1;
    if (tx->Link!=link || (x->ClosedLink && x->ClosedLink==link)) return -1;
    if (!tx->Closing) {
        tx->Closing=TRUE;
        tx->Delete.Start=NowMs();
    }
#if defined(_MSC_VER) && defined(_M_ARM64)
    if (NowMs()-tx->Delete.Start>=MSG1_DEADLINE_MS) { P425Fault(1502,0); goto fault; }
#else
    if (NowMs()-tx->Delete.Start>=MSG1_DEADLINE_MS) goto fault;
#endif
    // Continue retiring the submitted packet even after the OS cancelled its
    // send. No upper frame pointer is used, and no new publication is admitted.
#if defined(_MSC_VER) && defined(_M_ARM64)
    if (TxPumpStation(tx)==TxLost || tx->Sta.State==TxFenced) { P425Fault(1505,0); goto fault; }
#else
    if (TxPumpStation(tx)==TxLost || tx->Sta.State==TxFenced) goto fault;
#endif
    if (tx->Sta.State==TxCreating || tx->Sta.State==TxInFlight || tx->Sta.State==TxRetiring) return 0;
#if defined(_MSC_VER) && defined(_M_ARM64)
    if (tx->Frame || tx->Sta.State!=TxOpen) { P425Fault(1507,0); goto fault; }
#else
    if (tx->Frame || tx->Sta.State!=TxOpen) goto fault;
#endif
    if (!tx->Delete.Posted) {
        // All TX status and the data ring consumer must have retired. A ring
        // pointer observed on its own cannot close the association.
        if (TxConsumed(tx,run,0,tx->FlowPut)!=1 || tx->FlowGot!=tx->FlowPut ||
#if defined(_MSC_VER) && defined(_M_ARM64)
            tx->TxGot!=tx->TxVisible) { P425Fault(1512,0); goto fault; }
#else
            tx->TxGot!=tx->TxVisible) goto fault;
#endif
        enum TX_OUTCOME rc=WinFlowDeleteStart(&tx->Delete,&tx->Sta,NowMs());
        if (rc==TxWouldBlock || rc==TxPending) return 0;
#if defined(_MSC_VER) && defined(_M_ARM64)
        { P425Fault(1515,0); goto fault; }
#else
        goto fault;
#endif
    }
    enum TX_OUTCOME rc=WinFlowDeleteProgress(&tx->Delete,&tx->Sta,NowMs());
    if (rc==TxPending) return 0;
#if defined(_MSC_VER) && defined(_M_ARM64)
    if (rc!=TxAccepted || !TableIntact(x->Rx.Session.Transport)) { P425Fault(1519,0); goto fault; }
#else
    if (rc!=TxAccepted || !TableIntact(x->Rx.Session.Transport)) goto fault;
#endif
    // Ring 3 and DMA packet IDs are shared across associations in this D0.
    // Private flow cursors reset only after this matched delete is retired.
    ULONGLONG got=tx->TxGot, visible=tx->TxVisible, irq=tx->TxIrq;
    ULONG serial=tx->Sta.Serial;
    USHORT wr=(USHORT)(tx->FlowPut%TxStaDepth);
    x->Rx.Session.FlowContext=NULL; x->Rx.Session.FlowReceive=NULL;
    RtlSecureZeroMemory(tx,sizeof(*tx)); RtlSecureZeroMemory(x->FrameCopy,sizeof(x->FrameCopy));
    tx->TxGot=got; tx->TxVisible=visible; tx->TxIrq=irq; tx->Sta.Serial=serial;
    tx->Reopen=TRUE; tx->OldWr=wr; x->ClosedLink=link; x->OpenResetPending=FALSE;
    return 1;
fault:
#if defined(_MSC_VER) && defined(_M_ARM64)
    TxStaCancel(&tx->Sta); x->Rx.Session.Terminal=(P425Fault(1531,0),TRUE);
#else
    TxStaCancel(&tx->Sta); x->Rx.Session.Terminal=TRUE;
#endif
    return -1;
}

int WinTransportCutRx(WDFDEVICE d,ULONGLONG run,ULONGLONG association)
{
    WIN_LIVE *x=WinCurrent(d,run);
    if (!x) return 0;
    RX_LIVE *rx=&x->Rx;
    CTRL_TRANSPORT *t=rx->Session.Transport;
    const struct RING1_COMMON_RING *ring=&t->Layout.Ring[4];
    USHORT dp,dc;
    x->RxAssociation=0;
    if (!rx->Configured || !RadioRingOwns(&rx->Session,run) || ring->Depth!=512 ||
        !RxIndex(t,ring->Consumer,512,&dc) || dc!=rx->Dgot%512 ||
        !ChBarrier(t) || !RxIndex(t,ring->Producer,512,&dp) || !ChBarrier(t) ||
#if defined(_MSC_VER) && defined(_M_ARM64)
        rx->Dgot>MAXULONGLONG-512) { P425Fault(1547,0); goto fault; }
#else
        rx->Dgot>MAXULONGLONG-512) goto fault;
#endif
    ULONGLONG end=rx->Dgot+(dp+512u-dc)%512u;
#if defined(_MSC_VER) && defined(_M_ARM64)
    if (end<rx->Dseen || end<x->RxCut) { P425Fault(1549,0); goto fault; }
#else
    if (end<rx->Dseen || end<x->RxCut) goto fault;
#endif
    x->RxCut=end;
    x->RxAssociation=association;
    return 1;
fault:
#if defined(_MSC_VER) && defined(_M_ARM64)
    rx->Session.Terminal=(P425Fault(1554,0),TRUE);
#else
    rx->Session.Terminal=TRUE;
#endif
    return 0;
}

static NTSTATUS WinRadioStart(WIN_OWNER *o,WIN_LIVE *x)
{
    CTRL_TRANSPORT *t=o->Transport;
    RX_LIVE *rx=&x->Rx;
    RADIO_SESSION *s=&rx->Session;
    s->Transport=t; s->Completed=1; s->Rx=&rx->Pool;
    s->RxContext=rx; s->EventScratch=rx->Scratch; s->ServiceOther=RxPumpData;
    s->Closing=&o->Closing;
    WinBurstStart(x,o->Run);
    rx->Listener=o; rx->Deliver=WinCopyFrame;
    x->RadioPort=(struct RADIO_PORT){s,RadioRingOwns,ScanExchange,RxCreditsUsable,RxStock};
    if (ScanCommonInit(&s->Cursor,t->R.Run)!=ScanOk ||
        !RxConfigure(rx) ||
        RadioReadMac(&rx->Radio,&x->RadioPort,t->R.Run)!=RadioOk ||
        WinRadioPrepare(&rx->Radio,&x->RadioPort,N976nStockClm,RadioStockClmBytes,1,rx->Work)!=RadioOk)
        return STATUS_DEVICE_PROTOCOL_ERROR;
    return STATUS_SUCCESS;
}
static BOOLEAN WinPump(WIN_OWNER *o,WIN_LIVE *x,ULONGLONG now)
{
    RX_LIVE *rx=&x->Rx;
    CTRL_TRANSPORT *t=o->Transport;
    ULONG irq=(ULONG)ReadAcquire(&t->Serial);
    if (!RadioRingOwns(&rx->Session,o->Run) || ReadAcquire(&t->BadLink)) return WinBurstFail(rx,1);
    if (x->LastIrq!=irq || x->RetryAt || x->BurstDeferred || !RxCreditsReady(&rx->Pool)) {
        if (x->BurstDeferred && x->LastIrq==irq) WinBurstCount(&gN976nRxBurst.SameIrq);
        x->LastIrq=irq;
        x->BurstDeferred=0;
        if (ScanPumpControl(&rx->Session)==ScanBad) return WinBurstFail(rx,2);
        if (!RxPumpData(rx,o->Run)) return WinBurstFail(rx,3);
        gN976nRxBurst.PendingData=(ULONG)(rx->Dseen-rx->Dgot);
        gN976nRxBurst.PendingControl=(ULONG)(rx->Session.Cursor.Dvisible-rx->Session.Cursor.Dgot);
        if (!WinBurstDeadline(x,now)) return FALSE;
    }
    if (x->ActiveScan && now-x->ScanAt>=WinScanDrainMs) {
#if defined(_MSC_VER) && defined(_M_ARM64)
        P425Fault(1592,0);
#endif

        FlEvent(o->Device,LossRadioExpired,x->ActiveScan,0,(unsigned)(now-x->ScanAt));
        return FALSE;
    }
    return !rx->Session.Terminal;
}
// SPDX-License-Identifier: MIT
// Single-use owner. There is no rearm or new DMA authority in this path.
typedef struct WIN_PORT_EXIT {
    ULONG Format, RunLow, RunHigh, Stage;
    ULONG Unexpected, Queued, Drained, Terminal;
    ULONG BadLink, External, Enqueued, Suppressed;
    ULONG Calling, Returned, Reason, Reserved;
} WIN_PORT_EXIT;
C_ASSERT(sizeof(WIN_PORT_EXIT)==64);
volatile WIN_PORT_EXIT gN976nPortExit;
static EVT_WDF_WORKITEM WinExitReport;

NTSTATUS WinExitInit(WIN_OWNER *o)
{
    WDF_OBJECT_ATTRIBUTES attr;
    WDF_WORKITEM_CONFIG config;
    WDF_WORKITEM_CONFIG_INIT(&config,WinExitReport);
    config.AutomaticSerialization=FALSE;
    WDF_OBJECT_ATTRIBUTES_INIT(&attr);
    attr.ParentObject=o->Device;
    return WdfWorkItemCreate(&config,&attr,&o->FailureWork);
}

// Linearize the worker gate against admission and all PnP close paths.
// Only a fully published, running owner can report an unexpected loss.
static void WinExitGate(WIN_OWNER *o,BOOLEAN ready,ULONG reason,ULONG terminal,ULONG badLink)
{
    WIN_PORT_EXIT e={0};
    KIRQL irql;
    KeAcquireSpinLock(&o->Lock,&irql);
    e.Format=0x04224558u;
    e.RunLow=(ULONG)o->Run;
    e.RunHigh=(ULONG)(o->Run>>32);
    e.Stage=1;
    e.Queued=o->Queued;
    e.Terminal=terminal;
    e.BadLink=badLink;
    e.External=o->ExternalClose;
    e.Unexpected=ready && o->Ready && o->Run && !o->Closing && !o->ExternalClose;
    e.Reason=e.Unexpected ? reason : 0;
    o->FailedRun=e.Unexpected ? o->Run : 0;
    InterlockedExchange(&o->Closing,1);
    o->Ready=FALSE;
    KeSetEvent(&o->Wake,IO_NO_INCREMENT,FALSE);
    gN976nPortExit=e;
    KeReleaseSpinLock(&o->Lock,irql);
}

// Called after the existing interrupt/DMA fence, media disconnect and
// completion of queued WDI requests. No blocking adapter stop from WinThread.
static void WinExitPublish(WIN_OWNER *o)
{
    WDFWORKITEM item=NULL;
    KIRQL irql;
    KeAcquireSpinLock(&o->Lock,&irql);
    gN976nPortExit.Stage=4;
    if (o->FailedRun && !o->ReportQueued) {
        if (!o->ExternalClose && o->FailedRun==o->Run && o->Closing && !o->Ready &&
            !o->Live && !o->Queued && o->FailureWork) {
            o->ReportQueued=TRUE;
            item=o->FailureWork;
            gN976nPortExit.Enqueued=1;
        } else gN976nPortExit.Suppressed=1;
    }
    KeReleaseSpinLock(&o->Lock,irql);
    if (item) WdfWorkItemEnqueue(item);
}

static void WinExitReport(WDFWORKITEM item)
{
    WDFDEVICE device=(WDFDEVICE)WdfWorkItemGetParentObject(item);
    WIN_OWNER *o=WinPortOwner(device);
    KIRQL irql;
    KeAcquireSpinLock(&o->Lock,&irql);
    if (!o->ReportQueued || o->ReportStarted || o->FailureWork!=item) {
        KeReleaseSpinLock(&o->Lock,irql);
        return;
    }
    o->ReportStarted=TRUE;
    BOOLEAN report=!o->ExternalClose && o->FailedRun && o->FailedRun==o->Run &&
                   o->Closing && !o->Ready && !o->Live && !o->Queued;
    if (report) gN976nPortExit.Calling=1;
    else gN976nPortExit.Suppressed=1;
    KeReleaseSpinLock(&o->Lock,irql);
    if (report) {
        // No driver locks, no join of the port thread, no bus reset. KMDF
        // owns this callback and the parent device until it returns.
        WdfDeviceSetFailed(device,WdfDeviceFailedNoRestart);
        gN976nPortExit.Returned=1;
    }
}

static void WinThread(void *arg)
{
    WIN_OWNER *o=arg;
    NTSTATUS status=STATUS_INSUFFICIENT_RESOURCES;
    WIN_LIVE *x=ExAllocatePool2(POOL_FLAG_NON_PAGED,sizeof(*x),'lWcN');
    o->Worker=PsGetCurrentThread();
    ObReferenceObject(o->Worker);
#if defined(_MSC_VER) && defined(_M_ARM64)
    P425Begin(o,x);
#endif

    if (x) {
        InitializeListHead(&x->Frames); o->Live=x;
        status=WinRadioStart(o,x);
    }
    KIRQL irql;
    KeAcquireSpinLock(&o->Lock,&irql);
    if (o->Closing) status=STATUS_DEVICE_NOT_READY;
    if (status==STATUS_SUCCESS) {
        RtlCopyMemory(o->Mac,x->Rx.Radio.Mac,6); o->Ready=TRUE;
    }
    o->StartStatus=status;
    KeReleaseSpinLock(&o->Lock,irql);
    KeSetEvent(&o->Started,IO_NO_INCREMENT,FALSE);
    ULONG exitStep=0;
    BOOLEAN ready=status==STATUS_SUCCESS;
    if (ready) {
        (void)KeWaitForSingleObject(&o->Published,Executive,KernelMode,FALSE,NULL);
        ready=o->StartStatus==STATUS_SUCCESS;
    }
    while (ready && !ReadAcquire(&o->Closing)) {
        x->BurstLeft=WinRxQuantum;
        exitStep=1;
        FlWorker(o->Run,1);
#if defined(_MSC_VER) && defined(_M_ARM64)
        P425Phase(1); P425Sample(0);
#endif

        FwFinishCounters(o,x);
        if (x->Rx.Session.Terminal || ReadAcquire(&o->Closing)) break;
        ULONGLONG now=NowMs();
        if (x->Trace && !x->Trace->Finished && now-x->TracePollAt>=250 && now-x->TraceStart<=45000)
            WinRxTrace(o->Device,o->Run,x->TraceAssoc,RxTracePoll,0,0,0,0,0,0,0);
        if (x->Trace && !x->Trace->Finished && now-x->TraceStart<=120000 &&
            now-x->LastFactCheck>=1000) {
            RX_PATH_COUNTS counts={0};
            x->LastFactCheck=now;
            RxPathRead(o->Run,x->TraceAssoc,&counts);
            if (counts.Facts!=x->SavedFacts) RxSave(o,x,RxSavedProgress);
        }
        exitStep=2;
        FlWorker(o->Run,2);
#if defined(_MSC_VER) && defined(_M_ARM64)
        P425Phase(2);
#endif

        if (!WinPump(o,x,now)) break;
        exitStep=3;
        FlWorker(o->Run,3);
#if defined(_MSC_VER) && defined(_M_ARM64)
        P425Phase(3);
#endif

        WinFrames(o,TRUE);
        if (x->Rx.Session.Terminal || ReadAcquire(&o->Closing)) break;
        exitStep=4;
        FlWorker(o->Run,4);
        if (o->Hooks.OnTick && now-x->LastTick>=10) {
#if defined(_MSC_VER) && defined(_M_ARM64)
            P425Phase(4); if (P425Mine()) ++P425R.tick;
#endif

            x->LastTick=now; o->Hooks.OnTick(o->Device,o->Run,now);
        } else {
            // Includes a queue wake or transport IRQ. Preserve one dispatch
            // for queued WDI work per loop, even under continuous TX.

#if defined(_MSC_VER) && defined(_M_ARM64)
            P425Phase(5); if (P425Mine()) ++P425R.fast;
#endif
            N976nWinFastTx(o->Device,o->Run);
        }
        if (x->Rx.Session.Terminal || ReadAcquire(&o->Closing)) break;
        exitStep=5;
        FlWorker(o->Run,5);
#if defined(_MSC_VER) && defined(_M_ARM64)
        P425Phase(6);
#endif

        FwFinishCounters(o,x);
        if (x->Rx.Session.Terminal || ReadAcquire(&o->Closing)) break;
        FlWorker(o->Run,6);
#if defined(_MSC_VER) && defined(_M_ARM64)
        P425Phase(7);
#endif

        WIN_REQUEST *r=PopRequest(o);
        if (r) {
#if defined(_MSC_VER) && defined(_M_ARM64)
            if (P425Mine()) ++P425R.requests;
#endif

            r->Work(o->Device,r->Arg,ReadAcquire(&o->Closing)?STATUS_DEVICE_NOT_READY:STATUS_SUCCESS);
            ExFreePoolWithTag(r,'qWcN');
            continue;
        }
        // Even a nested pump may have spent the budget or queued frames.
        // TX and one WDI dispatch get their turn before this continuation.

#if defined(_MSC_VER) && defined(_M_ARM64)
        if (x->BurstDeferred || x->FramesQueued) { if (P425Mine()) ++P425R.deferred; continue; }
#else
        if (x->BurstDeferred || x->FramesQueued) continue;
#endif

        PVOID signals[2]={&o->Wake,&o->Transport->Work};
        LARGE_INTEGER wait;
        // A completion can be IRQ-visible before its DMA header settles.
        // Poll only a retained TX slot or the original RX retry at 1 ms.
        wait.QuadPart=(x->RetryAt || x->Tx.Frame)?-10000:-100000;
        FlWorker(o->Run,7);
#if defined(_MSC_VER) && defined(_M_ARM64)
        P425Phase(8); if (P425Mine()) { if (wait.QuadPart==-10000) ++P425R.short_wait; else ++P425R.long_wait; }
#endif


#if defined(_MSC_VER) && defined(_M_ARM64)
        P425Wait(KeWaitForMultipleObjects(2,signals,WaitAny,Executive,KernelMode,FALSE,&wait,NULL));
#else
        (void)KeWaitForMultipleObjects(2,signals,WaitAny,Executive,KernelMode,FALSE,&wait,NULL);
#endif

    }

#if defined(_MSC_VER) && defined(_M_ARM64)
    P425Freeze(o,status,exitStep,ready);
#endif
    FlStop(o->Device,LossWorkerGate,exitStep,
        ((x && x->Rx.Session.Terminal)?1u:0u) | (ReadAcquire(&o->Transport->BadLink)?2u:0u) |
        (ReadAcquire(&o->Closing)?4u:0u) | (ready?8u:0u));
    WinExitGate(o,ready,exitStep,x && x->Rx.Session.Terminal,
                (ULONG)ReadAcquire(&o->Transport->BadLink));
    WdiLifeBoundary(o->Device,LifeGate);
    ResetLifecycle(ResetWorkerGate);
    // Join ISR/DPC, revoke BME, verify SysMMU block and pin if unresolved
    // before delivering teardown or returning ownership to any upper sender.
    WinPortFence(o->Device);
    gN976nPortExit.Stage=2;
    WdiLifeBoundary(o->Device,LifeFenced);
    ResetLifecycle(ResetAfterFence);
    if (x && x->Trace && !x->Trace->Finished) RxSave(o,x,RxSavedClose);
    if (ready && o->Hooks.OnClosing) o->Hooks.OnClosing(o->Device,o->Run);
    gN976nPortExit.Stage=3;
    for (;;) {
        WIN_REQUEST *r=PopRequest(o);
        if (!r) break;
        r->Work(o->Device,r->Arg,STATUS_DEVICE_NOT_READY);
        ++gN976nPortExit.Drained;
        ExFreePoolWithTag(r,'qWcN');
    }
    if (x) {
        WinFrames(o,FALSE);
        o->Live=NULL;
        RtlSecureZeroMemory(x,sizeof(*x)); ExFreePoolWithTag(x,'lWcN');
    }
    WdiLifeBoundary(o->Device,LifeWorkerExit);
    ResetLifecycle(ResetWorkerExit);
    WinExitPublish(o);
    PsTerminateSystemThread(STATUS_SUCCESS);
}
NTSTATUS WinPortStart(WIN_OWNER *o,CTRL_TRANSPORT *t)
{
    if (!o || !t || !t->R.Run || o->Thread || !o->Registered || o->Closing ||
        KeGetCurrentIrql()!=PASSIVE_LEVEL) return STATUS_DEVICE_NOT_READY;
    o->Transport=t; o->Run=t->R.Run;
    OBJECT_ATTRIBUTES attr;
    InitializeObjectAttributes(&attr,NULL,OBJ_KERNEL_HANDLE,NULL,NULL);
    NTSTATUS s=PsCreateSystemThread(&o->Thread,SYNCHRONIZE,&attr,NULL,NULL,WinThread,o);
    if (!NT_SUCCESS(s)) return s;
    // Startup has bounded transport transactions. Join initialization before
    // exposing the MAC. Publish frontend capabilities in the PnP callback
    // before returning to WiFiCx; the owner does not dispatch before then.
    (void)KeWaitForSingleObject(&o->Started,Executive,KernelMode,FALSE,NULL);
    if (o->StartStatus==STATUS_SUCCESS) {
        NTSTATUS front=ReadAcquire(&o->Closing) ? STATUS_DEVICE_NOT_READY :
                       o->Hooks.OnReady(o->Device,o->Run,o->Mac);
        o->StartStatus=front==STATUS_SUCCESS ? STATUS_SUCCESS :
            (NT_SUCCESS(front)?STATUS_DEVICE_PROTOCOL_ERROR:front);
        if (o->StartStatus!=STATUS_SUCCESS) WinPortCloseGate(o);
        KeSetEvent(&o->Published,IO_NO_INCREMENT,FALSE);
    }
    return o->StartStatus;
}
void WinPortCloseGate(WIN_OWNER *o)
{
    KIRQL irql;
    KeAcquireSpinLock(&o->Lock,&irql);
    o->ExternalClose=TRUE;
    if (o->Run && o->FailedRun==o->Run) gN976nPortExit.External=1;
    InterlockedExchange(&o->Closing,1);
    KeSetEvent(&o->Wake,IO_NO_INCREMENT,FALSE);
    KeReleaseSpinLock(&o->Lock,irql);
}
void WinPortClose(WIN_OWNER *o)
{
    WinPortCloseGate(o);
    if (o->Thread) {
        // PnP transitions are serialized. Never unmap using a timed-out join.
        (void)KeWaitForSingleObject(o->Worker,Executive,KernelMode,FALSE,NULL);
        ObDereferenceObject(o->Worker); o->Worker=NULL;
        ZwClose(o->Thread); o->Thread=NULL;
    }
}

void WinTransportFail(WDFDEVICE d,ULONGLONG run)
{
    WIN_LIVE *x=WinCurrent(d,run);
#if defined(_MSC_VER) && defined(_M_ARM64)
    if (x) x->Rx.Session.Terminal=(P425Fault(1851,0),TRUE);
#else
    if (x) x->Rx.Session.Terminal=TRUE;
#endif
}
