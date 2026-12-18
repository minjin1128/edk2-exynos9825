// SPDX-License-Identifier: MIT
// One station instance on this SoC. The serialized worker changes generation.
// NetAdapterCx can advance its RX ring at DISPATCH_LEVEL. No callback or I/O
// runs under this lock, including when the caller already holds its queue lock.
static KSPIN_LOCK RxPathLock;
static ULONGLONG RxPathRun, RxPathAssoc;
static RX_PATH_COUNTS RxCounts;
// The two slots follow the same attempt parity as the existing RX traces.
// Publish DWORDs under RxPathLock. No acquisitions under the adapter lock.
typedef struct GATE_COMMANDS {
    unsigned Counts[GateCommandCount], LastRequest, LastApplied, LastRejected;
    unsigned RejectedBits, AppliedZero, LastAction;
} GATE_COMMANDS;
typedef struct GATE_SLOT {
    unsigned Attempt,RunLo,RunHi,AssocLo,AssocHi;
    unsigned Eapol[GateReasonCount],M1[GateReasonCount];
    unsigned FirstSample,LastSample,FirstReason,LastReason,Frames,FirstM1,LastM1,Messages;
    GATE_COMMANDS AtFirst,AtLast;
} GATE_SLOT;
volatile struct GATE_DIAGNOSTIC {
    unsigned Sequence,Format;
    GATE_COMMANDS Commands;
    GATE_SLOT Slot[2];
} gN976nRxGates;
static void GateChange(void)
{
    ++gN976nRxGates.Sequence;
    gN976nRxGates.Format=0x4180001u;
}
void GateCommand(unsigned eventId,unsigned mask)
{
    if(eventId>=GateCommandCount) return;
    KIRQL irql;
    KeAcquireSpinLock(&RxPathLock,&irql);
    GateChange();
    volatile GATE_COMMANDS *c=&gN976nRxGates.Commands;
    ++c->Counts[eventId];
    if(eventId==GateApplied || eventId==GateUnsupported) c->LastRequest=mask;
    if(eventId==GateApplied) { c->LastApplied=mask; if(!mask) ++c->AppliedZero; }
    if(eventId==GateUnsupported) { c->LastRejected=mask; c->RejectedBits|=mask&~(unsigned)CxFilterMask; }
    if(eventId==GateApplied || eventId==GateCleared || eventId==GateUnsupported)
        c->LastAction=eventId;
    ++gN976nRxGates.Sequence;
    KeReleaseSpinLock(&RxPathLock,irql);
}
void GateBegin(ULONGLONG run,ULONGLONG assoc,unsigned attempt)
{
    KIRQL irql;
    KeAcquireSpinLock(&RxPathLock,&irql);
    GateChange();
    volatile GATE_SLOT *s=&gN976nRxGates.Slot[attempt&1u];
    RtlZeroMemory((void *)s,sizeof(*s));
    s->Attempt=attempt; s->RunLo=(unsigned)run; s->RunHi=(unsigned)(run>>32);
    s->AssocLo=(unsigned)assoc; s->AssocHi=(unsigned)(assoc>>32);
    ++gN976nRxGates.Sequence;
    KeReleaseSpinLock(&RxPathLock,irql);
}
void GateRecord(ULONGLONG run,unsigned attempt,unsigned kind,unsigned reason,unsigned sample)
{
    if(!run || !attempt || !kind || kind>2 || reason>=GateReasonCount) return;
    KIRQL irql;
    KeAcquireSpinLock(&RxPathLock,&irql);
    volatile GATE_SLOT *s=&gN976nRxGates.Slot[attempt&1u];
    if(s->Attempt==attempt && s->RunLo==(unsigned)run && s->RunHi==(unsigned)(run>>32)) {
        GateChange();
        ++s->Eapol[reason];
        if(kind==2) {
            ++s->M1[reason];
            if(!s->Messages) s->FirstM1=sample;
            ++s->Messages; s->LastM1=sample;
        }
        if(!s->Frames) {
            s->FirstReason=reason; s->FirstSample=sample;
            s->AtFirst=gN976nRxGates.Commands;
        }
        ++s->Frames; s->LastReason=reason; s->LastSample=sample;
        s->AtLast=gN976nRxGates.Commands;
        ++gN976nRxGates.Sequence;
    }
    KeReleaseSpinLock(&RxPathLock,irql);
}

void RxPathBegin(ULONGLONG run, ULONGLONG assoc)
{
    KIRQL irql;
    KeAcquireSpinLock(&RxPathLock,&irql);
    RxPathRun=run;
    RxPathAssoc=assoc;
    RtlZeroMemory(&RxCounts,sizeof(RxCounts));
    KeReleaseSpinLock(&RxPathLock,irql);
}
void RxPathMark(ULONGLONG run, ULONGLONG assoc, unsigned stage, unsigned kind)
{
    if (!run || !assoc || stage>=RxPathStages || !kind || kind>2) return;
    KIRQL irql;
    KeAcquireSpinLock(&RxPathLock,&irql);
    if (run==RxPathRun && assoc==RxPathAssoc) {
        ++RxCounts.Eapol[stage];
        if (kind==2) ++RxCounts.M1[stage];
    }
    KeReleaseSpinLock(&RxPathLock,irql);
}
void RxPathFact(ULONGLONG run, ULONGLONG assoc, unsigned facts)
{
    if (!run || !assoc || !facts || (facts & ~WifiAttemptFactMask)) return;
    KIRQL irql;
    KeAcquireSpinLock(&RxPathLock,&irql);
    if (run==RxPathRun && assoc==RxPathAssoc) RxCounts.Facts |= facts;
    KeReleaseSpinLock(&RxPathLock,irql);
}
void RxPathRead(ULONGLONG run, ULONGLONG assoc, RX_PATH_COUNTS *counts)
{
    KIRQL irql;
    KeAcquireSpinLock(&RxPathLock,&irql);
    if (run==RxPathRun && assoc==RxPathAssoc) *counts=RxCounts;
    KeReleaseSpinLock(&RxPathLock,irql);
}
