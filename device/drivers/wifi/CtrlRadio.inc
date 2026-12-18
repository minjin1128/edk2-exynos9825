// SPDX-License-Identifier: MIT
// Included in CtrlTransport.c: use its exact SysMMU lease, private-page
// translation, firmware identity, barriers, MMIO access and attributed ISR.
// All callers are serialized in PostInterruptsEnabled before CtlFinish.
#include "RadioStart.h"
#include "RingCtl.h"
#include "ScanCommon.h"

typedef struct {
    CTRL_TRANSPORT *Transport;
    volatile LONG *Closing;
    ULONG Completed;
    BOOLEAN Terminal;
    struct SCAN_COMMON Cursor;
    struct RX_POOL *Rx;
    RADIO_U8 *EventScratch;
    void *RxContext;
    void *FlowContext;
    int (*FlowReceive)(void *,RADIO_U64,const struct RX_RECEIPT *,const RADIO_U8 *);
    int (*ServiceOther)(void *, RADIO_U64);
} RADIO_SESSION;

typedef struct {
    ULONG Signature, Version, Bytes, Token, RunLow, RunHigh;
    ULONG Stage, Attempted, Retired, Command, Transaction, ResponseId;
    ULONG AckSerial, ResultSerial, ReceivedBytes, FirmwareStatus, Failure;
    struct RADIO_RUN Radio;
} RADIO_CONTROL_RECEIPT;

volatile RADIO_CONTROL_RECEIPT gN976nRadioControl;
enum RADIO_RING_FAILURE {
    RadioRingOk, RadioRingOwnership, RadioRingGeometry, RadioRingPublication,
    RadioRingIndex, RadioRingMarkerTimeout, RadioRingReceipt, RadioRingGuard,
    RadioRingAllocation
};

static int RadioRingFail(RADIO_SESSION *s, enum RADIO_RING_FAILURE why)
{
    // CtlPostEntry calls CtlFinish on return, disarms the ISR and revokes
    // BME before blocking/pinning the domain. Never reuse uncertain credits.

#if defined(_MSC_VER) && defined(_M_ARM64)
    P425Fault(3041,(unsigned)why);
#endif
    s->Terminal = TRUE;
    gN976nRadioControl.Failure = (ULONG)why;
    return 0;
}

static int RadioRingOwns(void *context, RADIO_U64 run)
{
    RADIO_SESSION *s = context;
    CTRL_TRANSPORT *t = s->Transport;
    return (!s->Closing || !ReadAcquire(s->Closing)) && !s->Terminal && run == t->R.Run && t->Configured &&
        ReadAcquire(&t->Listening) && t->Channel.Run == run &&
        t->Channel.Tx.State == Msg1Complete && t->Channel.Committed == 2 &&
        t->Channel.Tx.Binding.Generation == t->Layout.Token &&
        (t->Channel.Tx.Version == 1 || t->Channel.Tx.Version == 2) &&
        Gate(t,CtrlMaster);
}

static USHORT RadioAdvance(USHORT start, unsigned count)
{
    return (USHORT)((start + count) % 64u);
}

static int RadioReadIndices(CTRL_TRANSPORT *t, USHORT *hp, USHORT *hc,
                            USHORT *dp, USHORT *dc)
{
    const struct RING1_COMMON_RING *h = &t->Layout.Ring[0], *d = &t->Layout.Ring[2];
    return ChReadIndex(t,h->Producer,hp) && *hp < 64 &&
           ChReadIndex(t,h->Consumer,hc) && *hc < 64 &&
           ChReadIndex(t,d->Consumer,dc) && *dc < 64 &&
           ChReadIndex(t,d->Producer,dp) && *dp < 64;
}

static int RadioPutSlot(CTRL_TRANSPORT *t, USHORT slot, const MSG1_U8 bytes[40])
{
    ULONG words[MSG1_SUBMIT_BYTES / sizeof(ULONG)];
    if (slot >= t->Layout.Ring[0].Depth || !Gate(t,CtrlMaster)) return 0;
    PUCHAR va = PayloadAt(t,t->R.Domain->Plan.Control.RingIova[0] + slot * MSG1_SUBMIT_BYTES,
                          MSG1_SUBMIT_BYTES);
    if (!va) return 0;
    RtlCopyMemory(words,bytes,sizeof(words));
    WRITE_REGISTER_BUFFER_ULONG((PULONG)va,words,RTL_NUMBER_OF(words));
    return 1;
}

static int RadioGetSlot(CTRL_TRANSPORT *t, USHORT slot, MSG1_U8 bytes[24])
{
    ULONG words[MSG1_COMPLETE_BYTES / sizeof(ULONG)];
    if (slot >= t->Layout.Ring[2].Depth || !Gate(t,CtrlMaster)) return 0;
    PUCHAR va = PayloadAt(t,t->R.Domain->Plan.Control.RingIova[2] + slot * MSG1_COMPLETE_BYTES,
                          MSG1_COMPLETE_BYTES);
    if (!va) return 0;
    READ_REGISTER_BUFFER_ULONG((PULONG)va,words,RTL_NUMBER_OF(words));
    RtlCopyMemory(bytes,words,sizeof(words));
    return 1;
}

static ULONG RadioInputWord(const RADIO_U8 *input, USHORT bytes, ULONG offset)
{
    ULONG value = 0;
    if (offset < bytes) {
        ULONG remain = bytes - offset;
        RtlCopyMemory(&value,input + offset,remain < 4 ? remain : 4);
    }
    return value;
}

static int RadioInitPayload(CTRL_TRANSPORT *t, const RADIO_U8 *input, USHORT bytes)
{
    // ChPayload poisons both response pages and clears the entire input page.
    if (!ChPayload(t) || !Gate(t,CtrlMaster)) return 0;
    ULONG base = t->R.Domain->Lease.FirstIova;
    PULONG p = (PULONG)PayloadAt(t,base + MSG1_INPUT_OFFSET,PAGE_SIZE);
    if (!p || bytes > PAGE_SIZE) return 0;
    for (ULONG off = 0; off < bytes; off += 4)
        WRITE_REGISTER_ULONG(p + off / 4,RadioInputWord(input,bytes,off));
    return 1;
}

static int RadioRetirePayload(CTRL_TRANSPORT *t, const RADIO_U8 *input, USHORT inBytes,
                              RADIO_U8 *scratch, USHORT copied, USHORT wireBytes)
{
    ULONG base = t->R.Domain->Lease.FirstIova;
    ULONG dmaBytes = ((ULONG)wireBytes + 7u) & ~7u;
    if (copied > wireBytes || dmaBytes > MSG1_CREDIT_RESPONSE_BYTES ||
        !Gate(t,CtrlMaster) || !TableIntact(t)) return 0;
    for (ULONG page = 0; page < 3; page++) {
        ULONG offset = page ? MSG1_RESPONSE_OFFSET + (page - 1) * PAGE_SIZE : MSG1_INPUT_OFFSET;
        if (!Gate(t,CtrlMaster)) return 0;
        PULONG src = (PULONG)PayloadAt(t,base + offset,PAGE_SIZE);
        if (!src) return 0;
        for (ULONG pos = 0; pos < PAGE_SIZE; pos += 4) {
            ULONG word = READ_REGISTER_ULONG(src + pos / 4);
            if (!page) {
                if (word != RadioInputWord(input,inBytes,pos)) return 0;
                continue;
            }
            ULONG begin = (page - 1) * PAGE_SIZE + pos;
            for (ULONG i = 0; i < 4; i++) {
                ULONG n = begin + i;
                RADIO_U8 value = (RADIO_U8)(word >> (8 * i));
                if (n >= dmaBytes && value != 0xa5) return 0;
                if (n < copied) scratch[n] = value;
            }
        }
    }
    return Gate(t,CtrlMaster) && StillFirmware(t);
}

// SPDX-License-Identifier: MIT
// Passive control worker only. No payload, address, key, peer or IOVAR bytes.
// A slot describes a returned exchange. An in-flight request never replaces
// a finished record. No lock is held across an exchange or an IRQ.
enum OBS_SITE { ObsRadio=1, ObsStation, ObsJoin, ObsEndCounts, ObsProtected, ObsRxSetup };
enum OBS_PHASE { ObsValidate=1, ObsSpace, ObsPublish, ObsWaitAck,
                 ObsWaitDone, ObsRetire, ObsComplete };
typedef struct CONTROL_STEP {
    ULONG Ordinal, RunLo, RunHi, Token, AssocLo, AssocHi, Site, Command;
    ULONG Phase, Transaction, SubmitIrq, SampleIrq, AtIrq, Hp, Hc, Dp, Dc;
    ULONG AckIrq, DoneIrq, Outcome, Elapsed, Samples, EndSerial, Consumed;
} CONTROL_STEP;
typedef struct CONTROL_LOG {
    LONG Sequence;
    ULONG Format, Total, Drops;
    CONTROL_STEP Slot[8];
} CONTROL_LOG;
volatile CONTROL_LOG gN976nControlLog;
C_ASSERT(sizeof(CONTROL_STEP)==96);
C_ASSERT(sizeof(CONTROL_LOG)==784);

static void ObserveIndices(CONTROL_STEP *r, ULONGLONG stamp, USHORT hp, USHORT hc,
                           USHORT dp, USHORT dc)
{
    if (!r) return;
    ++r->Samples;
    r->SampleIrq=(ULONG)(stamp>>32);
    r->AtIrq=(USHORT)stamp;
    r->Hp=hp; r->Hc=hc; r->Dp=dp; r->Dc=dc;
}

static void ObserveAdvance(CONTROL_STEP *r, const struct SCAN_COMMON *c)
{
    // Called after ScanService. Never grant an IRQ or advance the consumer.
    if (!r || r->Phase<ObsWaitAck) return;
    ULONG prevPhase=r->Phase;
    if (c->HaveAck && !r->AckIrq) { r->AckIrq=(ULONG)c->Irq; r->Phase=ObsWaitDone; }
    if (c->HaveDone && !r->DoneIrq) { r->DoneIrq=(ULONG)c->Irq; r->Phase=ObsRetire; }
    if (prevPhase!=r->Phase) FlControl(((ULONGLONG)r->RunHi<<32)|r->RunLo,r->Command,r->Site,r->Phase,0,0,~0u);
}

static void ObserveReturn(CONTROL_STEP *r)
{
    volatile CONTROL_LOG *log=&gN976nControlLog;
    LONG seq=ReadAcquire(&log->Sequence);
    // One station worker. Drop unexpected overlap, never stall the transport.
    if ((seq&1) || InterlockedCompareExchange(&log->Sequence,(LONG)((ULONG)seq+1u),seq)!=seq) {
        InterlockedIncrement((volatile LONG *)&log->Drops);
        return;
    }
    r->Ordinal=log->Total+1u;
    log->Format=0x04204301u;
    log->Slot[log->Total & 7u]=*r;
    log->Total=r->Ordinal;
    InterlockedIncrement(&log->Sequence);
}

#include "ScanGlue.inc"
#include "ScanExchange.inc"

// This build only has the three private control-credit pages. No event or
// RX-buffer-post credit has been allocated or advertised.
static int RadioNoReceiveCredits(void *context, RADIO_U64 run)
{
    (void)context;
    (void)run;
    return 0;
}

NTSTATUS CtrlRadioMac(CTRL_TRANSPORT *t)
{
    RADIO_SESSION s = {0};
    s.Transport = t;
    s.Completed = 1;
    if (ScanCommonInit(&s.Cursor,t->R.Run) != ScanOk) return STATUS_DEVICE_NOT_READY;
    struct RADIO_RUN result = {0};
    struct RADIO_PORT port = {&s,RadioRingOwns,RadioExchange,RadioNoReceiveCredits,NULL};
    RADIO_CONTROL_RECEIPT report = {0};
    report.Signature = 0x314d4352u;
    report.Version = 1;
    report.Bytes = sizeof(report);
    report.Token = t->Layout.Token;
    report.RunLow = (ULONG)t->R.Run;
    report.RunHigh = (ULONG)(t->R.Run >> 32);
    report.Stage = 1;
    gN976nRadioControl = report;
    enum RADIO_STATUS status = RadioReadMac(&result,&port,t->R.Run);
    gN976nRadioControl.Radio = result;
    gN976nRadioControl.Stage = 2;
    return status == RadioOk ? STATUS_SUCCESS : STATUS_DEVICE_PROTOCOL_ERROR;
}
