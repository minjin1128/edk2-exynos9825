/* SPDX-License-Identifier: GPL-2.0-only
 * Exynos HSI2C10, single sensor address. Interrupt status, FIFO and STOP-after-
 * message protocol follow Samsung N976N i2c-exynos5.c. All MMIO is performed
 * under the controller IRQ lock. Only the submitter waits, outside that lock. */
#include "N976nBusEngine.h"
#include <string.h>

enum { H_CTL=0x00, H_FIFO_CTL=0x04, H_TRAILING=0x08, H_INT_EN=0x20,
       H_INT_ST=0x24, H_FIFO_ST=0x30, H_TX=0x34, H_RX=0x38, H_CONF=0x40,
       H_AUTO=0x44, H_TIMEOUT=0x48, H_TRANS=0x50, H_FS1=0x60, H_FS2=0x64,
       H_FS3=0x68, H_ADDR=0x70, H_USI=0xc4 };
#define U32_ALL 0xffffffffu
#define A_RUN 0x80000000u
#define A_STOP 0x20000u
#define A_READ 0x10000u
#define I_DONE 0x80u
#define I_ERRORS 0xf3cu
#define I_KNOWN 0xfffu
#define I_RX_PROGRESS 0x42u
#define I_TX_PROGRESS 0x01u
#define F_RX_EMPTY 0x01000000u
#define F_TX_EMPTY 0x100u
#define FIFO_DEPTH 16u /* original service quantum and timeout discard cap */
#define EVENT_FIFO_LIMIT 64u /* Samsung HSI2C_FIFO_MAX, RX level bits 22:16 */

/* SEC72 TouchProbe.c Timing/InputClock: standard-speed equation and its exact
 * admitted clock/divisor/shift bounds, preserving all other prepared bits. */
static int TimingValid(const N976N_HSI_LEASE *L)
{
    N976N_U64 Div, Shift;
    if (L->SpeedHz != N976N_HSI_ID_SPEED_HZ || L->InputHz < 1600000 || L->InputHz > 400000000 ||
        L->TimingFs1 == U32_ALL || L->TimingFs2 == U32_ALL || L->TimingFs3 == U32_ALL ||
        (L->Timeout & A_RUN) != 0 || L->Trailing != 0xFFFFFFU) return 0;
    Div = L->InputHz / (100000U * 16U);
    if (Div == 0 || Div > 255) return 0;
    Shift = (25U * (L->InputHz / 1000000U)) / ((Div + 1U) * 10U);
    if (Shift == 0 || Shift >= 8) return 0;
    return (L->TimingFs1 & 0x00FF0000U) == (((0xFFU << (Shift - 1)) & 255U) << 16) &&
        (L->TimingFs2 & 255U) == ((0xFFU << Shift) & 255U) &&
        (L->TimingFs3 & 0x00FF0000U) == (Div << 16);
}

/* Exact Samsung grammar: READ_ALL is bounded by30 remaining16-byte packets.
 * Buffer ownership/capacity is established by the private runtime caller. */
static int Allowed(N976N_U8 Command, int Receive, N976N_U32 Count)
{
    if (Receive) return (Command == 0x52 && Count == 3) ||
        (Command == 0x55 && Count == 1) || (Command == 0x30 && Count == 2) ||
        (Command == 0x60 && Count == 16) ||
        (Command == 0x61 && Count >= 16 && Count <= 480 && (Count & 15U) == 0);
    return ((Command == 0x10 || Command == 0x11 || Command == 0x62) && Count == 0) ||
        (Command == 0x30 && Count == 2);
}
static int Owned(N976N_IRQ_TRANSFER *t)
{
    return t->Io.StillOwned(t->Io.Context, t->Lease.Generation);
}
static int Cancelled(N976N_IRQ_TRANSFER *t)
{
    return t->Io.Cancelled && t->Io.Cancelled(t->Io.Context);
}
/* A stopped event can be retired under a new, bounded cleanup window.
 * Recheck before every MMIO, including the final mask and W1C. */
static int AccessAllowed(N976N_IRQ_TRANSFER *t)
{
    if (!Owned(t)) return 0;
    if (!t->CleanupTimed && !t->GuardTimed) return 1;
    N976N_U64 now=t->Io.NowUs(t->Io.Context);
    N976N_U64 start=t->GuardTimed?t->StartUs:t->CleanupStartUs;
    if (Cancelled(t) || now<t->CleanupLastUs || now-start>=N976N_HSI_TIMEOUT_US)
        return 0;
    t->CleanupLastUs=now;
    return 1;
}
static int Read(N976N_IRQ_TRANSFER *t, unsigned offset, unsigned *v)
{
    ++t->Report.Reads;
    return AccessAllowed(t) && t->Io.Read32(t->Io.Context, offset, v);
}
static int Write(N976N_IRQ_TRANSFER *t, unsigned offset, unsigned value)
{
    ++t->Report.Writes;
    return AccessAllowed(t) && t->Io.Write32(t->Io.Context, offset, value);
}
static int Matches(N976N_IRQ_TRANSFER *t, unsigned offset, unsigned value)
{
    unsigned actual;
    return Read(t, offset, &actual) && actual == value;
}
static int Sample(N976N_IRQ_TRANSFER *t)
{
    N976N_HSI_SAMPLE *s = &t->Report.Last;
    s->Valid=0;
    if (!Read(t,H_INT_ST,&s->Interrupt) || s->Interrupt==U32_ALL) return 0;
    s->Valid=1;
    if (!Read(t,H_TRANS,&s->Transfer) || s->Transfer==U32_ALL) return 0;
    s->Valid=3;
    if (!Read(t,H_FIFO_ST,&s->Fifo) || s->Fifo==U32_ALL) return 0;
    s->Valid=7;
    if (!Read(t,H_AUTO,&s->Auto) || s->Auto==U32_ALL) return 0;
    s->Valid=15;
    return 1;
}
static int Stopped(const N976N_HSI_SAMPLE *s)
{
    return s->Valid==15 && !(s->Auto&A_RUN) && !(s->Transfer&0x30000u) &&
           (s->Transfer&15u)<=1;
}
static int Empty(const N976N_HSI_SAMPLE *s)
{
    return (s->Fifo & (F_RX_EMPTY|F_TX_EMPTY|0xff00ffu)) == (F_RX_EMPTY|F_TX_EMPTY);
}
static int ExactResidual(const N976N_HSI_SAMPLE *s,unsigned count)
{
    return !(s->Fifo&F_RX_EMPTY) && ((s->Fifo>>16)&127u)==count &&
           (s->Fifo&(F_TX_EMPTY|0xffu))==F_TX_EMPTY;
}
static int Mask(N976N_IRQ_TRANSFER *t)
{
    return Write(t,H_INT_EN,0) && Matches(t,H_INT_EN,0);
}
static void Fail(N976N_IRQ_TRANSFER *t, N976N_HSI_STATUS status)
{
    N976N_HSI_RESULT *r=&t->Report;
    if (t->Finished) return;
    if (!r->FirstFailure.Valid) r->FirstFailure=r->Last;
    if (!Owned(t) && !t->CleanupTimed) status=N976nHsiOwnership;
    r->Status=status; r->Wait.Status=status; r->FirstPhase=r->Wait.Phase;
    if (!r->Wait.Exit) r->Wait.Exit=N976nWaitOther;
    /* Never acknowledge unrelated or ambiguous state. A possibly published
     * RUN remains quarantined even if the local IRQ source can be masked. */
    r->Quarantined=1;
    /* Even a cancelled/expired operation may mask its own IRQ source. */
    int cleanupFailed=t->CleanupTimed;
    t->CleanupTimed=0;
    t->GuardTimed=0;
    if (!Owned(t)) r->CleanupStatus=N976nHsiOwnership;
    else if (t->ActiveMask) r->CleanupStatus=Mask(t) && !cleanupFailed ? 0 : N976nHsiIo;
    else r->CleanupStatus=status;
    t->Finished=1;
}
static int Setup(N976N_IRQ_TRANSFER *t, unsigned offset, unsigned value)
{
    unsigned actual;
    N976N_HSI_RESULT *r=&t->Report;
    if (!Write(t,offset,value) || !Read(t,offset,&actual) || actual==U32_ALL) return 0;
    ++r->SetupSeen;
    if (actual==value) return 1;
    if (!r->SetupMismatch++) {
        r->FirstSetupOffset=offset; r->FirstSetupExpected=value; r->FirstSetupActual=actual;
    }
    /* Channel bits in CTL can read clear. All other setup is exact. */
    return offset==H_CTL && actual==8;
}
static int Preflight(N976N_IRQ_TRANSFER *t)
{
    unsigned conf,ctl;
    return Sample(t) && Stopped(&t->Report.Last) && Empty(&t->Report.Last) &&
           !t->Report.Last.Interrupt && Matches(t,H_INT_EN,0) && Matches(t,H_USI,0) &&
           Read(t,H_CONF,&conf) && conf!=U32_ALL && (conf&0xe0000000u)==A_RUN &&
           Read(t,H_CTL,&ctl) && !(ctl&A_RUN) && Matches(t,H_FS1,t->Lease.TimingFs1) &&
           Matches(t,H_FS2,t->Lease.TimingFs2) && Matches(t,H_FS3,t->Lease.TimingFs3) &&
           Matches(t,H_TIMEOUT,t->Lease.Timeout) && Matches(t,H_TRAILING,t->Lease.Trailing);
}
static void StartMessage(N976N_IRQ_TRANSFER *t, int rx)
{
    N976N_HSI_RESULT *r=&t->Report;
    N976N_HSI_WAIT *w=&r->Wait;
    N976N_HSI_BOUNDARY *b=&r->Boundary[rx];
    unsigned count=rx?t->Bytes:(t->Receive?1:t->Bytes+1);
    unsigned threshold=count<8?count:8;
    unsigned autoconf=A_STOP|(rx?A_READ:0)|count;
    unsigned mask=rx?N976N_HSI_RX_IRQ_MASK:N976N_HSI_TX_IRQ_MASK;
    t->RxMessage=(unsigned)rx; t->MessageBytes=count;
    memset(w,0,sizeof(*w));
    w->Valid=1; w->MessageIndex=rx?2:1; w->Receive=(unsigned)rx; w->Requested=count; w->Phase=rx?4:2;
    if (Cancelled(t)) { Fail(t,N976nHsiCancelled); return; }
    if (!Preflight(t)) { Fail(t,N976nHsiInitialState); return; }
    b->Valid=N976nBoundaryPreStatus|N976nBoundaryPreEnable;
    if (!Setup(t,H_FIFO_CTL,3u|(threshold<<4)|(threshold<<16)) ||
        !Setup(t,H_CTL,rx?0x48:0x88) || !Setup(t,H_ADDR,(7u<<24)|(0x48u<<10)) ||
        !Setup(t,H_AUTO,autoconf)) { Fail(t,N976nHsiIo); return; }
    t->ActiveMask=mask; b->ArmWanted=mask; b->Valid|=N976nBoundaryArmAttempt;
    if (!Setup(t,H_INT_EN,mask)) { Fail(t,N976nHsiIo); return; }
    b->ArmRead=mask; b->Valid|=N976nBoundaryArmRead;
    if (Cancelled(t)) { Fail(t,N976nHsiCancelled); return; }
    ++r->MessagesIssued; w->RunIssued=1; w->ClockStarted=1; w->Phase=rx?5:3;
    t->StartUs=t->Io.NowUs(t->Io.Context); w->StartUs=t->StartUs;
    if (!Write(t,H_AUTO,autoconf|A_RUN)) Fail(t,N976nHsiIo);
}

void N976nIrqBegin(N976N_IRQ_TRANSFER *t,const N976N_HSI_IO *io,const N976N_HSI_LEASE *l,
    N976N_U8 cmd,int receive,const N976N_U8 *data,N976N_U32 bytes,int first)
{
    memset(t,0,sizeof(*t));
    if (!io || !io->Read32 || !io->Write32 || !io->StillOwned || !io->NowUs || !l ||
        !l->Generation || l->Base!=0x104b0000ULL || l->Bytes!=0x1000 || l->Flags!=N976nHsiLeaseRequired ||
        l->Address!=0x48 || !TimingValid(l) || (receive!=0 && receive!=1) ||
        !Allowed(cmd,receive,bytes) || (bytes&&!data) || (first && (cmd!=0x60 || !receive))) {
        t->Report.Status=N976nHsiInvalid; t->Finished=1; return;
    }
    t->Io=*io; t->Lease=*l; t->Command=cmd; t->Receive=(unsigned)receive; t->Bytes=bytes;
    t->EventRead=(first || cmd==0x61); t->Tx[0]=cmd;
    if (!receive && bytes) memcpy(t->Tx+1,data,bytes);
    StartMessage(t,0);
}

/* Progress ACKs clear only observed FIFO causes. DONE and error bits are
 * retained until the terminal path has established the bus/FIFO state. */
static int ClearProgress(N976N_IRQ_TRANSFER *t,unsigned observed)
{
    return !observed || Write(t,H_INT_ST,observed);
}
static int TerminalSample(N976N_IRQ_TRANSFER *t)
{
    return Sample(t) && Stopped(&t->Report.Last) && Empty(&t->Report.Last) &&
           t->Report.Last.Auto==(A_STOP|(t->RxMessage?A_READ:0)|t->MessageBytes);
}
static int FinishMessage(N976N_IRQ_TRANSFER *t,N976N_HSI_BOUNDARY *b,unsigned cause,unsigned allowed)
{
    N976N_HSI_RESULT *r=&t->Report;
    unsigned pending,after;
    if (!TerminalSample(t) || !(r->Last.Interrupt&cause) || (r->Last.Interrupt&~allowed)) return 0;
    b->IdleStatus=r->Last.Interrupt; b->Valid|=N976nBoundaryIdleSample|N976nBoundaryMaskAttempt;
    if (!Mask(t)) return 0;
    b->MaskRead=0; b->Valid|=N976nBoundaryMaskRead;
    if (!Read(t,H_INT_ST,&pending) || !(pending&cause) || (pending&~allowed)) return 0;
    b->Pending=pending; b->Valid|=N976nBoundaryPendingRead|N976nBoundaryAckAttempt;
    if (!Write(t,H_INT_ST,pending) || !Read(t,H_INT_ST,&after)) return 0;
    b->After=after; b->Valid|=N976nBoundaryAfterRead;
    if (after || !TerminalSample(t) || r->Last.Interrupt) return 0;
    t->ActiveMask=0;
    return 1;
}

static void RecordSample(N976N_IRQ_TRANSFER *t,N976N_U64 now)
{
    N976N_HSI_WAIT *w=&t->Report.Wait;
    const N976N_HSI_SAMPLE *s=&t->Report.Last;
    ++w->Iterations; ++w->ClockChecks;
    if (!w->First.Valid) w->First=*s;
    w->Last=*s; w->PreviousUs=w->ClockChecks==1?w->StartUs:w->LastNowUs;
    w->LastNowUs=now; w->ElapsedUs=now>=w->StartUs?now-w->StartUs:0;
    if (now==w->PreviousUs) {
        if (w->SameClock<N976N_HSI_MAX_POLLS) ++w->SameClock;
        if (w->MaxSameClock<w->SameClock) w->MaxSameClock=w->SameClock;
    } else w->SameClock=0;
    if (s->Auto&A_RUN) w->Seen|=N976nSeenRun;
    if (s->Transfer&0x30000u) w->Seen|=N976nSeenBusy;
    if (!(s->Fifo&F_RX_EMPTY)) w->Seen|=N976nSeenRx;
    if (s->Interrupt&I_DONE) w->Seen|=N976nSeenDone;
    if (s->Interrupt&(I_ERRORS|~I_KNOWN)) w->Seen|=N976nSeenError;
}

/* A timed-out FIFO is never replayed or delivered. Discard is available
 * only for a physically finished event RX with the entire proven residual. */
static int DiscardComplete(N976N_IRQ_TRANSFER *t)
{
    N976N_HSI_RESULT *r=&t->Report;
    unsigned remaining=t->Bytes-r->RxBytes;
    unsigned flags=r->Last.Interrupt;
    if (!t->RxMessage || !t->EventRead || !remaining || remaining>FIFO_DEPTH || Cancelled(t) ||
        r->MessagesIssued!=2 || r->TxBytes!=1 || r->Boundary[0].After ||
        !(r->Boundary[0].Valid&N976nBoundaryAfterRead) || !Stopped(&r->Last) ||
        r->Last.Auto!=(A_STOP|A_READ|t->Bytes) || !(flags&I_DONE) ||
        (flags&~(I_DONE|I_RX_PROGRESS)) || !ExactResidual(&r->Last,remaining)) return 0;
    t->CleanupStartUs=t->CleanupLastUs=t->Io.NowUs(t->Io.Context);
    if (t->CleanupStartUs<r->Wait.LastNowUs) return 0;
    t->CleanupTimed=1;
    unsigned tmp;
    while (r->DiscardedBytes<remaining) {
        if (!Sample(t) ||
            !Stopped(&r->Last) || r->Last.Auto!=(A_STOP|A_READ|t->Bytes) ||
            !(r->Last.Interrupt&I_DONE) || (r->Last.Interrupt&~(I_DONE|I_RX_PROGRESS)) ||
            !ExactResidual(&r->Last,remaining-r->DiscardedBytes) ||
            !Read(t,H_RX,&tmp)) return 0;
        ++r->DiscardedBytes;
    }
    return FinishMessage(t,&r->Boundary[2],I_DONE,I_DONE|I_RX_PROGRESS);
}

void N976nIrqAbort(N976N_IRQ_TRANSFER *t,N976N_HSI_STATUS reason)
{
    if (t->Finished) return;
    N976N_HSI_RESULT *r=&t->Report;
    if (reason==N976nHsiTimeout && t->RetirePending!=N976nRetireNodev && t->ActiveMask && Sample(t)) {
        N976N_U64 now=t->Io.NowUs(t->Io.Context);
        RecordSample(t,now);
        if (now<t->StartUs || now<r->Wait.PreviousUs) {
            r->Wait.ElapsedUs=0; r->Wait.Exit=N976nWaitClock; Fail(t,N976nHsiClock); return;
        }
        if (now-t->StartUs<N976N_HSI_TIMEOUT_US) { Fail(t,N976nHsiClock); return; }
        r->FirstFailure=r->Last;
        r->Wait.Exit=N976nWaitDeadline;
        if (DiscardComplete(t)) {
            r->Status=r->Wait.Status=N976nHsiTimeout; r->FirstPhase=r->Wait.Phase;
            r->Retired=1; t->Finished=1;
            return;
        }
    }
    Fail(t,reason);
}

static void CompleteDone(N976N_IRQ_TRANSFER *t)
{
    N976N_HSI_RESULT *r=&t->Report;
    unsigned allowed=I_DONE|(t->RxMessage?I_RX_PROGRESS:I_TX_PROGRESS);
    if (!FinishMessage(t,&r->Boundary[t->RxMessage],I_DONE,allowed)) {
        Fail(t,N976nHsiAck);
        return;
    }
    r->Wait.Exit=N976nWaitComplete;
    if (t->Receive && !t->RxMessage) StartMessage(t,1);
    else { r->Retired=1; t->Finished=1; }
}

/* Additional work during an event is subject to the original RUN deadline,
 * including FIFO reads and terminal W1C. Never start a fresh cleanup budget. */
static void GuardEvent(N976N_IRQ_TRANSFER *t)
{
    t->GuardTimed=1;
    t->CleanupLastUs=t->Report.Wait.LastNowUs;
}

/* A READ_ALL DONE may coincide with a full RX progress interrupt. The .4
 * capture had 56 bytes left in an 80-byte message. Extend the 16-byte IRQ
 * quantum only for the exact, stopped residual. Never wait for another byte
 * here, never deliver partial input, and never replay READ_ALL. */
static void DrainDoneTail(N976N_IRQ_TRANSFER *t)
{
    N976N_HSI_RESULT *r=&t->Report;
    unsigned remaining=t->MessageBytes-r->RxBytes;
    if (remaining>EVENT_FIFO_LIMIT || t->MessageBytes!=t->Bytes ||
        t->MessageBytes>sizeof(t->Data) || !Stopped(&r->Last) ||
        r->Last.Auto!=(A_STOP|A_READ|t->Bytes) || !ExactResidual(&r->Last,remaining)) {
        Fail(t,N976nHsiAck);
        return;
    }
    GuardEvent(t);
    while (remaining) {
        unsigned fifo,value;
        if (!Read(t,H_FIFO_ST,&fifo) || fifo==U32_ALL) { Fail(t,N976nHsiIo); return; }
        if ((fifo&(F_RX_EMPTY|F_TX_EMPTY|0xffu))!=F_TX_EMPTY ||
            ((fifo>>16)&127u)!=remaining) { Fail(t,N976nHsiAck); return; }
        if (!Read(t,H_RX,&value)) { Fail(t,N976nHsiIo); return; }
        t->Data[r->RxBytes++]=(N976N_U8)value;
        --remaining;
    }
    CompleteDone(t);
}

/* NODEV remains a failed transfer. Only an exact, retired RX may reach
 * N976nEventNodevLength in the existing event recovery policy. */
static void CompleteNodev(N976N_IRQ_TRANSFER *t)
{
    N976N_HSI_RESULT *r=&t->Report;
    if (FinishMessage(t,&r->Boundary[2],0x400,0x400)) {
        r->Status=r->Wait.Status=N976nHsiController; r->FirstPhase=r->Wait.Phase;
        r->Wait.Exit=N976nWaitOther; r->Retired=1; t->Finished=1;
    } else Fail(t,N976nHsiController);
}

/* DONE or a zero-byte NODEV may precede STOP. Verify once after masking.
 * No timer searches for an interrupt and no new message is issued here. */
void N976nIrqFinishDeferred(N976N_IRQ_TRANSFER *t)
{
    if (t->Finished || !t->RetirePending) return;
    int nodev=t->RetirePending==N976nRetireNodev;
    t->RetirePending=0;
    if (Cancelled(t)) { Fail(t,N976nHsiCancelled); return; }
    N976N_U64 now=t->Io.NowUs(t->Io.Context);
    if (now<t->Report.Wait.LastNowUs) { Fail(t,N976nHsiClock); return; }
    if (nodev) {
        N976N_HSI_RESULT *r=&t->Report;
        if (now-t->StartUs>=N976N_HSI_TIMEOUT_US) { Fail(t,N976nHsiTimeout); return; }
        t->CleanupLastUs=now;
        if (!Matches(t,H_INT_EN,0) || !Sample(t)) { Fail(t,N976nHsiIo); return; }
        RecordSample(t,now);
        if (r->Last.Interrupt!=0x400 || !Stopped(&r->Last) || !Empty(&r->Last) ||
            r->Last.Auto!=(A_STOP|A_READ|t->Bytes)) { Fail(t,N976nHsiController); return; }
        r->Wait.BusyClear.Iteration=r->Wait.Iterations;
        r->Wait.BusyClear.Sample=r->Last;
        CompleteNodev(t);
        return;
    }
    if (now-t->StartUs>=N976N_HSI_TIMEOUT_US) { N976nIrqAbort(t,N976nHsiTimeout); return; }
    CompleteDone(t);
}

int N976nIrqService(N976N_IRQ_TRANSFER *t)
{
    if (t->Finished || !t->ActiveMask || t->RetirePending) return 0;
    N976N_HSI_RESULT *r=&t->Report;
    if (!Sample(t)) { Fail(t,N976nHsiIo); return 1; }
    unsigned pending=r->Last.Interrupt;
    if (!(pending&t->ActiveMask) && !(pending&(I_ERRORS|~I_KNOWN))) return 0;
    unsigned nowMask=t->RxMessage?I_RX_PROGRESS:I_TX_PROGRESS;
    N976N_U64 now=t->Io.NowUs(t->Io.Context);
    if (Cancelled(t)) { Fail(t,N976nHsiCancelled); return 1; }
    if (now<t->StartUs || (r->Wait.ClockChecks && now<r->Wait.LastNowUs)) {
        RecordSample(t,now); r->Wait.ElapsedUs=0; r->Wait.Exit=N976nWaitClock;
        Fail(t,N976nHsiClock); return 1;
    }
    if (now-t->StartUs>=N976N_HSI_TIMEOUT_US) { N976nIrqAbort(t,N976nHsiTimeout); return 1; }
    RecordSample(t,now);
    if (r->Wait.SameClock==N976N_HSI_MAX_POLLS) {
        r->Wait.Exit=N976nWaitClockStall; Fail(t,N976nHsiTimeout); return 1;
    }
    /* NODEV with zero data can use the existing bounded event recovery only
     * when the stopped, empty RX and its exact error W1C are both witnessed. */
    if (pending==0x400 && t->EventRead && t->RxMessage && !r->RxBytes) {
        r->FirstFailure=r->Last;
        GuardEvent(t);
        if (!Empty(&r->Last) || r->Last.Auto!=(A_STOP|A_READ|t->Bytes)) {
            Fail(t,N976nHsiController);
        } else if ((r->Last.Transfer&0x30000u)==0x20000u) {
            /* MASTER_BUSY after RUN cleared. Preserve the error latch until
             * the passive caller can witness the original RX retire. */
            if (!Mask(t)) Fail(t,N976nHsiIo);
            else t->RetirePending=N976nRetireNodev;
        } else if (Stopped(&r->Last)) CompleteNodev(t);
        else Fail(t,N976nHsiController);
        return 1;
    }
    if (pending & ~(nowMask|I_DONE)) { Fail(t,N976nHsiController); return 1; }
    if ((pending&I_DONE) && t->RxMessage && t->EventRead && t->Command==0x61 &&
        r->RxBytes<t->MessageBytes && t->MessageBytes-r->RxBytes>FIFO_DEPTH) {
        DrainDoneTail(t);
        return 1;
    }
    unsigned pos=t->RxMessage?r->RxBytes:r->TxBytes;
    unsigned fifo,value;
    /* Finite FIFO service, never wait for hardware to change. */
    for (unsigned n=0;n<FIFO_DEPTH;++n) {
        if (!Read(t,H_FIFO_ST,&fifo) || fifo==U32_ALL) {Fail(t,N976nHsiIo);return 1;}
        if (t->RxMessage) {
            if (fifo&F_RX_EMPTY) break;
            if (pos>=t->MessageBytes) {Fail(t,N976nHsiExcess);return 1;}
            if (!Read(t,H_RX,&value)) {Fail(t,N976nHsiIo);return 1;}
            t->Data[pos++]=(N976N_U8)value; r->RxBytes=pos;
        } else {
            if (!(fifo&F_RX_EMPTY)) {Fail(t,N976nHsiExcess);return 1;}
            if (pos>=t->MessageBytes || (fifo&0x80u)) break;
            if ((pending&I_DONE) || !Write(t,H_TX,t->Tx[pos])) {Fail(t,N976nHsiController);return 1;}
            r->TxBytes=++pos;
        }
    }
    if (pending&I_DONE) {
        if (pos!=t->MessageBytes) {Fail(t,N976nHsiAck);return 1;}
        if (!Stopped(&r->Last)) {
            if ((r->Last.Auto&~A_RUN)!=(A_STOP|(t->RxMessage?A_READ:0)|t->MessageBytes) || !Mask(t))
                Fail(t,N976nHsiAck);
            else t->RetirePending=N976nRetireDone;
        } else CompleteDone(t);
        return 1;
    }
    if (!t->RxMessage && pos==t->MessageBytes && (t->ActiveMask&I_TX_PROGRESS)) {
        t->ActiveMask &= ~I_TX_PROGRESS;
        if (!Setup(t,H_INT_EN,t->ActiveMask)) {Fail(t,N976nHsiIo);return 1;}
    }
    if (!ClearProgress(t,pending&nowMask)) Fail(t,N976nHsiAck);
    return 1;
}

static N976N_HSI_STATUS Command(const N976N_HSI_IO *io,const N976N_HSI_LEASE *l,
    N976N_U8 cmd,int rx,N976N_U8 *bytes,N976N_U32 count,N976N_HSI_RESULT *r,int first)
{
    if (!r) return N976nHsiInvalid;
    memset(r,0,sizeof(*r));
    if (!io || !io->Execute || !Allowed(cmd,rx,count) || (rx!=0 && rx!=1) || (count&&!bytes)) {
        r->Status=N976nHsiInvalid; return N976nHsiInvalid;
    }
    if (rx && count) memset(bytes,0,count);
    return io->Execute(io->Context,l,cmd,rx,bytes,count,first,r);
}

N976N_HSI_STATUS N976nHsiCommand(const N976N_HSI_IO *io,const N976N_HSI_LEASE *l,N976N_U8 cmd,
                                 int rx,N976N_U8 *bytes,N976N_U32 count,N976N_HSI_RESULT *r)
{ return Command(io,l,cmd,rx,bytes,count,r,0); }
N976N_HSI_STATUS N976nHsiReadFirstEvent(const N976N_HSI_IO *io,const N976N_HSI_LEASE *l,
                                       N976N_U8 event[16],N976N_HSI_RESULT *r)
{ return Command(io,l,0x60,1,event,16,r,1); }
N976N_HSI_STATUS N976nHsiReadId(const N976N_HSI_IO *io,const N976N_HSI_LEASE *l,N976N_HSI_RESULT *r)
{
    N976N_U8 id[3]={0};
    N976N_HSI_STATUS s=Command(io,l,0x52,1,id,sizeof(id),r,0);
    if (r && s==N976nHsiOk) { r->Id=((unsigned)id[0]<<16)|((unsigned)id[1]<<8)|id[2]; r->IdValid=1; }
    return s;
}
