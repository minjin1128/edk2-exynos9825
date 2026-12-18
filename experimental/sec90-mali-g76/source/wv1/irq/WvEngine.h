/* SPDX-License-Identifier: GPL-2.0-only
 * WV1, G76J / JM. Adapted from MaliG76Probe.c (exynos-woa b5696c14)
 * and Samsung N976N bv_r32p1 MMU/IRQ sequences. See NOTICE.
 * Private fixed input, no pointer supplied by the caller of the installer.
 * Offsets span the three 4 KiB windows in GPU, JOB, MMU order.
 */
#pragma once
#include "Wv.h"

#define WV_SHADERS 0x00770077u
#define WV_TEST_VALUE 0xc0ffee42u
#define WV_JOB_VA 0x02000000u
#define WV_MEMATTR 0x00888d88u
#define WV_JS_CFG 0x00083300u
#define WV_CLEAN_BIT 0x00020000u
#define WV_IMAGE_WORDS (11u*1024u)

enum WvReason {
    WV_OK, WV_INPUT, WV_LAYOUT, WV_SYNC, WV_STATE, WV_READ, WV_WRITE,
    WV_TIMEOUT, WV_CLOCK, WV_EVENT, WV_MISMATCH
};
typedef struct {
    const WvIo *io;
    WvReport *r;
    unsigned long long bus;
    unsigned modes;
} WvTxn;

static int WvReadable(unsigned off)
{
    if (off & 3u) return 0;
    if (off>=0x2400 && off<0x2600) {
        unsigned n=off&63u;
        return n<=0x14 || n==0x1c || n==0x28 || n==0x30 || n==0x34;
    }
    if (off>=0x1800 && off<0x1980 &&
        ((off&127u)==0x24 || (off&127u)==0x60)) return 1;
    switch(off) {
    case 0: case 0x10: case 0x14: case 0x18: case 0x1c: case 0xc0:
    case 0x20: case 0x28: case 0x2c: case 0x34: case 0x3c:
    case 0x140: case 0x150: case 0x160:
    case 0x200: case 0x210: case 0x220: case 0x240: case 0x250: case 0x260:
    case 0x1000: case 0x1008: case 0x100c: case 0x1010:
    case 0x1840: case 0x1844: case 0x1850: case 0x1854: case 0x1858: case 0x185c:
    case 0x2000: case 0x2008: case 0x200c:
        return 1;
    default: return 0;
    }
}

static int WvRange(unsigned long long bus)
{
    return bus && !(bus & 4095ull) && bus<=0x100000000ull-45056ull;
}

static int WvPermitted(unsigned off,unsigned value,unsigned long long bus)
{
    if (!WvRange(bus)) return 0;
    switch(off) {
    case 0x24: return value==WV_CLEAN_BIT;
    case 0x30: return value==8;
    case 0x1004: case 0x1860: return value==1;
    case 0x1840: return value==WV_JOB_VA;
    case 0x1844: case 0x1854: return value==0;
    case 0x1850: return value==WV_SHADERS;
    case 0x1858: return value==WV_JS_CFG;
    case 0x2400: return !value || value==((unsigned)bus+4096u+7u);
    case 0x2408: return !value || value==WV_MEMATTR;
    case 0x2410: return !value || value==31;
    case 0x2418: return value==1 || value==2 || value==5;
    case 0x2430: return value<=1;
    default: return 0;
    }
}

/* FIRSTJOB3 legacy.py. The even pages are unmapped guards. No VA
 * addresses any table. The only leaf is RW data with XN (bit 54). */
static void WvBuild(volatile unsigned *p,unsigned base)
{
    unsigned i,pg;
    for (pg=0;pg<11;++pg) {
        for (i=0;i<1024;++i)
            p[pg*1024+i]=(pg&1u) ? ((pg<9 && !(i&1u)) ? 2u:0u)
                                  : (0xa0u+pg)*0x01010101u;
    }
    for (i=0;i<4;++i) {
        unsigned slot=(unsigned)(((unsigned long long)WV_JOB_VA>>(39u-9u*i))&511u);
        unsigned index=(1u+2u*i)*1024u+2u*slot;
        p[index]=(base+(3u+2u*i)*4096u) | (i==3 ? 0x2c5u:3u);
        p[index+1]=(i==3 ? 1u<<22:0u);
    }
    p[9*1024+4]=0x10005u;
    p[9*1024+8]=WV_JOB_VA+256u;
    p[9*1024+10]=6;
    p[9*1024+12]=WV_TEST_VALUE;
}

/* Independent fixed byte positions. Read all 45,056 bytes, including
 * non-addressed padding and the high half of the 32-bit result slot. */
static int WvImage(const volatile unsigned *p,unsigned base,int done)
{
    unsigned i,diff=0;
    for (i=0;i<WV_IMAGE_WORDS;++i) {
        unsigned pg=i>>10,v;
        switch (i*4u) {
        case 0x1000: v=base+0x3003u; break;
        case 0x3000: v=base+0x5003u; break;
        case 0x5080: v=base+0x7003u; break;
        case 0x7000: v=base+0x92c5u; break;
        case 0x7004: v=0x00400000u; break;
        case 0x9000: v=done ? 1u:0u; break;
        case 0x9010: v=0x10005u; break;
        case 0x9020: v=0x02000100u; break;
        case 0x9028: v=6; break;
        case 0x9030: v=0xc0ffee42u; break;
        case 0x9100: v=done ? 0xc0ffee42u:0u; break;
        default:
            if (!(pg&1u)) v=0xa0a0a0a0u+pg*0x01010101u;
            else v=(pg!=9 && i%2u==0) ? 2u:0u;
            break;
        }
        diff|=p[i]^v;
    }
    return !diff;
}

static int WvFail(WvTxn *t,unsigned why)
{
    if (!t->r->Fault) t->r->Fault=why;
    return 0;
}

static int WvGet(WvTxn *t,unsigned off,unsigned *v)
{
    if (!WvReadable(off) || !t->io->read(t->io->ctx,off,v) || *v==0xffffffffu)
        return WvFail(t,WV_READ);
    return 1;
}

static int WvIs(WvTxn *t,unsigned off,unsigned expect)
{
    unsigned v;
    return (WvGet(t,off,&v) && v==expect) || WvFail(t,WV_STATE);
}

static int WvPut(WvTxn *t,unsigned off,unsigned value)
{
    return (WvPermitted(off,value,t->bus) && t->io->write(t->io->ctx,off,value))
        || WvFail(t,WV_WRITE);
}

static int WvSet(WvTxn *t,unsigned off,unsigned value)
{
    return WvPut(t,off,value) && WvIs(t,off,value);
}

/* Require an exact fresh RAW source. Never enable masks, synthesize a
 * bit, or ACK a peer's failure. Preserve the observed completion in r. */
static int WvEvents(WvTxn *t,unsigned job,unsigned gpu)
{
    unsigned j,g,m;
    if (!WvIs(t,0x28,0) || !WvIs(t,0x2c,0) || !WvIs(t,0x3c,0) ||
        !WvIs(t,0x1008,0) || !WvIs(t,0x100c,0) ||
        !WvIs(t,0x2008,0) || !WvIs(t,0x200c,0) ||
        !WvGet(t,0x2000,&m) || !WvGet(t,0x20,&g) || !WvGet(t,0x1000,&j)) return 0;
    if (m || g!=gpu || j!=job) {
        t->r->MmuRaw=m; t->r->GpuRaw=g; t->r->JobRaw=j;
        return WvFail(t,WV_EVENT);
    }
    return 1;
}

static int WvAs0(WvTxn *t,unsigned root,unsigned mode,unsigned lock)
{
    WvReport *r=t->r;
    return (WvGet(t,0x2428,&r->AsStatus) && !r->AsStatus &&
            WvGet(t,0x241c,&r->AsFault) && !r->AsFault &&
            WvIs(t,0x2400,root) && WvIs(t,0x2404,0) &&
            WvIs(t,0x2408,root ? WV_MEMATTR:0u) && WvIs(t,0x240c,0) &&
            WvIs(t,0x2410,lock) && WvIs(t,0x2414,0) &&
            WvIs(t,0x2430,mode) && WvIs(t,0x2434,0)) || WvFail(t,WV_STATE);
}

/* Accept empty legacy or explicit UNMAPPED. AS1..7 must keep their
 * initial mode. Initial AS0 mode is sampled again before the first write. */
static int WvBanks(WvTxn *t,int initial)
{
    unsigned i;
    for (i=0;i<8;++i) {
        unsigned a=0x2400u+i*64u,mode;
        if (!i && !initial) continue;
        if (!WvGet(t,a+0x30,&mode) || mode>1 || !WvIs(t,a+0x34,0) ||
            !WvIs(t,a,0) || !WvIs(t,a+4,0) || !WvIs(t,a+8,0) ||
            !WvIs(t,a+12,0) || !WvIs(t,a+16,0) || !WvIs(t,a+20,0) ||
            !WvIs(t,a+0x28,0) || !WvIs(t,a+0x1c,0)) return WvFail(t,WV_STATE);
        if (initial) t->modes |= mode<<i;
        else if (mode!=((t->modes>>i)&1u)) return WvFail(t,WV_STATE);
    }
    return 1;
}

static int WvIdle(WvTxn *t)
{
    unsigned i;
    WvReport *r=t->r;
    if (!WvIs(t,0,0x72110000) || !WvIs(t,0x140,WV_SHADERS) ||
        !WvIs(t,0x150,1) || !WvIs(t,0x160,1) || !WvIs(t,0x34,0)) return 0;
    for (i=0;i<3;++i) {
        if (!WvIs(t,0x200u+16u*i,0) || !WvIs(t,0x240u+16u*i,0) ||
            !WvIs(t,0x1860u+128u*i,0) || (i && !WvIs(t,0x1824u+128u*i,0))) return 0;
    }
    return (WvGet(t,0x1824,&r->JsStatus) && r->JsStatus<=r->Submitted)
        || WvFail(t,WV_STATE);
}

static int WvInTime(WvTxn *t,unsigned long long *last,unsigned long long start,unsigned budget)
{
    unsigned long long now=t->io->now(t->io->ctx);
    ++t->r->Polls;
    if (now<*last) return WvFail(t,WV_CLOCK);
    *last=now;
    return now-start<budget || WvFail(t,WV_TIMEOUT);
}

/* Samsung bv_r32p1 AS_STATUS_AS_ACTIVE. Commands have no readable
 * completion register. Bound both the clock and the iteration count. */
static int WvCommand(WvTxn *t,unsigned cmd)
{
    unsigned i;
    unsigned long long start,last;
    WvReport *r=t->r;
    if (!WvIdle(t) || !WvEvents(t,0,0) || !WvIs(t,0x241c,0) ||
        !WvIs(t,0x2428,0)) return 0;
    start=last=t->io->now(t->io->ctx);
    if (!WvPut(t,0x2418,cmd)) return 0;
    for (i=0;i<10000;++i) {
        if (!WvGet(t,0x2428,&r->AsStatus) || !WvInTime(t,&last,start,1000000)) return 0;
        if (!r->AsStatus)
            return WvGet(t,0x241c,&r->AsFault) && !r->AsFault && WvEvents(t,0,0)
                ? 1:WvFail(t,WV_STATE);
        if (r->AsStatus!=1) return WvFail(t,WV_STATE);
        t->io->stall(t->io->ctx,10);
    }
    return WvFail(t,WV_TIMEOUT);
}

/* Masked RAW polling. The binding performs its D0, power and clock
 * checks on every path, including the wait and the final retirement. */
static int WvWait(WvTxn *t,int job,unsigned long long start)
{
    unsigned i;
    unsigned long long last=start;
    WvReport *r=t->r;
    for (i=0;i<(job ? 50000u:2000u);++i) {
        unsigned j,g;
        if (!WvGet(t,0x1000,&j) || !WvGet(t,0x2000,&r->MmuRaw) ||
            !WvGet(t,0x20,&g) || !WvInTime(t,&last,start,job ? 5000000u:200000u)) return 0;
        if (j || g || r->MmuRaw) {
            if (job) r->JobRaw=j;
            if (!WvGet(t,0x1824,&r->JsStatus) || !WvGet(t,0x241c,&r->AsFault) ||
                !WvGet(t,0x2428,&r->AsStatus)) return 0;
            if (j!=(job ? 1u:0u) || g!=(job ? 0u:WV_CLEAN_BIT) ||
                r->MmuRaw || r->AsFault || r->AsStatus) {
                r->GpuRaw=g; r->JobRaw=j;
                return WvFail(t,WV_EVENT);
            }
            return 1;
        }
        t->io->stall(t->io->ctx,10);
    }
    return WvFail(t,WV_TIMEOUT);
}

static int WvRun(const WvIo *io,WvReport *r,volatile unsigned *words,unsigned long long bus)
{
    WvTxn tx={io,r,bus,0};
    WvTxn *t=&tx;
    unsigned root=(unsigned)bus+4096u+7u;
    unsigned long long start;
    if (!r || r->Phase || r->Fault || r->Submitted || r->Quarantined || r->Verified) return 0;
    r->Phase=1;
    if (!io || !io->read || !io->write || !io->now || !io->stall || !io->sync ||
        !words || ((unsigned long long)words&4095ull) || !WvRange(bus)) return WvFail(t,WV_INPUT);
    WvBuild(words,(unsigned)bus);
    if (!WvImage(words,(unsigned)bus,0)) {
        r->Quarantined=1;
        return WvFail(t,WV_LAYOUT);
    }
    r->Phase=2;
    if (!WvIs(t,0x10,0x301) || !WvIs(t,0x14,0x2830) ||
        !WvIs(t,0x18,0xff) || !WvIs(t,0x1c,7) || !WvIs(t,0xc0,0x20e) ||
        !WvBanks(t,1) || !WvIs(t,0x185c,0) || !WvIdle(t) || !WvEvents(t,0,0)) return 0;

    /* Retain on any interruption from publication through handback.
     * No CPU dereference after sync(toGPU) until sync(toCPU) succeeds. */
    r->Quarantined=1;
    if (!io->sync(io->ctx,1)) return WvFail(t,WV_SYNC);
    r->Phase=3;
    if (!WvAs0(t,0,t->modes&1u,0) || !WvIdle(t) || !WvEvents(t,0,0) ||
        ((t->modes&1u) && !WvSet(t,0x2430,0)) ||
        !WvSet(t,0x2408,WV_MEMATTR) || !WvSet(t,0x2400,root) ||
        !WvAs0(t,root,0,0) || !WvCommand(t,1) || !WvAs0(t,root,0,0)) return 0;
    r->Attached=1;

    /* Set and verify only the inactive NEXT bank. No command/IRQ writes
     * occur until all three slots and all eight AS have been rechecked. */
    r->Phase=4;
    if (!WvIdle(t) || !WvEvents(t,0,0) || !WvIs(t,0x185c,0) ||
        !WvSet(t,0x1840,WV_JOB_VA) || !WvSet(t,0x1844,0) ||
        !WvSet(t,0x1850,WV_SHADERS) || !WvSet(t,0x1854,0) ||
        !WvSet(t,0x1858,WV_JS_CFG) ||
        !WvBanks(t,0) || !WvAs0(t,root,0,0) || !WvIdle(t) ||
        !WvIs(t,0x1840,WV_JOB_VA) || !WvIs(t,0x1844,0) ||
        !WvIs(t,0x1850,WV_SHADERS) || !WvIs(t,0x1854,0) ||
        !WvIs(t,0x1858,WV_JS_CFG) || !WvIs(t,0x185c,0) ||
        !WvEvents(t,0,0) || !WvIs(t,0x1860,0)) return 0;
    r->Phase=5;
    start=io->now(io->ctx);
    if (!WvPut(t,0x1860,1)) return 0;
    r->Submitted=1;
    if (!WvWait(t,1,start)) return 0;

    r->Phase=6;
    if (!WvBanks(t,0) || !WvAs0(t,root,0,0) || !WvIdle(t) ||
        !WvEvents(t,1,0) || !WvPut(t,0x1004,1) ||
        !WvIs(t,0x1010,0) || !WvIdle(t) || !WvEvents(t,0,0)) return 0;
    r->Ack=1;
    r->Phase=7;
    start=io->now(io->ctx);
    if (!WvPut(t,0x30,8) || !WvWait(t,0,start) || !WvIdle(t) ||
        !WvEvents(t,0,WV_CLEAN_BIT) || !WvIs(t,0x20,WV_CLEAN_BIT) ||
        !WvPut(t,0x24,WV_CLEAN_BIT) || !WvEvents(t,0,0)) return 0;
    r->Clean=1;

    /* LOCKADDR=31 covers the low 4 GiB (all test VAs). FLUSH_MEM
     * completes accesses, flushes L1/L2 and flushes the locked region.
     * Require both commands and bounded idle after each. */
    r->Phase=8;
    if (!WvAs0(t,root,0,0) || !WvSet(t,0x2410,31) || !WvCommand(t,2) ||
        !WvAs0(t,root,0,31) || !WvCommand(t,5) || !WvAs0(t,root,0,31)) return 0;
    r->Flushed=1;
    r->Phase=9;
    if (!WvIdle(t) || !WvEvents(t,0,0) || !WvSet(t,0x2430,1) ||
        !WvSet(t,0x2400,0) || !WvSet(t,0x2408,0) || !WvSet(t,0x2410,0) ||
        !WvAs0(t,0,1,0) || !WvCommand(t,1) ||
        !WvBanks(t,0) || !WvAs0(t,0,1,0) || !WvIdle(t) || !WvEvents(t,0,0)) return 0;
    r->Inactive=1;
    if (!io->sync(io->ctx,0)) return WvFail(t,WV_SYNC);
    r->Exception=words[0x9000/4];
    r->Value=words[0x9100/4];
    if (!WvImage(words,(unsigned)bus,1) || r->Exception!=1 || r->Value!=WV_TEST_VALUE)
        return WvFail(t,WV_MISMATCH);
    r->Guards=1;
    if (!WvAs0(t,0,1,0) || !WvIdle(t) || !WvEvents(t,0,0)) return 0;
    r->Quarantined=0;
    r->Verified=1;
    r->Phase=10;
    return 1;
}
