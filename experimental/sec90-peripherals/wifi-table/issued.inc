// SPDX-License-Identifier: MIT
// The contiguous, noncached SMMU table allocation is RAM, not a BAR.
// Leave every device register, doorbell, descriptor write and ACK unchanged.
typedef union {
    struct MSG1_TABLE_IMAGE image;
    ULONG64 pairs[PLAN_BYTES / sizeof(ULONG64)];
} TABLE426_IMAGE;
C_ASSERT(PLAN_BYTES == 282624u);
C_ASSERT(sizeof(ULONG64) == 8 && sizeof(TABLE426_IMAGE) == PLAN_BYTES);
C_ASSERT((PLAN_BYTES % PAGE_SIZE) == 0);

// Driver-owned ordinary BSS. Never published to the endpoint or an IOMMU.
// No waiting or stealing a busy slot: another caller gets its own old-style copy.
static DECLSPEC_ALIGN(64) TABLE426_IMAGE Table426Slot;
static volatile LONG Table426Busy;

typedef struct {
    volatile LONG sequence;
    ULONG format, bytes, token, runLo, runHi;
    ULONG calls, borrowed, fallback, allocFail, badAlignment, mismatch, clockError, passed;
    ULONG width, words;
    ULONG64 ticks[4]; // acquisition, readback, verification, release in 100 ns
    ULONG maxUs[4];
} TABLE426_STATS;
C_ASSERT(sizeof(TABLE426_STATS)==112);
TABLE426_STATS gN976nTable426;

static void Table426Record(const ULONG64 *times,int shared,int allocated,int aligned,int ok)
{
    if(!P425Mine()) return; // Same single writer and lifetime as Pulse425.
    TABLE426_STATS *s=&gN976nTable426;
    InterlockedIncrement(&s->sequence);
    s->format=0x36323454u;
    s->bytes=sizeof(*s);
    s->token=P425R.token;
    s->runLo=P425R.run_low;
    s->runHi=P425R.run_high;
    s->width=sizeof(ULONG64);
    s->words=(ULONG)(PLAN_BYTES/sizeof(ULONG64));
    ++s->calls;
    if(shared) ++s->borrowed; else ++s->fallback;
    if(!allocated) ++s->allocFail;
    else if(!aligned) ++s->badAlignment;
    else if(!ok) ++s->mismatch;
    else ++s->passed;
    for(unsigned i=0;i<4;++i) {
        if(times[i+1]<times[i]) { ++s->clockError; continue; }
        ULONG64 delta=times[i+1]-times[i];
        if(s->ticks[i]+delta<s->ticks[i]) { ++s->clockError; continue; }
        s->ticks[i]+=delta;
        ULONG us=P425Us(delta);
        if(us>s->maxUs[i]) s->maxUs[i]=us;
    }
    InterlockedIncrement(&s->sequence);
}

static BOOLEAN TableIntact(CTRL_TRANSPORT *t)
{
    ULONG64 times[5];
    times[0]=P425Now();
    RING1_OFFLINE_DOMAIN *d=t->R.Domain;
    int shared=InterlockedCompareExchange(&Table426Busy,1,0)==0;
    TABLE426_IMAGE *copy=shared ? &Table426Slot :
        (TABLE426_IMAGE *)ExAllocatePool2(POOL_FLAG_PAGED,PLAN_BYTES,'1ltC');
    int allocated=copy!=NULL;
    int aligned=allocated && t->Payload!=NULL &&
        ((((ULONG_PTR)t->Payload | (ULONG_PTR)copy) & (sizeof(ULONG64)-1u))==0);
    BOOLEAN ok=FALSE;
    times[1]=P425Now();
    if(aligned) {
        // FindPayload proves the base and length. Read the entire image anew
        // on every call, including every unmapped root, guard and padding word.
        READ_REGISTER_BUFFER_ULONG64((volatile ULONG64 *)(t->Payload-PLAN_BYTES),
                                     copy->pairs,(ULONG)(PLAN_BYTES/sizeof(ULONG64)));
    }
    times[2]=P425Now();
    if(aligned)
        ok=(BOOLEAN)(Msg1VerifyPrivateTable(&d->Lease,d->Plan.Pages,TxPayloadPages,&copy->image)==1);
    times[3]=P425Now();
    if(shared) {
        RtlSecureZeroMemory(&Table426Slot,sizeof(Table426Slot));
        InterlockedExchange(&Table426Busy,0);
    } else if(allocated) {
        ExFreePoolWithTag(copy,'1ltC');
    }
    times[4]=P425Now();
    P425Table(times[0],ok,allocated);
    Table426Record(times,shared,allocated,aligned,ok);
    if(ok) ++gN976nCtrl1.GuardsChecked;
    return ok;
}
