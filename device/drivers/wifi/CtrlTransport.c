// SPDX-License-Identifier: MIT
// BCM4375 PCIe2 rev64, ABI7 TCM indices. BAR0+0x2000 is the fixed PCIe core.
// HostReady and message doorbells use different registers. Only the private
// SMMU mapping and the cold FW context may be used by this single exchange.
#include "CtrlTransport.h"
#include "FirstLoss.h"
#define RAM_BOTTOM 0x170000u
#define RAM_END    0x300000u
#define EP_DB0     0x2140u
#define EP_DB1     0x2144u
#define EP_STATUS  0x2c30u
#define EP_MASK    0x2c34u
#define EP_SOURCES 0xffffu
#define ROOT_ASSERT 0x55u
#define ROOT_LINKDOWN (1u << 30)
#define ROOT_BYTES (MSG1_SMMU_L1_WORDS * sizeof(ULONG))
#define PLAN_BYTES sizeof(struct MSG1_TABLE_IMAGE)
#if defined(_MSC_VER) && defined(_M_ARM64)
typedef struct P425_TIME {
    unsigned count;
    unsigned ticks_lo;
    unsigned ticks_hi;
    unsigned max_us;
} P425_TIME;
typedef struct P425_POINT {
    unsigned ms;
    unsigned phase;
    unsigned lp;
    unsigned loops;
    unsigned irq;
    unsigned irq_tx;
    unsigned covered_tx;
    unsigned irq_rx;
    unsigned covered_rx;
    unsigned covered_control;
    unsigned control_got;
    unsigned control_fault;
    unsigned rx_got;
    unsigned rx_seen;
    unsigned rx_data;
    unsigned rx_posted;
    unsigned rx_short;
    unsigned rx_queued;
    unsigned tx_state;
    unsigned tx_reason;
    unsigned tx_status;
    unsigned tx_wlan;
    unsigned tx_last_rc;
    unsigned tx_serial;
    unsigned tx_completed;
    unsigned tx_pending;
    unsigned tx_age_ms;
    unsigned tx_last_ms;
    unsigned tx_have_status;
    unsigned tx_creating;
    unsigned tx_irq_at_post;
    unsigned tx_end;
    unsigned flow_put;
    unsigned flow_got;
    unsigned tx_got;
    unsigned tx_visible;
    unsigned tx_seen_irq;
    unsigned tx_close;
    unsigned tx_reopen;
    unsigned frame_held;
} P425_POINT;
typedef struct P425_SAMPLE {
    unsigned ms;
    unsigned lp;
    unsigned loops;
    unsigned irq;
    unsigned rx_got;
    unsigned flow_put;
    unsigned flow_got;
    unsigned tx_got;
    unsigned tx_visible;
    unsigned tx_state;
    unsigned tx_age_ms;
    unsigned marker_retries;
    unsigned table_count;
    unsigned table_us;
    unsigned active_us;
    unsigned wait_us;
} P425_SAMPLE;
typedef struct P425_RECORD {
    unsigned magic;
    unsigned version;
    unsigned bytes;
    unsigned frozen;
    unsigned run_low;
    unsigned run_high;
    unsigned token;
    unsigned start_ms;
    unsigned worker_ms;
    unsigned stop_ms;
    unsigned status;
    unsigned exit_step;
    unsigned terminal;
    unsigned bad_link;
    unsigned closing;
    unsigned ready;
    unsigned first_site;
    unsigned first_detail;
    unsigned first_ms;
    unsigned first_phase;
    unsigned first_lp;
    unsigned first_loop;
    unsigned fence_line;
    unsigned fence_reason;
    unsigned fence_state;
    unsigned fence_ms;
    unsigned bridge_line;
    unsigned bridge_ms;
    unsigned phase;
    unsigned loops;
    unsigned requests;
    unsigned deferred;
    unsigned short_wait;
    unsigned long_wait;
    unsigned wake_queue;
    unsigned wake_work;
    unsigned wake_timer;
    unsigned wake_other;
    unsigned last_wait;
    unsigned tick;
    unsigned fast;
    unsigned table_bytes;
    unsigned table_fail;
    unsigned table_alloc_fail;
    unsigned first_table_phase;
    unsigned first_table_ms;
    unsigned submits;
    unsigned accepted;
    unsigned rejected;
    unsigned blocked;
    unsigned submit_bad;
    unsigned marker_sum;
    unsigned marker_epoch;
    unsigned marker_both;
    unsigned pump_empty;
    unsigned pump_uncovered;
    unsigned pump_visible;
    unsigned marker_first_ms;
    unsigned marker_last_ms;
    unsigned tx_irq;
    unsigned tx_cover;
    unsigned tx_read_mask;
    unsigned tx_dc;
    unsigned tx_dp;
    unsigned ring_rc;
    unsigned post_ms;
    unsigned last_ack_ms;
    unsigned longest_ack_ms;
    unsigned ack_lt1;
    unsigned ack_lt5;
    unsigned ack_lt20;
    unsigned ack_lt100;
    unsigned ack_slow;
    unsigned lp_migrations;
    unsigned lp_other;
    unsigned clock_error;
    unsigned max_loop_us;
    unsigned sample_count;
    unsigned flags;
    unsigned flow_attempts;
    unsigned flow_submit_bytes_lo;
    unsigned flow_submit_bytes_hi;
    unsigned tx_done_total;
    unsigned last_completed_age_ms;
    unsigned last_marker_slot;
    unsigned last_expected_epoch;
    unsigned last_seen_epoch;
    P425_TIME times[28];
    P425_POINT first, last;
    P425_SAMPLE samples[16];
} P425_RECORD;
C_ASSERT(sizeof(P425_RECORD)==2140u);
// SPDX-License-Identifier: MIT
#ifndef P425_TEST
#include <wdf.h>
#endif
// One first run per image, one writer (the existing port worker). These
// private pointers are never in the wire image. No caller waits for a save.
P425_RECORD gN976nPulse425;
#define P425R gN976nPulse425
static volatile LONG P425Life, P425Saving;
static void *P425Device;
static void *P425Owner;
static ULONGLONG P425Run, P425Since, P425LoopAt;
static unsigned P425Lp, P425LoopOpen, P425SampleAt;
static void P425Point(P425_POINT *p);

static ULONGLONG P425Now(void)
{
    ULONGLONG q;
    return KeQueryInterruptTimePrecise(&q);
}
static unsigned P425Ms(void) { return (unsigned)(P425Now()/10000u); }
static unsigned P425Cpu(void) { return KeGetCurrentProcessorNumberEx(NULL); }
static int P425Mine(void)
{
    return ReadAcquire(&P425Life)==2 && P425Owner==PsGetCurrentThread();
}
void Pulse425Arm(WDFDEVICE device,ULONGLONG run,unsigned token)
{
    if (!device || !run || !token || InterlockedCompareExchange(&P425Life,-1,0)!=0) return;
    P425Device=device;
    P425Run=run;
    P425R.magic=0x35323450u;
    P425R.version=1; P425R.bytes=sizeof(P425R);
    P425R.run_low=(unsigned)run; P425R.run_high=(unsigned)(run>>32);
    P425R.token=token; P425R.start_ms=(unsigned)(KeQueryInterruptTime()/10000u);
    P425R.table_bytes=(unsigned)PLAN_BYTES;
    InterlockedExchange(&P425Life,1);
}
// Only the post-containment quarantine and release paths call this. Publish
// immutable data once; a failed registry write permits a later release retry.
void Pulse425Persist(WDFDEVICE device)
{
    WDFKEY key;
    DECLARE_CONST_UNICODE_STRING(name,L"Pulse425");
    if (KeGetCurrentIrql()!=PASSIVE_LEVEL || ReadAcquire(&P425Life)!=3 ||
        P425Device!=device || InterlockedCompareExchange(&P425Saving,1,0)!=0) return;
    NTSTATUS s=WdfDeviceOpenRegistryKey(device,PLUGPLAY_REGKEY_DEVICE,KEY_SET_VALUE,
                                         WDF_NO_OBJECT_ATTRIBUTES,&key);
    if (NT_SUCCESS(s)) {
        s=WdfRegistryAssignValue(key,&name,REG_BINARY,sizeof(P425R),&P425R);
        WdfRegistryClose(key);
    }
    InterlockedExchange(&P425Saving,NT_SUCCESS(s)?2:0);
}
static unsigned P425Us(ULONGLONG delta)
{
    return delta/10u>0xffffffffu?0xffffffffu:(unsigned)(delta/10u);
}
static ULONGLONG P425Span(ULONGLONG start,ULONGLONG end)
{
    if (end>=start) return end-start;
    ++P425R.clock_error;
    return 0;
}
static void P425Add(unsigned slot,ULONGLONG delta)
{
    P425_TIME *p=&P425R.times[slot];
    ULONGLONG sum=(((ULONGLONG)p->ticks_hi<<32)|p->ticks_lo)+delta;
    unsigned us=P425Us(delta);
    ++p->count;
    p->ticks_lo=(unsigned)sum; p->ticks_hi=(unsigned)(sum>>32);
    if (p->max_us<us) p->max_us=us;
}
// Segment timing includes pre-emption. LP attribution is endpoint sampling,
// not CPU cycle accounting. Record migrations rather than assigning them.
static void P425Phase(unsigned next)
{
    if (!P425Mine()) return;
    unsigned phase=P425R.phase, lp=P425Cpu();
    ULONGLONG now=P425Now(), span=P425Span(P425Since,now);
    P425Add(phase,span);
    if (phase!=8 && phase!=0) {
        P425Add(9,span);
        if (lp!=P425Lp) ++P425R.lp_migrations;
        else if (lp>=8) ++P425R.lp_other;
        else P425Add(11+lp,span);
    }
    if (P425LoopOpen && (next==1 || next==8 || next==0)) {
        unsigned us=P425Us(P425Span(P425LoopAt,now));
        if (P425R.max_loop_us<us) P425R.max_loop_us=us;
        P425LoopOpen=0;
    }
    if (next==1) {
        P425LoopAt=now; P425LoopOpen=1;
        ++P425R.loops;
    }
    P425Since=now; P425Lp=lp; P425R.phase=next;
}
static void P425Table(ULONGLONG start,int ok,int alloc)
{
    if (!P425Mine()) return;
    ULONGLONG delta=P425Span(start,P425Now());
    P425Add(10,delta);
    P425Add(19+P425R.phase,delta);
    if (!ok) {
        if (!P425R.table_fail) {
            P425R.first_table_phase=P425R.phase;
            P425R.first_table_ms=P425Ms();
        }
        ++P425R.table_fail;
        if (!alloc) ++P425R.table_alloc_fail;
    }
}
static void P425Fault(unsigned site,unsigned detail)
{
    if (!P425Mine() || P425R.first_site) return;
    P425R.first_detail=detail; P425R.first_ms=P425Ms();
    P425R.first_phase=P425R.phase; P425R.first_lp=P425Cpu(); P425R.first_loop=P425R.loops;
    P425Point(&P425R.first);
    P425R.first_site=site;
}
// TxSta.c and WinBridge.cpp provide numeric call-site tags, never frame data.
void Pulse425Fence(unsigned line,unsigned why,unsigned state)
{
    if (!P425Mine() || P425R.fence_line) return;
    P425R.fence_reason=why; P425R.fence_state=state;
    P425R.fence_ms=P425Ms(); P425R.fence_line=line;
    if (why!=6u) P425Fault(4000u+line,why);
}
void Pulse425Bridge(ULONGLONG run,unsigned line)
{
    if (!P425Mine() || P425Run!=run || P425R.bridge_line) return;
    P425R.bridge_ms=P425Ms(); P425R.bridge_line=line;
}
static void P425Wait(NTSTATUS s)
{
    if (!P425Mine()) return;
    P425R.last_wait=(unsigned)s;
    if (s==STATUS_WAIT_0) ++P425R.wake_queue;
    else if (s==STATUS_WAIT_0+1) ++P425R.wake_work;
    else if (s==STATUS_TIMEOUT) ++P425R.wake_timer;
    else ++P425R.wake_other;
}
static void P425Marker(unsigned sum,unsigned actual,unsigned expected,unsigned slot)
{
    if (!P425Mine()) return;
    if (!P425R.marker_sum && !P425R.marker_epoch && !P425R.marker_both)
        P425R.marker_first_ms=P425Ms();
    if (!sum) ++P425R.marker_epoch;
    else if (actual==expected) ++P425R.marker_sum;
    else ++P425R.marker_both;
    P425R.last_marker_slot=slot;
    P425R.last_expected_epoch=expected; P425R.last_seen_epoch=actual;
    P425R.marker_last_ms=P425Ms();
}
static void P425Submit(int rc,unsigned bytes)
{
    if (!P425Mine()) return;
    ++P425R.flow_attempts;
    if (rc==0) {
        ++P425R.submits;
        P425R.post_ms=P425Ms();
        P425R.flow_submit_bytes_lo+=bytes;
        if (P425R.flow_submit_bytes_lo<bytes) ++P425R.flow_submit_bytes_hi;
    } else if (rc==4) ++P425R.blocked;
    else ++P425R.submit_bad;
}
static void P425Ack(ULONGLONG started,int success)
{
    if (!P425Mine()) return;
    ULONGLONG now=P425Now()/10000u;
    unsigned ms=(unsigned)P425Span(started,now);
    P425R.last_ack_ms=(unsigned)now;
    P425R.last_completed_age_ms=ms;
    ++P425R.tx_done_total;
    if (success) ++P425R.accepted; else ++P425R.rejected;
    if (ms>P425R.longest_ack_ms) P425R.longest_ack_ms=ms;
    if (!ms) ++P425R.ack_lt1;
    else if (ms<5u) ++P425R.ack_lt5;
    else if (ms<20u) ++P425R.ack_lt20;
    else if (ms<100u) ++P425R.ack_lt100;
    else ++P425R.ack_slow;
}
#endif

#define SCRATCH_HOST_CAP 0x1407u
#define VERSION_CREDIT_ID 1u
#define VERSION_TRANSACTION 1u

volatile CTRL_RECEIPT gN976nCtrl1 = {0x314c5443,1,sizeof(CTRL_RECEIPT)};
volatile CTRL_PULSE_RECEIPT gN976nCtrlPulse = {CTRL_PULSE_SIGNATURE,1,sizeof(CTRL_PULSE_RECEIPT)};

void CtrlPulseBegin(ULONG token, ULONGLONG run)
{
    CTRL_PULSE_RECEIPT fresh = {CTRL_PULSE_SIGNATURE,1,sizeof(CTRL_PULSE_RECEIPT),
                                token,(ULONG)run,(ULONG)(run >> 32)};
    gN976nCtrlPulse = fresh;
}

C_ASSERT(sizeof(ULONG)==4);
C_ASSERT(sizeof(CTRL_RECEIPT)==32*sizeof(ULONG));

static BOOLEAN Gate(const CTRL_TRANSPORT *t, enum CTRL_CHECK mode)
{
    return t->R.Check && !ReadAcquire(&t->BadLink) &&
        t->R.Check(t->R.Context,t->Layout.Token,mode);
}

static PULONG Word(PUCHAR va, ULONG offset) { return (PULONG)(va+offset); }
static BOOLEAN InTcm(ULONG a, ULONG bytes)
{
    return a>=RAM_BOTTOM && a<RAM_END && bytes<=RAM_END-a && !(a&(bytes-1u));
}

static int Chip32(CTRL_TRANSPORT *t, ULONG a, ULONG *value)
{
    if(!InTcm(a,4) || !Gate(t,CtrlWindow)) return 0;
    *value=READ_REGISTER_ULONG(Word(t->R.Tcm,a));
    return 1;
}

static int Set32(CTRL_TRANSPORT *t,ULONG a,ULONG value)
{
    ULONG got;
    if(!InTcm(a,4) || !Gate(t,CtrlCold)) return 0;
    WRITE_REGISTER_ULONG(Word(t->R.Tcm,a),value);
    return Chip32(t,a,&got) && got==value;
}

static int Set16(CTRL_TRANSPORT *t,ULONG a,USHORT value, enum CTRL_CHECK mode)
{
    if(!InTcm(a,2) || !Gate(t,mode)) return 0;
    WRITE_REGISTER_USHORT((PUSHORT)(t->R.Tcm+a),value);
    return Gate(t,mode) && READ_REGISTER_USHORT((PUSHORT)(t->R.Tcm+a))==value;
}

static BOOLEAN StillFirmware(CTRL_TRANSPORT *t)
{
    ULONG tail,flags,info;
    if(!Chip32(t,RAM_END-4,&tail) || tail!=t->Layout.Shared ||
       !Chip32(t,tail,&flags) || flags!=t->Layout.Flags ||
       !Chip32(t,tail+0x30,&info) || info!=t->Layout.RingInfo) return FALSE;
    ULONG table[5];
    for(ULONG i=0;i<5;i++)
        if(!Chip32(t,info+4*i,&table[i])) return FALSE;
    ULONG stride=(flags&0x100000u)?2u:4u;
    if(stride!=t->Layout.IndexStride) return FALSE;
    for(ULONG i=0;i<RING1_COMMON;i++) {
        ULONG first=i<2?1u:3u, idx=i<2?i:i-2;
        const struct RING1_COMMON_RING *r=&t->Layout.Ring[i];
        if(r->Descriptor!=table[0]+16*i || !InTcm(r->Descriptor,4) ||
           r->Producer!=table[first]+idx*stride || !InTcm(r->Producer,2) ||
           r->Consumer!=table[first+1]+idx*stride || !InTcm(r->Consumer,2)) return FALSE;
    }
    return TRUE;
}

// The original allocator returned one physically contiguous NC allocation;
// prove its alignment, extent and pages before interpreting the payload VAs.
static BOOLEAN FindPayload(CTRL_TRANSPORT *t)
{
    RING1_OFFLINE_DOMAIN *d=t->R.Domain;
    ULONGLONG base=(ULONGLONG)MmGetPhysicalAddress(d->Allocation).QuadPart;
    ULONGLONG root=d->Lease.L1Physical;
    if(root<base || root-base>ROOT_BYTES-PAGE_SIZE || (root&(ROOT_BYTES-1)) ||
       (base&(PAGE_SIZE-1)) || d->Lease.L2Physical!=root+ROOT_BYTES ||
       d->Lease.PayloadPhysical!=root+PLAN_BYTES || d->Lease.PayloadPages!=TxPayloadPages ||
       d->Lease.IovaPages!=TxIovaPages || d->Lease.Shareable!=0) return FALSE;
    t->Payload=(PUCHAR)d->Allocation+(SIZE_T)(root-base)+PLAN_BYTES;
    for(ULONG i=0;i<TxPayloadPages;i++)
        if((ULONGLONG)MmGetPhysicalAddress(t->Payload+i*PAGE_SIZE).QuadPart !=
           d->Lease.PayloadPhysical+(ULONGLONG)i*PAGE_SIZE) return FALSE;
    return TRUE;
}

// Read back all root/leaf/padding entries using aligned register access.
// Called only at PASSIVE_LEVEL before any publication and at retirement.
#if defined(_MSC_VER) && defined(_M_ARM64) || defined(TABLE426_TEST)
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
#else
static BOOLEAN TableIntact(CTRL_TRANSPORT *t)
{
#if defined(_MSC_VER) && defined(_M_ARM64)
    ULONGLONG started425=P425Now();
#endif

    RING1_OFFLINE_DOMAIN *d=t->R.Domain;
    struct MSG1_TABLE_IMAGE *copy=ExAllocatePool2(POOL_FLAG_PAGED,PLAN_BYTES,'1ltC');

#if defined(_MSC_VER) && defined(_M_ARM64)
    if(!copy) { P425Table(started425,0,0); return FALSE; }
#else
    if(!copy) return FALSE;
#endif

    READ_REGISTER_BUFFER_ULONG((PULONG)(t->Payload-PLAN_BYTES),(PULONG)copy,(ULONG)(PLAN_BYTES/4));
    BOOLEAN ok=(BOOLEAN)(Msg1VerifyPrivateTable(&d->Lease,d->Plan.Pages,TxPayloadPages,copy)==1);
    ExFreePoolWithTag(copy,'1ltC');
#if defined(_MSC_VER) && defined(_M_ARM64)
    P425Table(started425,ok,1);
#endif

    if(ok) ++gN976nCtrl1.GuardsChecked;
    return ok;
}

#endif

// Translate one owned IOVA segment to one present page. No guard or DMA
// address is ever interpreted as a host VA or as a physical PTE address.
static PUCHAR PayloadAt(CTRL_TRANSPORT *t,ULONG iova,ULONG bytes)
{
    const struct TX_DMA_PLAN *p=&t->R.Domain->Plan;
    ULONG within=iova&(PAGE_SIZE-1);
    if(!bytes || bytes>PAGE_SIZE-within) return NULL;
    for(ULONG i=0;i<TxPayloadPages;i++) {
        if(p->Pages[i].Iova!=iova-within) continue;
        if(p->Pages[i].PayloadPage>=TxPayloadPages || p->Pages[i].Access!=Msg1DmaReadWrite) return NULL;
        return t->Payload+p->Pages[i].PayloadPage*PAGE_SIZE+within;
    }
    return NULL;
}

static BOOLEAN PlanMatches(CTRL_TRANSPORT *t)
{
    RING1_OFFLINE_DOMAIN *d=t->R.Domain;
    ULONG page=MSG1_ARENA_BYTES/PAGE_SIZE, used=0, first=d->Lease.FirstIova;
    const ULONG lens[]={40u,32u,24u,24u,40u}, depths[]={64u,512u,64u,1024u,512u};
    const ULONG creditPages[]={1u,3u,4u};
    if(!first || (first&(PAGE_SIZE-1)) ||
       (ULONGLONG)first+TxIovaPages*PAGE_SIZE> (1ULL<<32)) return FALSE;
    for(ULONG i=0;i<3;i++,used++) {
        if(d->Plan.Pages[used].Iova!=first+creditPages[i]*PAGE_SIZE ||
           d->Plan.Pages[used].PayloadPage!=used) return FALSE;
    }
    for(ULONG i=0;i<=RING1_COMMON;i++) {
        ULONG bytes=8, addr=d->Plan.Control.ScratchIova;
        if(i<RING1_COMMON) {
            if(t->Layout.Ring[i].Depth!=depths[i] || t->Layout.Ring[i].ItemBytes!=lens[i])
                return FALSE;
            bytes=depths[i]*lens[i]; addr=d->Plan.Control.RingIova[i];
        }
        if(addr!=first+page*PAGE_SIZE) return FALSE;
        for(ULONG n=0;n<(bytes+PAGE_SIZE-1)/PAGE_SIZE;n++,page++,used++) {
            if(used>=RING1_DMA_PAGES || d->Plan.Pages[used].Iova!=first+page*PAGE_SIZE ||
               d->Plan.Pages[used].PayloadPage!=used) return FALSE;
        }
        ++page;
    }
    if (page!=RING1_ARENA_PAGES || used!=RING1_DMA_PAGES) return FALSE;
    for (ULONG i=0;i<RadioCreditSlots;++i,++used,page+=2) {
        const struct MSG1_PAGE_MAP *map=&d->Plan.Pages[used];
        if (map->Iova != first+page*PAGE_SIZE || map->PayloadPage != used ||
            map->Access != Msg1DmaReadWrite) return FALSE;
    }
    if (page!=RadioIovaPages || used!=RadioPayloadPages || d->Plan.FlowIova!=first+page*PAGE_SIZE)
        return FALSE;
    for (ULONG i=0;i<TxStaRingPages;++i,++used,++page) {
        const struct MSG1_PAGE_MAP *m=&d->Plan.Pages[used];
        if (m->Iova!=first+page*PAGE_SIZE || m->PayloadPage!=used || m->Access!=Msg1DmaReadWrite) return FALSE;
    }
    ++page;
    const struct MSG1_PAGE_MAP *payload=&d->Plan.Pages[used];
    return used+1==TxPayloadPages && page+2==TxIovaPages && d->Plan.PayloadIova==first+page*PAGE_SIZE &&
        payload->Iova==d->Plan.PayloadIova && payload->PayloadPage==used && payload->Access==Msg1DmaReadWrite;
}

static BOOLEAN PublishRings(CTRL_TRANSPORT *t)
{
    const struct TX_DMA_PLAN *p=&t->R.Domain->Plan;
    ULONG s=t->Layout.Shared;
    if(!Set32(t,s+0x54,SCRATCH_HOST_CAP)) return FALSE;
    gN976nCtrl1.HostCap=SCRATCH_HOST_CAP;
    for(ULONG i=0;i<RING1_COMMON;i++) {
        const struct RING1_COMMON_RING *r=&t->Layout.Ring[i];
        if(!Set32(t,r->Descriptor+8,p->Control.RingIova[i]) || !Set32(t,r->Descriptor+12,0) ||
           !Set16(t,r->Descriptor+4,(USHORT)r->Depth,CtrlCold) ||
           !Set16(t,r->Descriptor+6,(USHORT)r->ItemBytes,CtrlCold) ||
           !Set16(t,r->Producer,0,CtrlCold) || !Set16(t,r->Consumer,0,CtrlCold)) return FALSE;
        ++gN976nCtrl1.ConfiguredRings;
    }
    return Set32(t,s+0x38,p->Control.ScratchIova) && Set32(t,s+0x3c,0) &&
        Set32(t,s+0x34,8) && StillFirmware(t);
}

NTSTATUS CtrlPrepare(CTRL_TRANSPORT *t,const CTRL_RESOURCES *r)
{
    if(!r || !t || t->R.Run || !r->Tcm || !r->Bar0 || !r->Elbi || !r->Ltssm || !r->Run ||
       !r->Domain || !r->Domain->Allocation || !r->Layout || !r->Check ||
       !r->Layout->Token || r->Layout->Status!=Ring1Ready) return STATUS_INVALID_PARAMETER;
    t->R=*r; t->Layout=*r->Layout;
    t->R.Layout=&t->Layout;
    KeInitializeEvent(&t->Work,SynchronizationEvent,FALSE);
    gN976nCtrl1=(CTRL_RECEIPT){0x314c5443,1,sizeof(CTRL_RECEIPT)};
    gN976nCtrl1.Token=t->Layout.Token;
    gN976nCtrl1.Stage=1;
    NTSTATUS status=STATUS_DEVICE_CONFIGURATION_ERROR;
    // Supported endpoint uses non-DAR DB0/1, non-IDMA, XOR, ordinary TCM indices.
    if((t->Layout.Flags & (0x80000000u|0x00410000u|0x000606ffu))!=0x40007u ||
       !(t->Layout.Flags&0x10000000u) || !Gate(t,CtrlCold) || !StillFirmware(t) ||
       !FindPayload(t) || !PlanMatches(t) || !TableIntact(t)) goto done;
    gN976nCtrl1.Stage=2;
    if(!PublishRings(t) || !Gate(t,CtrlCold)) goto done;
    // The endpoint is exclusively owned. Snapshot only after link freshness.
    t->SavedMask=READ_REGISTER_ULONG(Word(r->Bar0,EP_MASK));
    if(t->SavedMask==MAXULONG) goto done;
    t->MaskSaved=TRUE;
    if(!Gate(t,CtrlCold)) goto done;
    WRITE_REGISTER_ULONG(Word(r->Bar0,EP_MASK),t->SavedMask|EP_SOURCES);
    if(!Gate(t,CtrlCold) ||
       READ_REGISTER_ULONG(Word(r->Bar0,EP_MASK))!=(t->SavedMask|EP_SOURCES)) goto done;
    t->Configured=TRUE;
    gN976nCtrl1.Stage=3;
    status=STATUS_SUCCESS;
done:
    gN976nCtrl1.Status=(ULONG)status;
    return status;
}

static int ChOwn(void *v,MSG1_U64 run,const struct MSG1_BINDING *b)
{
    CTRL_TRANSPORT *t=v;
    return run==t->R.Run && b->Generation==t->Layout.Token && t->Configured &&
        ReadAcquire(&t->Listening) && Gate(t,CtrlMaster);
}

static int ChReadIndex(void *v,uint32_t a,MSG1_U16 *out)
{
    CTRL_TRANSPORT *t=v;
    if(!InTcm(a,2) || !Gate(t,CtrlMaster)) return 0;
    // Only the two fixed control rings participate in this transaction.
    const struct RING1_COMMON_RING *h=&t->Layout.Ring[0], *d=&t->Layout.Ring[2];
    if(a!=h->Producer && a!=h->Consumer && a!=d->Producer && a!=d->Consumer) return 0;
    *out=READ_REGISTER_USHORT((PUSHORT)(t->R.Tcm+a));
    if(a==h->Producer) gN976nCtrl1.H2dProducer=*out;
    if(a==h->Consumer) gN976nCtrl1.H2dConsumer=*out;
    if(a==d->Producer) {
        gN976nCtrl1.D2hProducer=*out;
        // A timer wake can only complete marker visibility for slots which
        // were actually published at the attributed IRQ. Fail closed on a
        // foreign producer (the only legal prefix lengths are zero, one, two).
        if(t->LimitProducer && *out<=2 && *out>t->ProducerAtIrq)
            *out=t->ProducerAtIrq;
    }
    if(a==d->Consumer) gN976nCtrl1.D2hConsumer=*out;
    return 1;
}

static int ChWriteIndex(void *v,uint32_t a,MSG1_U16 value)
{
    CTRL_TRANSPORT *t=v;
    if(a==t->Layout.Ring[0].Producer) {
        if(value!=2) return 0;
    } else if(a==t->Layout.Ring[2].Consumer) {
        if(value!=1 && value!=2) return 0;
    } else return 0;
    return Set16(t,a,value,CtrlMaster);
}

static int ChPayload(void *v)
{
    CTRL_TRANSPORT *t=v;
    ULONG base=t->R.Domain->Lease.FirstIova;
    if(!Gate(t,CtrlMaster)) return 0;
    for(ULONG n=0;n<3;n++) {
        ULONG off=n==0?MSG1_INPUT_OFFSET:MSG1_RESPONSE_OFFSET+(n-1)*PAGE_SIZE;
        PULONG p=(PULONG)PayloadAt(t,base+off,PAGE_SIZE);
        if(!p) return 0;
        for(ULONG i=0;i<PAGE_SIZE/sizeof(ULONG);i++) WRITE_REGISTER_ULONG(p+i,n?0xa5a5a5a5u:0u);
    }
    return 1;
}

static int ChPut(void *v,MSG1_U16 slot,const uint8_t *src)
{
    CTRL_TRANSPORT *t=v;
    if(slot>1 || !Gate(t,CtrlMaster)) return 0;
    ULONG words[MSG1_SUBMIT_BYTES/4];
    PUCHAR dest=PayloadAt(t,t->R.Domain->Plan.Control.RingIova[0]+(ULONG)slot*MSG1_SUBMIT_BYTES,
                          MSG1_SUBMIT_BYTES);
    if(!dest) return 0;
    RtlCopyMemory(words,src,sizeof(words));
    WRITE_REGISTER_BUFFER_ULONG((PULONG)dest,words,RTL_NUMBER_OF(words));
    return 1;
}

static int ChGet(void *v,MSG1_U16 slot,uint8_t *out)
{
    CTRL_TRANSPORT *t=v;
    if(slot>1 || !Gate(t,CtrlMaster)) return 0;
    ULONG words[MSG1_COMPLETE_BYTES/4];
    PUCHAR src=PayloadAt(t,t->R.Domain->Plan.Control.RingIova[2]+(ULONG)slot*MSG1_COMPLETE_BYTES,
                         MSG1_COMPLETE_BYTES);
    if(!src) return 0;
    READ_REGISTER_BUFFER_ULONG((PULONG)src,words,RTL_NUMBER_OF(words));
    for(ULONG i=0;i<RTL_NUMBER_OF(words);i++) gN976nCtrl1.LastSlot[i]=words[i];
    RtlCopyMemory(out,words,sizeof(words));
    return 1;
}

static int ChBarrier(void *v)
{
    CTRL_TRANSPORT *t=v;
    KeMemoryBarrier();
    return Gate(t,CtrlMaster);
}

static int ChDoorbell(void *v)
{
    CTRL_TRANSPORT *t=v;
    if(!Gate(t,CtrlMaster)) return 0;
    // Publish the ISR gate before the write: the endpoint may answer the DB
    // immediately. A pre-existing uncorrelated IRQ cannot synthesize slots.
    InterlockedExchange(&t->Issued,1);
    WRITE_REGISTER_ULONG(Word(t->R.Bar0,EP_DB0),0x12345678u);
    ++gN976nCtrl1.Doorbells;
    return 1;
}

static int ChResult(void *v,uint8_t *out)
{
    CTRL_TRANSPORT *t=v;
    ULONG base=t->R.Domain->Lease.FirstIova;
    if(!Gate(t,CtrlMaster) || !TableIntact(t)) return 0;
    ULONG result=0;
    for(ULONG n=0;n<3;n++) {
        ULONG off=n==0?MSG1_INPUT_OFFSET:MSG1_RESPONSE_OFFSET+(n-1)*PAGE_SIZE;
        PULONG p=(PULONG)PayloadAt(t,base+off,PAGE_SIZE);
        if(!p) return 0;
        for(ULONG i=0;i<PAGE_SIZE/sizeof(ULONG);i++) {
            ULONG word=READ_REGISTER_ULONG(p+i);
            if(n==1 && i==0) result=word;
            else if(!(n==1 && i==1) && word!=(n?0xa5a5a5a5u:0u)) return 0;
        }
    }
    if(!Gate(t,CtrlMaster) || !StillFirmware(t)) return 0;
    RtlCopyMemory(out,&result,sizeof(result)); return 1;
}

// Both sources are latched hardware status. Do not claim another root pulse,
// count a timer, or acknowledge endpoint bits outside the installed mask.
// Under the IRQ object's lock, disable only Listening before revoking the BAR.
BOOLEAN CtrlIsr(CTRL_TRANSPORT *t)
{
    if(!ReadAcquire(&t->Listening) || !Gate(t,CtrlMaster)) return FALSE;
    BOOLEAN issuedAtEntry=(BOOLEAN)(ReadAcquire(&t->Issued)!=0);
    ULONG root=READ_REGISTER_ULONG(Word(t->R.Elbi,0));
    if(root==MAXULONG || (root&ROOT_LINKDOWN)) {
        gN976nCtrl1.RootPending=root;
        InterlockedExchange(&t->BadLink,1); return FALSE;
    }
    if(!(root&ROOT_ASSERT) || !Gate(t,CtrlMaster)) return FALSE;
    ULONG enable=READ_REGISTER_ULONG(Word(t->R.Elbi,12));
    if(enable==MAXULONG) { InterlockedExchange(&t->BadLink,1); return FALSE; }
    root&=enable&ROOT_ASSERT;
    if(!root || !Gate(t,CtrlMaster)) return FALSE;
    ULONG bits=READ_REGISTER_ULONG(Word(t->R.Bar0,EP_STATUS));
    if(bits==MAXULONG || !Gate(t,CtrlMaster)) {
        InterlockedExchange(&t->BadLink,1); return FALSE;
    }
    ULONG mask=READ_REGISTER_ULONG(Word(t->R.Bar0,EP_MASK));
    if(mask==MAXULONG) { InterlockedExchange(&t->BadLink,1); return FALSE; }
    bits&=mask&EP_SOURCES;
    if(!bits || !Gate(t,CtrlMaster)) return FALSE;
    gN976nCtrl1.RootPending=root;
    gN976nCtrl1.EndpointPending=bits;
    USHORT observed=0, observedRx=0, observedTx=0;
    if(issuedAtEntry) {
        // Sample the device's TCM producer before W1C. An interrupt which
        // preceded the slot can never supply its proof, even if DMA shows up
        // in a later timer tick. At most two slots, with no wrap in this run.
        observed=READ_REGISTER_USHORT((PUSHORT)(t->R.Tcm+t->Layout.Ring[2].Producer));
        if(!Gate(t,CtrlMaster)) return FALSE;
        observedRx=READ_REGISTER_USHORT((PUSHORT)(t->R.Tcm+t->Layout.Ring[4].Producer));
        if(!Gate(t,CtrlMaster)) return FALSE;
        observedTx=READ_REGISTER_USHORT((PUSHORT)(t->R.Tcm+t->Layout.Ring[3].Producer));
        KeMemoryBarrier();
        if(!Gate(t,CtrlMaster)) return FALSE;
    }
    WRITE_REGISTER_ULONG(Word(t->R.Bar0,EP_STATUS),bits);
    // Flush the posted W1C before the root pulse. The very same bit can
    // legally reassert for a second completion: do not require it to be zero.
    if(!Gate(t,CtrlMaster) || READ_REGISTER_ULONG(Word(t->R.Bar0,EP_MASK))==MAXULONG) {
        InterlockedExchange(&t->BadLink,1); return FALSE;
    }
    if(!Gate(t,CtrlMaster)) return FALSE;
    WRITE_REGISTER_ULONG(Word(t->R.Elbi,0),root);
    LONG serial=InterlockedIncrement(&t->Serial);
    if(issuedAtEntry)
        InterlockedExchange64(&t->IrqWatermark,(LONG64)(((ULONGLONG)(ULONG)serial<<32)|((ULONGLONG)observedRx<<16)|observed));
    if(issuedAtEntry) InterlockedExchange64(&t->TxIrqWatermark,(LONG64)(((ULONGLONG)(ULONG)serial<<32)|observedTx));
    gN976nCtrl1.IrqSerial=(ULONG)serial;
    return TRUE;
}

void CtrlDpc(CTRL_TRANSPORT *t)
{
    // The PASSIVE owner remains serialized across Msg1 publication, receipts
    // and retirement. No MMIO, waits, or ACPI methods in this DPC.
    KeSetEvent(&t->Work,IO_NO_INCREMENT,FALSE);
}

static ULONGLONG NowMs(void)
{
    ULONGLONG accurate;
    return KeQueryInterruptTimePrecise(&accurate)/10000u;
}

static void Record(const CTRL_TRANSPORT *t)
{
    gN976nCtrl1.Committed=t->Channel.Committed;
    gN976nCtrl1.State=t->Channel.Tx.State; gN976nCtrl1.Reason=t->Channel.Tx.Reason;
    gN976nCtrl1.ChannelFault=t->Channel.Fault;
    gN976nCtrl1.ResponseVersion=t->Channel.Tx.Version;
}

NTSTATUS CtrlRun(CTRL_TRANSPORT *t)
{
    if(!t || !t->Configured || t->Channel.Run || !Gate(t,CtrlMaster) || !StillFirmware(t))
        return STATUS_INVALID_DEVICE_STATE;
    NTSTATUS status=STATUS_DEVICE_PROTOCOL_ERROR;
    // At PostInterruptsEnabled the external port has activated protection
    // and BME. The root enable is owned by firmware; only read it here.
    BOOLEAN first = gN976nCtrlPulse.Token == t->Layout.Token &&
        gN976nCtrlPulse.RunLow == (ULONG)t->R.Run &&
        gN976nCtrlPulse.RunHigh == (ULONG)(t->R.Run >> 32) &&
        !gN976nCtrlPulse.PulseAttempted;
    if (first) {
        gN976nCtrlPulse.PulseAttempted = 1;
        KeMemoryBarrier();
    }
    ULONG pulse=READ_REGISTER_ULONG(Word(t->R.Elbi,0));
    BOOLEAN owned = TRUE;
    if (first) {
        gN976nCtrlPulse.PulseRaw = pulse;
        KeMemoryBarrier();
        gN976nCtrlPulse.PulseReturned = 1;
        // Read only the dedicated root-complex word while Listening is still off.
        // Gate checks the live master lease, fault/removal and BadLink in memory.
        // Never touch more MMIO after an inaccessible PULSE or revoked ownership.
        owned = pulse != MAXULONG && Gate(t,CtrlMaster);
        if (owned) {
            gN976nCtrlPulse.LtssmAttempted = 1;
            KeMemoryBarrier();
            gN976nCtrlPulse.LtssmRaw = READ_REGISTER_ULONG(t->R.Ltssm);
            KeMemoryBarrier();
            gN976nCtrlPulse.LtssmReturned = 1;
        }
    }
    if(pulse==MAXULONG || (pulse&ROOT_LINKDOWN)) {
        InterlockedExchange(&t->BadLink,1); goto done;
    }
    if(!owned || !Gate(t,CtrlMaster)) goto done;
    ULONG enable=READ_REGISTER_ULONG(Word(t->R.Elbi,12));
    if(enable==MAXULONG || (enable&ROOT_ASSERT)!=ROOT_ASSERT) goto done;
    InterlockedExchange(&t->Listening,1);
    if(!Gate(t,CtrlMaster)) goto done;
    WRITE_REGISTER_ULONG(Word(t->R.Bar0,EP_DB1),0x12345678u);
    ++gN976nCtrl1.HostReady;
    gN976nCtrl1.Stage=4;
    struct MSG1_BINDING binding={0};
    binding.Generation=t->Layout.Token;
    binding.IrqAtStart=(ULONG)ReadAcquire(&t->Serial);
    binding.PrivateIovaBase=t->R.Domain->Lease.FirstIova;
    binding.PrivateBytes=MSG1_ARENA_BYTES; binding.PostedBufferId=VERSION_CREDIT_ID;
    binding.TransactionId=VERSION_TRANSACTION; binding.SubmitDepth=64;
    binding.FirstPhase=0x80; binding.SubmitEpoch=1; binding.CompleteEpoch=1;
    binding.Sync=Msg1XorMarker;
    struct CHANNEL_IO io={t,ChOwn,ChReadIndex,ChWriteIndex,ChPayload,ChPut,ChGet,
                          ChBarrier,ChBarrier,ChDoorbell,ChResult};
    if(!ChannelStart(&t->Channel,&io,&t->Layout,&binding,t->R.Run,NowMs())) goto done;
    gN976nCtrl1.Stage=5;
    while(t->Channel.Tx.State>=Msg1AwaitAck && t->Channel.Tx.State<=Msg1AwaitRetire) {
        LARGE_INTEGER interval;
        interval.QuadPart=-10000; // retry marker visibility only with a real prior IRQ
        (void)KeWaitForSingleObject(&t->Work,Executive,KernelMode,FALSE,&interval);
        ULONGLONG stamp=(ULONGLONG)InterlockedCompareExchange64(&t->IrqWatermark,0,0);
        ULONG serial=(ULONG)(stamp>>32);
        t->ProducerAtIrq=(USHORT)stamp;
        t->LimitProducer=TRUE;
        unsigned before=t->Channel.Committed;
        if(t->ProducerAtIrq>2) {
            t->Channel.Fault=ChannelForeignProgress;
            Msg1Cancel(&t->Channel.Tx);
        } else {
            ChannelService(&t->Channel,t->R.Run,serial,NowMs());
        }
        t->LimitProducer=FALSE;
        if(before==0 && t->Channel.Committed>=1) gN976nCtrl1.AckSerial=serial;
        if(before<2 && t->Channel.Committed==2) gN976nCtrl1.ResultSerial=serial;
    }
    if(t->Channel.Tx.State==Msg1Complete) { status=STATUS_SUCCESS; gN976nCtrl1.Stage=6; }
    else if(t->Channel.Tx.Reason==Msg1Timeout) status=STATUS_IO_TIMEOUT;
done:
    // Capture producer progress even if the interrupt never arrived. These
    // diagnostic reads cannot consume a slot, generate an IRQ or change PASS.
    if(t->Channel.Run && Gate(t,CtrlMaster)) {
        MSG1_U16 unused;
        const struct RING1_COMMON_RING *h=&t->Layout.Ring[0],*d=&t->Layout.Ring[2];
        (void)ChReadIndex(t,h->Producer,&unused);
        (void)ChReadIndex(t,h->Consumer,&unused);
        (void)ChReadIndex(t,d->Producer,&unused);
        (void)ChReadIndex(t,d->Consumer,&unused);
    }
    Record(t);
    gN976nCtrl1.Status=(ULONG)status;
    return status;
}

void CtrlDisarm(CTRL_TRANSPORT *t)
{
    InterlockedExchange(&t->Listening,0);
}

NTSTATUS CtrlStop(CTRL_TRANSPORT *t)
{
    if(!t || !t->R.Run) return STATUS_SUCCESS;
    if(ReadAcquire(&t->Listening)) return STATUS_INVALID_DEVICE_STATE;
    Msg1Cancel(&t->Channel.Tx);
    Record(t);
    if(!t->MaskSaved) return STATUS_SUCCESS;
    if(!Gate(t,CtrlWindow)) return STATUS_DEVICE_NOT_READY;
    ULONG active=READ_REGISTER_ULONG(Word(t->R.Bar0,EP_MASK));
    if(active==MAXULONG || (active!=(t->SavedMask|EP_SOURCES) && active!=t->SavedMask))
        return STATUS_DEVICE_PROTOCOL_ERROR;
    if(active!=t->SavedMask) {
        if(!Gate(t,CtrlWindow)) return STATUS_DEVICE_NOT_READY;
        WRITE_REGISTER_ULONG(Word(t->R.Bar0,EP_MASK),t->SavedMask);
    }
    if(!Gate(t,CtrlWindow) || READ_REGISTER_ULONG(Word(t->R.Bar0,EP_MASK))!=t->SavedMask)
        return STATUS_DEVICE_PROTOCOL_ERROR;
    gN976nCtrl1.MaskRestored=1;
    t->Configured=FALSE; t->MaskSaved=FALSE;
    return STATUS_SUCCESS;
}

#include "CtrlRadio.inc"
#include "RxTransport.inc"
#include "TxTransport.inc"
#include "WinLive.inc"
