/* SPDX-License-Identifier: MIT */
#include "Pin.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

typedef struct {
    uint32_t regs[6], vals[24];
    PinRegister reg[24];
    unsigned writes;
    bool heldLow,dropMask;
} Fake;
typedef struct { PinState s; Fake f; PinIo io; } Trial;
static uint32_t read_word(void *ctx,PinRegister reg)
{
    Fake *f=ctx; assert(reg<6);return f->regs[reg];
}
static void write_word(void *ctx,PinRegister reg,uint32_t value)
{
    Fake *f=ctx; assert(f->writes<24); f->reg[f->writes]=reg; f->vals[f->writes++]=value;
    switch(reg) {
    case PinPending:
        assert(value==1);
        f->regs[reg]&=~value;
        if (f->heldLow) f->regs[reg]|=1;
        break;
    case PinMask:
        assert((value & ~1u)==(f->regs[reg] & ~1u));
        if (!f->dropMask) f->regs[reg]=value;
        break;
    default: assert(0);
    }
}
static void setup(Trial *t)
{
    memset(t,0,sizeof(*t));
    t->f.regs[PinCon]=0xcafef00f; t->f.regs[PinData]=0x81;
    t->f.regs[PinPull]=0x12340000; t->f.regs[PinTrigger]=0x33333330;
    t->f.regs[PinMask]=0x55; t->f.regs[PinPending]=0xf3;
    t->io=(PinIo){&t->f,read_word,write_word};
}
static void start(Trial *t)
{assert(PinStart(&t->s,&t->io,false));assert(t->s.generation==1 && !t->f.writes);}
static void activate(Trial *t)
{
    start(t);
    assert(PinConnect(&t->s,&t->io,true));
    assert(!t->f.writes);
    assert(PinSetGate(&t->s,&t->io,1,true,false));
    assert(t->f.writes==2 && t->f.reg[0]==PinPending && t->f.reg[1]==PinMask);
}
static void mask_ack_ownership(void)
{
    Trial t;setup(&t);t.f.heldLow=true;activate(&t);
    bool e,p; PinSnapshot snap;
    assert(PinReadState(&t.s,&t.io,1,&snap) && snap.mask==0x54);
    assert(PinReadInterrupt(&t.s,&t.io,&e,&p) && e && p);
    assert(PinClxMask(&t.s,&t.io,true) && t.f.regs[PinMask]==0x55);
    assert(PinReadInterrupt(&t.s,&t.io,&e,&p) && !e && !p);
    assert(PinClear(&t.s,&t.io) && t.f.regs[PinPending]==0xf3);
    t.f.heldLow=false;
    assert(PinClxMask(&t.s,&t.io,false));
    assert(t.f.regs[PinPending]==0xf2 && t.f.regs[PinMask]==0x54);
    assert(PinReadInterrupt(&t.s,&t.io,&e,&p) && e && !p);
    unsigned before=t.f.writes;
    assert(PinSetGate(&t.s,&t.io,1,false,true));
    assert(t.f.writes==before+1 && t.f.reg[before]==PinMask && t.s.fault);
    assert(PinClear(&t.s,&t.io) && !PinSetGate(&t.s,&t.io,1,true,false));
    assert(PinClxMask(&t.s,&t.io,false) && !PinReadState(&t.s,&t.io,1,&snap));
    assert(PinStop(&t.s,&t.io) && !PinStart(&t.s,&t.io,true));
    assert(t.f.writes==before+1);
}
static void power_and_generation(void)
{
    Trial t;setup(&t);activate(&t);
    assert(PinStop(&t.s,&t.io));PinSnapshot snap;
    assert(!PinReadState(&t.s,&t.io,0,&snap));
    assert(PinStart(&t.s,&t.io,true) && t.s.generation==2 && t.s.connected);
    unsigned n=t.f.writes;
    assert(!PinSetGate(&t.s,&t.io,1,true,false));
    assert(!PinSetGate(&t.s,&t.io,0,false,true) && !t.s.fault);
    assert(PinReadState(&t.s,&t.io,0,&snap) && snap.mask==0x55);
    assert(PinSetGate(&t.s,&t.io,2,true,false));
    assert(t.f.writes==n+2);
    assert(PinSetGate(&t.s,&t.io,2,false,false));
    assert(PinConnect(&t.s,&t.io,false));
    assert(PinSetGate(&t.s,&t.io,2,true,false));
    assert(t.f.regs[PinMask]==0x55);
    assert(PinConnect(&t.s,&t.io,true) && t.f.regs[PinMask]==0x54);
}
static void denial_and_faults(void)
{
    Trial t;
    assert(PinOwned(0,0) && !PinOwned(0,1) && !PinOwned(1,0));
    assert(PinOwnedMask(0,1) && !PinOwnedMask(0,3) && !PinOwnedMask(1,1) && !PinOwnedMask(0,0));
    for (unsigned i=0;i<6;i++) {
        setup(&t);
        t.f.regs[i]=UINT32_MAX;
        if (i==PinPending) continue;
        assert(!PinStart(&t.s,&t.io,false) && t.f.writes==0);
    }
    setup(&t);t.f.regs[PinCon]&=~15u;assert(!PinStart(&t.s,&t.io,false));
    setup(&t);t.f.regs[PinTrigger]|=1u;assert(!PinStart(&t.s,&t.io,false));
    setup(&t);t.f.regs[PinMask]&=~1u;assert(!PinStart(&t.s,&t.io,false));
    for (unsigned pull=1;pull<16;++pull) {
        setup(&t);t.f.regs[PinPull]|=pull;
        assert(!PinStart(&t.s,&t.io,false) && !t.f.writes);
        setup(&t);start(&t);assert(PinConnect(&t.s,&t.io,true));
        t.f.regs[PinPull]|=pull;
        assert(!PinSetGate(&t.s,&t.io,1,true,false) && t.s.fault && !t.f.writes);
    }
    setup(&t);t.s.generation=UINT64_MAX;assert(!PinStart(&t.s,&t.io,false));
    setup(&t);start(&t);t.f.dropMask=true;
    assert(PinConnect(&t.s,&t.io,true));
    assert(!PinSetGate(&t.s,&t.io,1,true,false) && t.s.fault);
    setup(&t);activate(&t);t.f.regs[PinPending]=UINT32_MAX;
    bool enabled,pending;assert(!PinReadInterrupt(&t.s,&t.io,&enabled,&pending));
    assert(t.s.fault && t.f.regs[PinMask]==0x55);
    setup(&t);start(&t);t.f.regs[PinMask]=0x54;
    PinSnapshot ss;assert(!PinReadState(&t.s,&t.io,1,&ss));
    assert(t.s.fault && t.f.regs[PinMask]==0x55);
}
static void late_clear(void)
{
    Trial t;
    setup(&t); activate(&t);
    assert(PinClxMask(&t.s,&t.io,true));
    assert(PinSetGate(&t.s,&t.io,1,false,true));
    t.f.heldLow=true;
    t.f.regs[PinPending]=0xb5;
    unsigned n=t.f.writes;
    assert(PinClear(&t.s,&t.io));
    assert(t.f.writes==n+1 && t.f.reg[n]==PinPending && t.f.vals[n]==1);
    assert(t.f.regs[PinPending]==0xb5);
    assert(PinClxMask(&t.s,&t.io,false));
    assert(t.f.writes==n+1 && t.f.regs[PinMask]==0x55 && t.s.fault && !t.s.consumerArmed);
    t.f.regs[PinPending]=0xb4;
    assert(PinClear(&t.s,&t.io) && t.f.writes==n+1);
    t.f.regs[PinPending]=UINT32_MAX;
    assert(!PinClear(&t.s,&t.io) && t.f.writes==n+1);
    t.f.regs[PinPending]=0xb5;
    t.f.regs[PinMask]&=~1u;
    assert(!PinClear(&t.s,&t.io) && t.f.reg[n+1]==PinMask);
    assert(t.f.regs[PinPending]==0xb5);
    t.f.regs[PinCon]=0;
    assert(!PinClear(&t.s,&t.io) && t.f.writes==n+2);
    assert(PinConnect(&t.s,&t.io,false));
    assert(!PinClear(&t.s,NULL) && !PinClxMask(&t.s,NULL,false));
    assert(PinStop(&t.s,&t.io) && !PinClear(&t.s,NULL));
    setup(&t);activate(&t);
    assert(PinSetGate(&t.s,&t.io,1,false,false));
    assert(PinClear(&t.s,&t.io) && PinClxMask(&t.s,&t.io,false));
    assert(t.f.regs[PinMask]==0x55 && !t.s.fault);
    assert(PinSetGate(&t.s,&t.io,1,true,false) && t.f.regs[PinMask]==0x54);
}

int main(void)
{
    late_clear(); mask_ack_ownership();power_and_generation();denial_and_faults();
    puts("PASS single pin, level relatch, sibling preservation, ACK order, active pull=0, all other pulls refused, dual gates, fault, power/generation and refusal cases");
}
