/* SPDX-License-Identifier: GPL-2.0-only
 * Host fixture. A separate synthetic device sees bytes only across the
 * explicit synchronization callbacks. No host pointers from descriptors.
 */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "WvEngine.h"
#define BASE 0x01000000u
#define REG(a) sim.reg[(a)/4u]
#define COUNT(a) ((unsigned)(sizeof(a)/sizeof((a)[0])))
#define TICKS 100u
enum Behavior {
    GOOD, JS_ZERO, LOST_CLK, DEAD_CLK, ROLLBACK_CLK, BAD_ACK, BAD_JOB_SNAPSHOT,
    LOST_JOB, JOB_FAILED, JOB_BOTH, JOB_PEER, JOB_REPEAT, AS0_FAULT, AS0_FAULT_ONLY,
    MMU_PEER, GPU_RESET, GPU_PENDING, JS_BUSY, JS_OTHER, JOB_NEXT, JOB_MASK,
    WRONG_HEADER, WRONG_RESULT, NO_COPYBACK, CACHE_STALE, CACHE_TIMEOUT,
    CACHE_ACK_STICKY, CACHE_WRONG, STALE_CLEAN, BLOCK_UPDATE, BLOCK_LOCK,
    BLOCK_FLUSH, BLOCK_DISABLE, STALE_ROOT, REPLACE_PEER, HIGH_HALF,
    PEER_AFTER_SYNC, PEER_AFTER_JOB, PEER_AFTER_FLUSH, HEAD_TORN,
    COMMAND_DROPPED, CONFIG_TORN, POWER_DROP, LATE_ERROR, SYNC_SPOILED, LAST
};
static _Alignas(4096) unsigned cpu[11264];
static unsigned device[11264];
static unsigned golden[11264];
static unsigned completed[11264];
static struct {
    unsigned reg[0x3000/4],base,mode,startMode;
    unsigned steps,failAt,readAt,reads,failed,issued,writes,submitted,commands;
    unsigned polls,asBusy,jobBusy,cacheBusy,syncs,corrupt,peerIndex;
    unsigned long long clock;
    WvReport r;
} sim;
static unsigned cases,accepted,rejected,held,layoutChecks;
static const unsigned trace[][2]={
    {0x2408,0x888d88},{0x2400,BASE+0x1007},{0x2418,1},
    {0x1840,0x02000000},{0x1844,0},{0x1850,0x770077},{0x1854,0},{0x1858,0x83300},
    {0x1860,1},{0x1004,1},{0x30,8},{0x24,0x20000},{0x2410,31},
    {0x2418,2},{0x2418,5},{0x2430,1},{0x2400,0},{0x2408,0},{0x2410,0},{0x2418,1}
};
static void reset(unsigned mode)
{
    memset(&sim,0,sizeof(sim));
    memset(cpu,0xcd,sizeof(cpu)); memset(device,0x77,sizeof(device));
    sim.base=BASE; sim.mode=mode; sim.clock=1000;
    REG(0)=0x72110000; REG(0x10)=0x301; REG(0x14)=0x2830;
    REG(0x18)=255; REG(0x1c)=7; REG(0xc0)=0x20e;
    REG(0x140)=0x770077; REG(0x150)=REG(0x160)=1;
}
static int step(void *ctx)
{
    assert(ctx==&sim && !sim.failed);
    if (++sim.steps==sim.failAt) { sim.failed=1; return 0; }
    return 1;
}
static void signalJob(void)
{
    assert(sim.syncs==1 && sim.submitted==1 && !sim.jobBusy);
    REG(0x1000)=1; REG(0x1860)=0; REG(0x1824)=sim.mode==JS_ZERO?0:1;
    REG(0x34)=0;
    device[0x9000/4]=1; device[0x9100/4]=0xc0ffee42;
    switch(sim.mode) {
    case JOB_FAILED: REG(0x1000)=65536; break;
    case JOB_BOTH: REG(0x1000)=65537; break;
    case JOB_PEER: REG(0x1000)=3; break;
    case AS0_FAULT: REG(0x2000)=1; REG(0x241c)=0xc1; break;
    case AS0_FAULT_ONLY: REG(0x241c)=0xc1; break;
    case MMU_PEER: REG(0x2000)=0x20000; break;
    case GPU_RESET: REG(0x20)=0x100; break;
    case GPU_PENDING: REG(0x2c)=0x100; break;
    case JS_BUSY: REG(0x1824)=8; break;
    case JS_OTHER: REG(0x18a4)=8; break;
    case JOB_NEXT: REG(0x1860)=1; break;
    case JOB_MASK: REG(0x1008)=1; break;
    case WRONG_HEADER: device[0x9000/4]=0x10001; break;
    case WRONG_RESULT: device[0x9100/4]=0; break;
    case PEER_AFTER_JOB: REG(0x25c0)=0x540007; break;
    case POWER_DROP: REG(0x150)=0; break;
    default: break;
    }
}
static int rd(void *ctx,unsigned off,unsigned *v)
{
    assert(off<0x3000 && !(off&3));
    if (!step(ctx)) return 0;
    if (++sim.reads==sim.readAt) { *v=0xffffffff; sim.failed=1; return 1; }
    if (off==0x2428 && sim.asBusy) {
        if (--sim.asBusy==0) REG(0x2428)=0;
    }
    if (off==0x1000 && sim.jobBusy && !--sim.jobBusy) signalJob();
    if (off==0x20 && sim.cacheBusy && !--sim.cacheBusy)
        REG(0x20)=sim.mode==CACHE_WRONG ? 0x100 : 0x20000;
    *v=REG(off);
    return 1;
}
static int wr(void *ctx,unsigned off,unsigned val)
{
    unsigned expected;
    assert(off<0x3000 && !(off&3) && sim.syncs==1);
    if (!step(ctx)) return 0;
    ++sim.writes;
    if (sim.writes==1 && sim.startMode) {
        assert(off==0x2430 && val==0 && REG(off)==1);
        REG(off)=0; return 1;
    }
    assert(sim.issued<COUNT(trace) && trace[sim.issued][0]==off);
    expected=trace[sim.issued++][1];
    if (expected==BASE+0x1007) expected=sim.base+0x1007;
    assert(expected==val);
    switch(off) {
    case 0x2418:
        assert(!REG(0x2428));
        ++sim.commands; REG(0x2428)=1; sim.asBusy=3;
        if ((sim.mode==BLOCK_UPDATE && sim.commands==1) ||
            (sim.mode==BLOCK_LOCK && val==2) || (sim.mode==BLOCK_FLUSH && val==5) ||
            (sim.mode==BLOCK_DISABLE && sim.commands==4)) sim.asBusy=20000;
        if (sim.mode==REPLACE_PEER && sim.commands==1) REG(0x2470)=1;
        if (sim.mode==HIGH_HALF && sim.commands==1) REG(0x2404)=1;
        if (sim.mode==PEER_AFTER_FLUSH && val==5) REG(0x24c8)=7;
        if (sim.mode==STALE_ROOT && sim.commands==4) REG(0x2400)=sim.base+0x1007;
        break;
    case 0x1860:
        assert(sim.commands==1 && !sim.submitted && sim.issued==9);
        assert(REG(0x2400)==sim.base+0x1007 && REG(0x2408)==0x888d88 && !REG(0x2430));
        assert(REG(0x1840)==0x02000000 && REG(0x1850)==0x770077 && REG(0x1858)==0x83300);
        assert(!REG(0x1000) && !REG(0x20) && !REG(0x2000));
        ++sim.submitted;
        if (sim.mode!=COMMAND_DROPPED) {
            REG(0x1860)=1; REG(0x1824)=8; REG(0x34)=1;
            sim.jobBusy=(sim.mode==LOST_JOB || sim.mode==DEAD_CLK)?60000:3;
        }
        break;
    case 0x1004:
        assert(REG(0x1000)==1 && !REG(0x2000) && !REG(0x20));
        if (sim.mode!=BAD_ACK) REG(0x1000)=0;
        if (sim.mode==BAD_JOB_SNAPSHOT) REG(0x1010)=65536;
        if (sim.mode==STALE_CLEAN) REG(0x20)=0x20000;
        break;
    case 0x30:
        assert(!REG(0x20) && !REG(0x1000));
        if (sim.mode==JOB_REPEAT) REG(0x1000)=1;
        sim.cacheBusy=sim.mode==CACHE_TIMEOUT ? 3000:3;
        break;
    case 0x24:
        assert(REG(0x20)==0x20000);
        if (sim.mode!=CACHE_ACK_STICKY) REG(0x20)=0;
        break;
    default:
        REG(off)=val;
        if (sim.mode==HEAD_TORN && off==0x1858) REG(0x1844)=1;
        if (sim.mode==CONFIG_TORN && off==0x1858) REG(0x1858)^=1;
        break;
    }
    return 1;
}
static unsigned long long now(void *ctx)
{
    assert(ctx==&sim && !sim.failed);
    ++sim.polls;
    return sim.clock;
}
static void stall(void *ctx,unsigned us)
{
    assert(ctx==&sim && !sim.failed && us==10);
    if (sim.mode==ROLLBACK_CLK) --sim.clock;
    else if (sim.mode==LOST_CLK) sim.clock+=5000000;
    else if (sim.mode!=DEAD_CLK) sim.clock+=TICKS;
}
static int syncIo(void *ctx,int toGpu)
{
    if (!step(ctx)) return 0;
    ++sim.syncs;
    if (toGpu) {
        assert(sim.syncs==1 && !sim.writes);
        if (sim.base==BASE) assert(!memcmp(golden,cpu,sizeof(cpu)));
        memcpy(device,cpu,sizeof(cpu));
        memset(cpu,0xdb,sizeof(cpu));
        if (sim.mode==PEER_AFTER_SYNC) REG(0x2430)=2;
    } else {
        assert(sim.syncs==2 && sim.commands==4 && sim.issued==COUNT(trace));
        assert(!REG(0x2400) && !REG(0x2410) && !REG(0x2408) && REG(0x2430)==1);
        assert(sim.r.Inactive && sim.r.Ack && sim.r.Clean && sim.r.Flushed);
        if (sim.mode!=NO_COPYBACK) memcpy(cpu,device,sizeof(cpu));
        if (sim.mode==CACHE_STALE) cpu[0x9000/4]=0;
        if (sim.mode==LATE_ERROR) REG(0x2000)=1;
        if (sim.mode==SYNC_SPOILED) cpu[sim.corrupt]^=1;
    }
    return 1;
}
static const WvIo io={&sim,rd,wr,now,stall,syncIo};
static void run(int expect)
{
    int ok=WvRun(&io,&sim.r,cpu,sim.base);
    WvReport *r=&sim.r;
    if (ok!=expect) fprintf(stderr,"mode %u failAt %u readAt %u phase %u fault %u\n",sim.mode,sim.failAt,sim.readAt,r->Phase,r->Fault);
    assert(ok==expect && sim.submitted<=1 && r->Submitted==sim.submitted);
    if (ok) {
        assert(!r->Fault && r->Phase==10 && r->Submitted==1 && r->JobRaw==1);
        assert(!r->MmuRaw && !r->GpuRaw && r->JsStatus<=1 && !r->AsStatus && !r->AsFault);
        assert(r->Exception==1 && r->Value==0xc0ffee42 && r->Guards && r->Verified);
        assert(r->Ack && r->Inactive && !r->Quarantined && r->Attached && r->Clean && r->Flushed);
        assert(sim.syncs==2 && sim.issued==COUNT(trace) && r->Polls>=6);
        if (sim.base==BASE) assert(!memcmp(completed,cpu,sizeof(cpu)));
        ++accepted;
    } else {
        assert(r->Fault && !r->Verified && r->Phase!=10);
        if (sim.writes || sim.syncs) assert(r->Quarantined);
        if (r->Quarantined) ++held;
        ++rejected;
    }
    assert(!WvRun(&io,r,cpu,sim.base));
    ++cases;
}
static void load(const char *name,unsigned *p)
{
    FILE *f=fopen(name,"rb");
    assert(f && fread(p,1,sizeof(cpu),f)==sizeof(cpu));
    assert(fgetc(f)==EOF && fclose(f)==0);
}
int main(int argc,char **argv)
{
    unsigned i,j,n,nread;
    unsigned failpoints,layoutCases;
    const unsigned bad[]={0,0x1000,0x1008,0x100c,0x34,0x3c,0x20,0x28,0x2c,0x185c,0x1c,0x140,0x150,0x160,0xc0,0x2000,0x2008,0x200c};
    const unsigned as[]={0,4,8,12,16,20,0x1c,0x28,0x30,0x34};
    assert(argc==3); load(argv[1],golden); load(argv[2],completed);
    reset(GOOD); run(1); n=sim.steps; nread=sim.reads;
    reset(JS_ZERO); run(1);
    reset(GOOD); sim.base=0xffff5000u; run(1);
    reset(GOOD); sim.base=4096u; run(1);
    for (i=0;i<256;++i) {
        reset(GOOD); sim.startMode=i&1u;
        for (j=0;j<8;++j) REG(0x2430+64*j)=(i>>j)&1u;
        run(1);
    }
    for (i=1;i<=n;++i) {
        reset(GOOD); sim.failAt=i; run(0); assert(sim.failed && sim.steps==i);
    }
    for (i=1;i<=nread;++i) {
        reset(GOOD); sim.readAt=i; run(0); assert(sim.failed && sim.reads==i);
    }
    failpoints=n+nread;
    for (i=LOST_CLK;i<LAST;++i) {
        reset(i); run(0);
        if (i==DEAD_CLK || i==LOST_JOB || i==COMMAND_DROPPED)
            assert(sim.r.Fault==WV_TIMEOUT && sim.r.Phase==5);
    }
    for (i=0;i<COUNT(bad);++i) {
        reset(GOOD); REG(bad[i])^=1; run(0); assert(!sim.writes);
    }
    for (i=0;i<3;++i) for (j=0;j<2;++j) {
        reset(GOOD); REG(0x1800+128*i+(j?0x24:0x60))=1; run(0); assert(!sim.writes);
    }
    for (i=0;i<8;++i) for (j=0;j<COUNT(as);++j) {
        reset(GOOD); REG(0x2400+64*i+as[j])=2; run(0); assert(!sim.writes);
    }
    for (i=0;i<11;++i) for (j=0;j<2;++j) {
        reset(SYNC_SPOILED); sim.corrupt=i*1024+1023*j; run(0);
        assert(sim.r.Inactive && sim.r.Fault==WV_MISMATCH && !sim.r.Guards);
    }
    reset(GOOD); sim.base=0; run(0);
    reset(GOOD); sim.base=1; run(0);
    reset(GOOD); sim.base=0xffff6000u; run(0);
    reset(GOOD); assert(!WvRun(&io,&sim.r,cpu+1,BASE) && !sim.steps);
    reset(GOOD); assert(!WvRun(&io,&sim.r,cpu,0x101000000ull) && !sim.steps);
    assert(!WvPermitted(0x2400,0x01001007,0x101000000ull));
    assert(!WvPermitted(0x2400,0x01001007,0xffff6000ull));
    for (i=0;i<0x3000;++i) {
        assert(!WvPermitted(i,0xffffffffu,BASE));
        if (i%4u) assert(!WvReadable(i));
        for (j=0;j<COUNT(trace);++j) {
            unsigned k,allowed=0;
            for (k=0;k<COUNT(trace);++k)
                if (i==trace[k][0] && trace[j][1]==trace[k][1]) allowed=1;
            if (i==0x2430 && trace[j][1]==0) allowed=1;
            assert((unsigned)WvPermitted(i,trace[j][1],BASE)==allowed);
        }
    }
    layoutCases=cases;
    for (i=0;i<2;++i) {
        memcpy(cpu,i?completed:golden,sizeof(cpu));
        for (j=0;j<COUNT(cpu);++j) {
            cpu[j]^=1u<<(j%32);
            assert(!WvImage(cpu,BASE,(int)i));
            cpu[j]^=1u<<(j%32);
            ++layoutChecks;
        }
    }
    printf("{\"runs\":%u,\"successes\":%u,\"rejected\":%u,\"quarantined\":%u,"
        "\"trace_failure_injections\":%u,\"success_reads\":%u,\"success_writes\":%u,"
        "\"image_word_mutations\":%u,\"named_faults\":%u}\n",
        layoutCases,accepted,rejected,held,failpoints,nread,COUNT(trace),layoutChecks,LAST-LOST_CLK);
    return 0;
}
