/* SPDX-License-Identifier: GPL-2.0
 * Adapted from the R4/R5 checks of MaliG76Probe, see NOTICE.
 * N976N IRQ1: initial S0 only. This candidate assumes the platform has no
 * concurrent G3D power manager. Rechecking status cannot acquire power.
 */
#include "Probe.h"
#include <string.h>

int G76Resource(unsigned index, G76Address raw, G76Address translated, G76Word rawBytes, G76Word bytes)
{
    return index < G76_WINDOWS && raw == G76Pa[index] && translated == raw &&
           rawBytes == G76Len[index] && bytes == G76Len[index];
}

void G76Initialize(G76Report *s)
{
    /* D0 and the sampler can inline together. Avoid two stack temporaries. */
    memset(s,0,sizeof(*s));
    s->Magic = G76_MAGIC;
    s->Size = sizeof(*s);
    s->Driver = G76_VERSION;
}

static int Fail(G76Report *s, G76Word code)
{
    if (s->Result == G76_NONE) {
        s->Result = code;
        s->FailedAt = s->Phase;
    } else if (s->Secondary == G76_NONE) {
        s->Secondary = code;
    }
    return 0;
}

/* Each request and acknowledgment must match run02 exactly. */
static int Powered(const G76Io *io, G76Report *s)
{
    s->EmbeddedConfig = io->Read(io->Context, G76_PMU, G76_EMBEDDED_CONFIG);
    s->Embedded = io->Read(io->Context, G76_PMU, G76_EMBEDDED_STATUS);
    s->DomainConfig = io->Read(io->Context, G76_PMU, G76_DOMAIN_CONFIG);
    s->Domain = io->Read(io->Context, G76_PMU, G76_DOMAIN_STATUS);
    if (s->EmbeddedConfig != 1 || s->Embedded != 1 || s->DomainConfig != 1 || s->Domain != 1) {
        return Fail(s, G76_POWER);
    }
    return 1;
}

static int Clocked(const G76Io *io, G76Report *s)
{
    if (!Powered(io, s)) return 0;
    s->PclkGate = io->Read(io->Context, G76_CMU, G76_PCLK_GATE);
    if (s->PclkGate != G76_GATE_ON) {
        return Fail(s, G76_GATE);
    }
    if (!Powered(io, s)) return 0;
    s->Gate = io->Read(io->Context, G76_CMU, G76_GPU_GATE);
    if (s->Gate != G76_GATE_ON) {
        return Fail(s, G76_GATE);
    }
    return Powered(io, s);
}

/* All command values are fixed for this one GPU revision and topology.
 * Erratum 1485982: NO L2_PWROFF or tiler-off path. No PLL or reset. */
int G76Permitted(unsigned offset, G76Word value)
{
    switch (offset) {
    case 0x190: return value == 1;
    case 0x180: case 0x1c0: return value == G76_SHADERS;
    case 0x030: return value == 5 || value == 6 || value == 8;
    case 0x024: return value == G76_RESET_IRQ || value == G76_CLEAN_IRQ ||
                       (value != 0 && !(value & ~G76_POWER_IRQ));
    default: return 0;
    }
}

static int ReadOne(const G76Io *io, G76Report *s, unsigned offset, G76Word *v)
{
    if (!Clocked(io, s)) return 0;
    s->LastOffset = offset;
    *v = io->Read(io->Context, G76_GPU, offset);
    ++s->GpuReads;
    if (*v == 0xffffffffu && offset != 0x90 && offset != 0x94)
        return Fail(s, G76_INVALID_READ);
    return 1;
}

static int Identify(const G76Io *io, G76Report *s)
{
    if (!ReadOne(io,s,0,&s->Id)) return 0;
    if (s->Id != G76_ID) return Fail(s,G76_MODEL);
    if (!ReadOne(io,s,0x100,&s->ShaderLo) || !ReadOne(io,s,0x104,&s->ShaderHi) ||
        !ReadOne(io,s,0x110,&s->TilerLo) || !ReadOne(io,s,0x114,&s->TilerHi) ||
        !ReadOne(io,s,0x120,&s->L2Lo) || !ReadOne(io,s,0x124,&s->L2Hi)) return 0;
    if (s->ShaderHi || s->ShaderLo != G76_SHADERS ||
        s->TilerHi || s->TilerLo != 1 || s->L2Hi || s->L2Lo != 1)
        return Fail(s,G76_MODEL);
    return 1;
}

static int Bank(const G76Io *io, G76Report *s, unsigned offset, G76Word *v, G76Word mask)
{
    G76Word high;
    if (!ReadOne(io,s,offset,v) || !ReadOne(io,s,offset+4,&high)) return 0;
    if (high || (*v & ~mask)) return Fail(s,G76_OWNER);
    return 1;
}

/* Samsung r32p1 JM tests bit 6. N976N FIX1 recorded 0x41 after
 * START. Accept exactly those two active values, never bit 0 alone.
 * The complete raw word remains available in the captured state. */
static int Counting(G76Word status)
{
    return status == G76_COUNTING || status == G76_COUNTING_N976N;
}

static int OwnCounter(const G76Report *s)
{
    if (!(s->Actions & (1u << G76_START)) || s->LastWrite != 0x030 ||
        !s->Held || (s->Valid & 3u) != 3u) return 0;
    if (s->Phase == G76_START)
        return s->LastValue == 5 && !(s->Actions & (1u << G76_STOP));
    if (s->Phase != G76_STOP || !(s->Valid & 4u)) return 0;
    /* STOP requires an active counter immediately before the command.
     * Afterwards only its bounded drain may still observe activity. */
    return s->LastValue == ((s->Actions & (1u << G76_STOP)) ? 6u : 5u);
}

static int ReadStatus(const G76Io *io, G76Report *s)
{
    G76State *a = &s->Last;
    if (!ReadOne(io,s,0x034,&a->Status) || !ReadOne(io,s,0x03c,&a->Fault) ||
        !ReadOne(io,s,0x028,&a->Mask) || !ReadOne(io,s,0x02c,&a->Pending) ||
        !ReadOne(io,s,0x020,&a->Raw)) return 0;
    if (a->Fault) return Fail(s,G76_FAULT);
    if (a->Raw & ~(G76_POWER_IRQ | G76_CLEAN_IRQ)) {
        /* Samsung r32p1 JM: RESET_COMPLETED is bit 8. Only a solitary
         * pre-existing event can qualify for the one-time startup ACK. */
        if (a->Raw != G76_RESET_IRQ || s->Writes ||
            (s->Phase != G76_IDLE && s->Phase != G76_ACK_RESET)) return Fail(s,G76_FAULT);
    }
    if ((a->Raw & G76_CLEAN_IRQ) &&
        (!(s->Actions & (1u << G76_CLEAN)) ||
         (s->Phase != G76_CLEAN && s->Phase != G76_CLEAN_ACK))) return Fail(s,G76_FAULT);
    if (a->Mask || a->Pending || (a->Status && (!Counting(a->Status) || !OwnCounter(s))))
        return Fail(s,G76_OWNER);
    return 1;
}

/* No other GPU consumer may be present. Refuse enabled IRQs, pending
 * faults, busy engines and any unexpected power or clock selection. */
static int Inspect(const G76Io *io, G76Report *s)
{
    G76State *a = &s->Last;
    G76State empty = {0};
    *a = empty;
    a->Con0 = io->Read(io->Context,G76_TOP,0x140);
    a->Con2 = io->Read(io->Context,G76_TOP,0x148);
    if ((a->Con0 & ~0x20000000u) != 0x80600412u || a->Con2 != 0x10000001u)
        return Fail(s,G76_PLL);
    if (!ReadOne(io,s,0,&s->LastId)) return 0;
    if (s->LastId != G76_ID) return Fail(s,G76_MODEL);
    if (!ReadStatus(io,s)) return 0;
    if (!Bank(io,s,0x140,&a->Shader,G76_SHADERS) ||
        !Bank(io,s,0x150,&a->Tiler,1) || !Bank(io,s,0x160,&a->L2,1) ||
        !Bank(io,s,0x200,&a->ShaderTrans,G76_SHADERS) ||
        !Bank(io,s,0x210,&a->TilerTrans,1) || !Bank(io,s,0x220,&a->L2Trans,1) ||
        !Bank(io,s,0x240,&a->ShaderBusy,G76_SHADERS) ||
        !Bank(io,s,0x250,&a->TilerBusy,1) || !Bank(io,s,0x260,&a->L2Busy,1)) return 0;
    if (a->ShaderBusy || a->TilerBusy || a->L2Busy) return Fail(s,G76_OWNER);
    return Clocked(io,s);
}

static int Matches(const G76State *a, unsigned ready, unsigned shaders, unsigned active)
{
    return a->Tiler == ready && a->L2 == ready && a->Shader == shaders &&
        (active == G76_COUNTING ? Counting(a->Status) : active == 0 && a->Status == 0) &&
        !a->ShaderTrans && !a->TilerTrans && !a->L2Trans;
}

static int Poll(const G76Io *io, G76Report *s, unsigned shaders, unsigned active)
{
    unsigned i;
    G76Address start = io->Now();
    for (i=0; i<512; ++i) {
        G76Address now;
        ++s->Polls;
        if (!Inspect(io,s)) return 0;
        now = io->Now();
        if (now < start) return Fail(s,G76_TIMER);
        if (now - start > 200000ull) break;
        if (Matches(&s->Last,1,shaders,active)) return 1;
        io->Wait();
    }
    return Fail(s,G76_TIMEOUT);
}

/* On lost ownership, unexpected command state or an unacknowledged
 * transition halt all writes. Never guess ownership to undo a command. */
static int Command(const G76Io *io, G76Report *s, unsigned offset, G76Word value,
                   unsigned ready, unsigned shaders, unsigned active)
{
    int resetAck = offset == 0x024 && value == G76_RESET_IRQ;
    if (resetAck != (s->Phase == G76_ACK_RESET) || (resetAck && s->Writes))
        return Fail(s,G76_WRITE);
    if (!Inspect(io,s)) return 0;
    if (resetAck || s->Phase == G76_TILER) {
        /* Refresh status, fault, mask and pending after the long bank walk.
         * RAWSTAT must be the last GPU read before either startup write. */
        if (!Matches(&s->Last,0,0,0) || s->Last.Raw != (resetAck ? G76_RESET_IRQ : 0u))
            return Fail(s,G76_OWNER);
        if (!ReadStatus(io,s)) return 0;
    }
    if (!Matches(&s->Last,ready,shaders,active) ||
        (s->Phase == G76_TILER && s->Last.Raw) ||
        (offset == 0x24 && (value == G76_CLEAN_IRQ ?
            !(s->Last.Raw & G76_CLEAN_IRQ) : s->Last.Raw != value))) return Fail(s,G76_OWNER);
    if (!G76Permitted(offset,value) || !io->Write(io->Context,offset,value))
        return Fail(s,G76_WRITE);
    s->LastWrite = offset;
    s->LastValue = value;
    s->Actions |= 1u << s->Phase;
    ++s->Writes;
    return 1;
}

/* TTRX_921. Require a fresh cache-clean completion before shader off.
 * Keep IRQs masked, poll RAWSTAT, acknowledge this bit only, verify
 * deassertion. No partial shader mask and no submitted GPU jobs. */
static int Clean(const G76Io *io, G76Report *s)
{
    unsigned i;
    G76Address start;
    s->Phase = G76_CLEAN;
    if (!Command(io,s,0x30,8,1,G76_SHADERS,0)) return 0;
    start = io->Now();
    for (i=0; i<512; ++i) {
        G76Address now;
        ++s->Polls;
        if (!Inspect(io,s)) return 0;
        now = io->Now();
        if (now < start) return Fail(s,G76_TIMER);
        if (now - start > 200000ull) break;
        if (!Matches(&s->Last,1,G76_SHADERS,0)) return Fail(s,G76_OWNER);
        if (s->Last.Raw & G76_CLEAN_IRQ) {
            /* The new masked completion is held by RAWSTAT. Expose only this
             * source. No other command can run before the interrupt lock is
             * drained. A timeout can never be promoted to an IRQ success. */
            int delivered = io->Pulse(io->Context,s);
            if (!delivered) {
                Fail(s, s->Irq.Error == IRQ_TIMEOUT ? G76_TIMEOUT : G76_OWNER);
                /* A proven mask-off timeout may still safely retire the
                 * known completed clean. Preserve the original failure. */
                if (s->Irq.Error != IRQ_TIMEOUT || s->Irq.MaskAfter ||
                    s->Irq.PendingAfter || s->Irq.MaskWrites != 2) return 0;
            }
            s->Phase = G76_CLEAN_ACK;
            if (!Command(io,s,0x24,G76_CLEAN_IRQ,1,G76_SHADERS,0) || !Inspect(io,s)) return 0;
            if ((s->Last.Raw & G76_CLEAN_IRQ) || !Matches(&s->Last,1,G76_SHADERS,0))
                return Fail(s,G76_POST);
            s->Irq.AckChecked = 1;
            s->Valid |= 32u;
            return 1;
        }
        io->Wait();
    }
    return Fail(s,G76_TIMEOUT);
}

static int Count(const G76Io *io, G76Report *s, G76Count *t)
{
    unsigned i;
    for (i=0; i<4; ++i) {
        G76Word hi, lo, end;
        ++s->Attempts;
        t->Before = io->Now();
        if (!ReadOne(io,s,0x94,&hi) || !ReadOne(io,s,0x90,&lo) ||
            !ReadOne(io,s,0x94,&end)) return 0;
        t->After = io->Now();
        if (hi != end) continue;
        t->Count = ((G76Address)hi << 32) | lo;
        if (hi == 0xffffffffu && lo == 0xffffffffu) return Fail(s,G76_TORN);
        if (t->After < t->Before || t->After - t->Before > 5000ull) return Fail(s,G76_TIMER);
        return 1;
    }
    return Fail(s,G76_TORN);
}

static int Measure(const G76Io *io, G76Report *s)
{
    G76Count *a = &s->Tick[0], *b = &s->Tick[1];
    unsigned i;
    if (!Count(io,s,a)) return 0;
    for (i=0; i<640; ++i) {
        G76Address now = io->Now();
        if (now < a->After) return Fail(s,G76_TIMER);
        if (now - a->After >= 50000ull) break;
        io->Wait();
    }
    if (i == 640) return Fail(s,G76_TIMER);
    if (!Count(io,s,b)) return 0;
    if (b->Before < a->After || b->Before - a->After < 50000ull ||
        b->After - a->Before > 200000ull) return Fail(s,G76_TIMER);
    if (b->Count <= a->Count) return Fail(s,G76_STALLED);
    s->Valid |= 8u;
    return 1;
}

/* Read-only, bounded MMU preflight and retirement snapshots. A zero
 * AS_STATUS is evidence of no active command, not ownership of that AS.
 * A historical FAULTSTATUS blocks the diagnostic too. Do not infer a live fault. */
static int MmuOne(const G76Io *io, G76Report *s, unsigned offset, G76Word *v)
{
    if (!G76MmuAllowed(offset) || !Clocked(io,s)) return 0;
    s->LastOffset=0x2000u+offset;
    *v=io->Read(io->Context,G76_MMU,offset);
    ++s->GpuReads;
    if (*v==0xffffffffu) return Fail(s,G76_INVALID_READ);
    return 1;
}
/* No descriptor, GPU address or data is exported. Reject any possible
 * active root. Mode zero is legacy and accepted only with a null root. */
/* Driver-local scratch: compare values across all four passes without
 * publishing pointers or register contents in the diagnostic report. */
typedef struct { G76Word Word[8][8]; } G76Baseline;
static int Inventory(const G76Io *io,G76Report *s,unsigned stage,G76Baseline *baseline)
{
    static const unsigned offsets[]={0,4,8,12,16,20,48,52};
    G76Inventory *a=stage==3 ? &s->AfterJobAs : stage==2 ? &s->AfterIrqAs : &s->As[stage], *pre=&s->As[0];
    unsigned i,j,k;
    for(i=0;i<8;++i) {
        G76Word x[8]={0},v,bit=1u<<i,mode;
        for(k=0;k<2;++k) for(j=0;j<8;++j) {
            if(!MmuOne(io,s,0x400u+64u*i+offsets[j],&v)) return 0;
            if(!stage && !k) baseline->Word[i][j]=v;
            if(baseline->Word[i][j]!=v || (k && x[j]!=v)) a->Unstable|=bit;
            x[j]=v;
        }
        mode=x[6]&15u;
        a->Valid|=bit;
        a->Modes|=mode<<(4*i);
        if(x[0] || x[1]) a->Table|=bit;
        if(x[2] || x[3]) a->Attr|=bit;
        if(x[4] || x[5]) a->Lock|=bit;
        if((x[6]&~15u) || x[7]) a->CfgExtra|=bit;
        if(mode<=1 && !((a->Table|a->Lock|a->Unstable)&bit)) a->Empty|=bit;
    }
    if(a->Empty!=255 || (stage && (pre->Modes!=a->Modes || pre->Attr!=a->Attr ||
       pre->CfgExtra!=a->CfgExtra))) return Fail(s,G76_OWNER);
    return 1;
}
static int MmuSnapshot(const G76Io *io, G76Report *s, unsigned stage, G76Baseline *baseline)
{
    G76MmuSample *m=stage==3 ? &s->AfterJobMmu : stage==2 ? &s->AfterIrqMmu : &s->Mmu[stage];
    unsigned i;
    if (s->Irq.AsPresent!=0xff || s->Irq.JsPresent!=7 ||
        s->Irq.MmuFeatures!=0x2830 || s->Irq.MemFeatures!=0x301)
        return Fail(s,G76_MODEL);
    if (!MmuOne(io,s,0,&m->Raw) || !MmuOne(io,s,8,&m->Mask) ||
        !MmuOne(io,s,12,&m->Pending)) return 0;
    m->Valid=1;
    if (m->Raw || m->Pending) return Fail(s,G76_FAULT);
    if (m->Mask) return Fail(s,G76_OWNER);
    if(!Inventory(io,s,stage,baseline)) return 0;
    for (i=0;i<8;++i) {
        if (!MmuOne(io,s,0x428u+i*64u,&m->Status[i]) ||
            !MmuOne(io,s,0x41cu+i*64u,&m->Fault[i])) return 0;
        m->Valid|=2u<<i;
        if (m->Status[i] || m->Fault[i]) return Fail(s,G76_OWNER);
    }
    if (!Clocked(io,s)) return 0;
    return 1;
}

/* Fourth, independent sample after JOB IRQ retirement. Same register
 * allowlist as preflight. Quiet is a point observation, never exclusivity. */
static int AfterJob(const G76Io *io,G76Report *s,G76Baseline *baseline)
{
    static const unsigned idle[]={0,8,12,0x824,0x860,0x8a4,0x8e0,0x924,0x960};
    G76Plan *plan=&s->Plan;
    unsigned i,bits;
    if(!s->Job.Claimed || !s->Job.Drained || !s->Job.PostChecked || s->Job.Error) {
        plan->AsError=2;
        return Fail(s,G76_OWNER);
    }
    if(!MmuSnapshot(io,s,3,baseline)) {
        plan->AsError=1;
        plan->AsDetail=s->LastOffset;
        return 0;
    }
    plan->AsMatched=1;
    for(i=0;i<sizeof(idle)/sizeof(idle[0]);++i) {
        G76Word observed;
        if(!Clocked(io,s)) {plan->AsError=2;return 0;}
        s->LastOffset=0x1000u+idle[i];
        observed=io->Read(io->Context,G76_JOB,idle[i]);
        if(observed) {
            plan->AsError=2;
            plan->AsDetail=s->LastOffset;
            return Fail(s,observed==0xffffffffu ? G76_INVALID_READ : G76_OWNER);
        }
    }
    if(!Clocked(io,s)) {plan->AsError=2;return 0;}
    plan->JobQuiet=1;
    /* Reconstruct only a mode-only bank. A nonzero attribute or other
     * config cannot be reconstructed from a nonzero mask. */
    for(i=0;i<8;++i) {
        unsigned mode=(s->AfterJobAs.Modes>>(4*i))&15u;
        if(!mode) plan->LegacyMask|=1u<<i;
        if(mode==1) plan->UnmappedMask|=1u<<i;
    }
    if((plan->LegacyMask|plan->UnmappedMask)!=255 || s->AfterJobAs.Attr || s->AfterJobAs.CfgExtra) {
        plan->AsError=3;
        plan->AsDetail=s->AfterJobAs.Attr|s->AfterJobAs.CfgExtra;
        return Fail(s,G76_OWNER);
    }
    bits=plan->UnmappedMask ? plan->UnmappedMask : plan->LegacyMask;
    plan->SlotBit=bits & (0u-bits);
    plan->Blocked=G76_AS_BLOCKED;
    return 1;
}

void G76Sample(const G76Io *io, G76Report *s)
{
    unsigned mapped = 0;
    G76Baseline baseline = {0};
    G76Initialize(s);
    for (; mapped < G76_WINDOWS; ++mapped) {
        if (mapped == G76_CMU && !Powered(io,s)) goto out;
        if (mapped == G76_GPU && !Clocked(io,s)) goto out;
        if (!io->Map(io->Context,mapped)) {
            Fail(s,G76_MAP);
            goto out;
        }
    }
    if (!Identify(io,s)) goto out;
    /* Read only the GPU control page. Nothing is bound to an AS. */
    if (!ReadOne(io,s,0x010,&s->Irq.MemFeatures) ||
        !ReadOne(io,s,0x014,&s->Irq.MmuFeatures) ||
        !ReadOne(io,s,0x018,&s->Irq.AsPresent) ||
        !ReadOne(io,s,0x01c,&s->Irq.JsPresent)) goto out;
    if (!s->Irq.AsPresent || !s->Irq.JsPresent) {
        s->Irq.Error = IRQ_CAPS;
        Fail(s,G76_MODEL);
        goto out;
    }
    s->Irq.CapsValid = 1;
    s->Phase = G76_IDLE;
    if (!Inspect(io,s)) goto out;
    if (!Matches(&s->Last,0,0,0) || (s->Last.Raw && s->Last.Raw != G76_RESET_IRQ)) {
        Fail(s,G76_OWNER);
        goto out;
    }
    if (!MmuSnapshot(io,s,0,&baseline)) goto out;
    /* Refuse even the initial power/IRQ sequence if JM is already in use. */
    {
        static const unsigned idle[]={0,8,12,0x824,0x860,0x8a4,0x8e0,0x924,0x960};
        unsigned i;
        for (i=0;i<sizeof(idle)/sizeof(idle[0]);++i) {
            G76Word observed=io->Read(io->Context,G76_JOB,idle[i]);
            if (observed) {
                s->Job.Error=IRQ_PRE;
                s->Job.Detail=5;
                s->Job.Observed=observed;
                s->LastOffset=0x1000u+idle[i];
                Fail(s,G76_OWNER);
                goto out;
            }
        }
    }
    if (s->Last.Raw == G76_RESET_IRQ) {
        /* Acknowledge only the completion seen at initial idle. Never
         * issue a reset or retry a missing or sticky acknowledgment. */
        s->Phase = G76_ACK_RESET;
        if (!Command(io,s,0x024,G76_RESET_IRQ,0,0,0) || !Inspect(io,s)) goto out;
        if (s->Last.Raw || !Matches(&s->Last,0,0,0)) {
            Fail(s,G76_POST);
            goto out;
        }
        s->Valid |= G76_RESET_VERIFIED;
    }
    s->Pre = s->Last;
    s->Valid |= 1u;
    /* Samsung d2xks R32P1 JM: powering the tiler powers the sole L2.
     * GPU2017-1336 WA1 forbids direct L2-off. No work or DMA is issued. */
    s->Phase = G76_TILER;
    if (!Command(io,s,0x190,1,0,0,0) || !Poll(io,s,0,0)) goto out;
    s->Held = 1;
    s->Phase = G76_READY;
    if (!Command(io,s,0x180,G76_SHADERS,1,0,0) || !Poll(io,s,G76_SHADERS,0)) goto out;
    s->Ready = s->Last;
    s->Valid |= 2u;
    s->Phase = G76_START;
    if (!Command(io,s,0x30,5,1,G76_SHADERS,0) || !Poll(io,s,G76_SHADERS,G76_COUNTING)) goto out;
    s->Run = s->Last;
    s->Valid |= 4u;
    s->Phase = G76_SAMPLE;
    if (!Measure(io,s) && s->Result != G76_TIMER && s->Result != G76_STALLED &&
        s->Result != G76_TORN) goto out;
    s->Phase = G76_STOP;
    if (!Command(io,s,0x30,6,1,G76_SHADERS,G76_COUNTING) || !Poll(io,s,G76_SHADERS,0)) goto out;
    if (!Clean(io,s)) goto out;
    s->Phase = G76_RETIRE;
    if (!Command(io,s,0x1c0,G76_SHADERS,1,G76_SHADERS,0) || !Poll(io,s,0,0)) goto out;
    s->Phase = G76_ACK;
    if (s->Last.Raw && !Command(io,s,0x24,s->Last.Raw,1,0,0)) goto out;
    s->Phase = G76_FINAL;
    if (!Inspect(io,s)) goto out;
    s->Post = s->Last;
    if (s->Post.Raw || !Matches(&s->Post,1,0,0)) {
        Fail(s,G76_POST);
        goto out;
    }
    s->Valid |= 16u;
    if (!MmuSnapshot(io,s,1,&baseline)) goto out;
    if (!io->TestMmu || !io->TestMmu(io->Context,s)) {
        Fail(s,s->Test.Error==IRQ_TIMEOUT ? G76_TIMEOUT : G76_OWNER);
        goto out;
    }
    /* Back at PASSIVE_LEVEL, after IRQ retirement, before mapping release.
     * Check for a changed AS owner even if a nonzero attribute stayed nonzero. */
    if (!MmuSnapshot(io,s,2,&baseline)) goto out;
    /* No further interrupt test after an earlier diagnostic failure. */
    if (s->Result!=G76_NONE) goto out;
    if (!io->TestJob || !io->TestJob(io->Context,s)) {
        Fail(s,s->Job.Error==IRQ_TIMEOUT ? G76_TIMEOUT : G76_OWNER);
        goto out;
    }
    if(!AfterJob(io,s,&baseline)) goto out;
    s->Phase = G76_DONE;
    if (s->Result == G76_NONE) s->Result = G76_MEASURED;
out:
    while (mapped) io->Unmap(io->Context,--mapped);
    s->Complete = 1;
}
