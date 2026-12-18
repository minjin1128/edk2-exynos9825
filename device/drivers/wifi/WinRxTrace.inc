// SPDX-License-Identifier: MIT
// All writers run on the existing serialized port worker. Keep the latest two
// distinct attempts so a follow-up automatic JOIN does not erase the first.
RX_TRACE_RECORD gN976nRxTraceA, gN976nRxTraceB;
static volatile LONG RxTraceSerial;
C_ASSERT(sizeof(RX_TRACE_SAMPLE) == 14 * sizeof(ULONG));
C_ASSERT(sizeof(RX_TRACE_RECORD) == (17 + RxTracePoints * 14) * sizeof(ULONG));

#include "RingDiag.inc"
#include "RxEvidence.inc"

static RX_TRACE_SAMPLE WinRxSample(WIN_LIVE *x, ULONGLONG run, ULONGLONG now, BOOLEAN canRead)
{
    RX_TRACE_SAMPLE sample = {0};
    RX_LIVE *rx = &x->Rx;
    CTRL_TRANSPORT *t = rx->Session.Transport;
    sample.Present = 1;
    sample.Millis = (ULONG)(now - x->TraceStart);
    sample.Accepted = (ULONG)rx->Dseen;
    sample.Retired = (ULONG)rx->Dgot;
    sample.Buffers = rx->Pool.PostedData;
    sample.DataCompletions = rx->Pool.DataCompletions;
    if (!canRead || !rx->Configured || !RadioRingOwns(&rx->Session, run)) return sample;
    const struct RING1_COMMON_RING *post = &t->Layout.Ring[1], *done = &t->Layout.Ring[4];
    if (post->Depth != 512 || post->ItemBytes != 32 || done->Depth != 512 || done->ItemBytes != 40)
        return sample;
    ULONGLONG first = (ULONGLONG)InterlockedCompareExchange64(&t->IrqWatermark, 0, 0);
    USHORT v;
    if (RxIndex(t, post->Producer, 512, &v)) { sample.Valid |= 1; sample.Ring1Write = v; }
    if (RxIndex(t, post->Consumer, 512, &v)) { sample.Valid |= 2; sample.Ring1ChipRead = v; }
    if (RxIndex(t, done->Producer, 512, &v)) { sample.Valid |= 4; sample.Ring4ChipWrite = v; }
    if (RxIndex(t, done->Consumer, 512, &v)) { sample.Valid |= 8; sample.Ring4HostRead = v; }
    ULONGLONG last = (ULONGLONG)InterlockedCompareExchange64(&t->IrqWatermark, 0, 0);
    sample.IrqBefore = (ULONG)(first >> 32);
    sample.Covered = (USHORT)(first >> 16);
    sample.IrqAfter = (ULONG)(last >> 32);
    if (first == last && sample.Covered < 512) sample.Valid |= 16;
    return sample;
}

void WinRxTrace(void *device, RADIO_U64 run, RADIO_U64 assoc, enum RX_TRACE_POINT point,
                RADIO_U32 type, RADIO_U32 status, RADIO_U32 reason, RADIO_U32 flags,
                RADIO_U32 state, RADIO_U32 sentLeave, RADIO_U32 namedPeer)
{
    WIN_OWNER *o = WinPortOwner((WDFDEVICE)device);
    if (!run || !assoc || o->Run != run || o->Worker != PsGetCurrentThread() || !o->Live)
        return;
    WIN_LIVE *x = o->Live;
    ULONGLONG now = NowMs();
    if (point == RxTraceBegin) {
        ULONG id = (ULONG)InterlockedIncrement(&RxTraceSerial);
        x->Trace = (id & 1) ? &gN976nRxTraceA : &gN976nRxTraceB;
        LARGE_INTEGER utc;
        KeQuerySystemTimePrecise(&utc);
        x->JoinStartUtc=(ULONGLONG)utc.QuadPart;
        x->TraceStart = now;
        x->TracePollAt = now;
        x->TraceAssoc = assoc;
        x->TraceAttempt = id;
        x->SavedFacts=0;
        x->LastFactCheck=now;
        x->TraceProgressSaved = FALSE;
        x->TraceLateSaved = FALSE;
        x->TraceHeaderBase = x->Rx.IncompleteHeaders;
        RxPathBegin(run,assoc);
        GateBegin(run,assoc,id);
    }
    RX_TRACE_RECORD *r = x->Trace;
    if (!r || x->TraceAssoc != assoc || (point != RxTraceBegin && r->Finished)) return;
    if (point == RxTraceLoss && r->Samples[RxTraceLoss].Present) return;
    if (point == RxTracePoll) {
        if (now - x->TracePollAt < 250 || now - x->TraceStart > 45000) return;
        x->TracePollAt = now;
    }
    // The debugger can break mid-update. Keep the sequence outside the reset.
    InterlockedIncrement((volatile LONG *)&r->Sequence);
    if (point == RxTraceBegin) {
        RtlZeroMemory(&r->Attempt, sizeof(*r) - FIELD_OFFSET(RX_TRACE_RECORD, Attempt));
        r->Attempt = x->TraceAttempt;
        r->RunLow = (ULONG)run; r->RunHigh = (ULONG)(run >> 32);
        r->AssocLow = (ULONG)assoc; r->AssocHigh = (ULONG)(assoc >> 32);
        r->Token = x->Rx.Session.Transport->Layout.Token;
    }
    RX_TRACE_SAMPLE sample = WinRxSample(x, run, now, !ReadAcquire(&o->Closing) && !x->Rx.Session.Terminal);
    WinRingObserve(o,x,run,assoc,point,sample.Millis);
    RxDiagSample(o,x,run,assoc,point,&sample);
    r->Samples[point] = sample;
    if (!r->Samples[RxTraceGap].Present && sample.Valid == 31 &&
        sample.Ring4ChipWrite != sample.Covered && sample.Ring4ChipWrite != sample.Ring4HostRead)
        r->Samples[RxTraceGap] = sample;
    if (point == RxTracePoll) ++r->Polls;
    if (point == RxTraceLoss) {
        r->EventType = type; r->EventStatus = status; r->EventReason = reason;
        r->EventFlags = flags; r->LinkState = state; r->LocalLeave = sentLeave; r->NamedPeer = namedPeer;
    }
    if (point == RxTraceEnd) { r->EndResult = status; r->Finished = 1; }
    InterlockedIncrement((volatile LONG *)&r->Sequence);
    if (point==RxTraceBegin) {
        RtlZeroMemory(&x->BeforeCounters,sizeof(x->BeforeCounters));
        x->BeforeCounters.Status=FwNotSampled;
    }
    if (point==RxTraceEnd) RxSave(o,x,RxSavedEnd);
    else if (point==RxTracePoll && !x->TraceLateSaved && now-x->TraceStart>=10000) {
        x->TraceLateSaved=TRUE;
        RxSave(o,x,RxSavedLate);
    } else if (point==RxTracePoll && !x->TraceProgressSaved && !x->TraceLateSaved &&
               now-x->TraceStart>=1000) {
        // One passive snapshot while a JOIN is pending. End replaces this slot.
        x->TraceProgressSaved=TRUE;
        RxSave(o,x,RxSavedProgress);
    }
}
