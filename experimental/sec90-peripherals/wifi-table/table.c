// SPDX-License-Identifier: MIT
// Compile the staged WDK TableIntact body and the exact staged table verifier.
#include <assert.h>
#include <pthread.h>
#include <time.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "PrivateTable.h"
typedef uint64_t ULONG64;
typedef uintptr_t ULONG_PTR;
typedef uint32_t ULONG;
typedef int32_t LONG;
typedef unsigned char BOOLEAN;
#define PLAN_BYTES sizeof(struct MSG1_TABLE_IMAGE)
#define FALSE 0
#define PAGE_SIZE 4096
#define C_ASSERT(x) _Static_assert(x,#x)
#define DECLSPEC_ALIGN(n) _Alignas(n)
enum {TxPayloadPages=547};
typedef struct {
    struct MSG1_TABLE_LEASE Lease;
    struct {struct MSG1_PAGE_MAP Pages[TxPayloadPages];} Plan;
} RING1_OFFLINE_DOMAIN;
typedef struct {struct {RING1_OFFLINE_DOMAIN *Domain;} R; unsigned char *Payload;} CTRL_TRANSPORT;
static struct { unsigned GuardsChecked; } gN976nCtrl1;
static struct { unsigned token,run_low,run_high; } P425R={7,1,3};
static _Thread_local unsigned alloc_fail,allocations,frees,copies,measure=1,pulse,pulse_bad,pulse_oom,rewind_at,clock_calls;
static _Thread_local ULONG64 now;
static int P425Mine(void){return measure;}
static ULONG64 P425Now(void){now+=50; ++clock_calls;return clock_calls==rewind_at ? now-100:now;}
static unsigned P425Us(ULONG64 t){return (unsigned)(t/10u);}
static void P425Table(ULONG64 start,int ok,int alloc){
    assert(now>=start); ++pulse; if(!ok) ++pulse_bad; if(!alloc) ++pulse_oom;
}
static void *pool(size_t n){assert(n==PLAN_BYTES);++allocations;return alloc_fail?NULL:malloc(n);}
#define ExAllocatePool2(f,n,t) pool(n)
#define ExFreePoolWithTag(p,t) do { ++frees; free(p); } while(0)
#define RtlSecureZeroMemory(p,n) memset(p,0,n)
#define InterlockedIncrement(p) __atomic_add_fetch(p,1,__ATOMIC_SEQ_CST)
#define InterlockedCompareExchange(p,d,c) __sync_val_compare_and_swap(p,c,d)
#define InterlockedExchange(p,d) ((void)__atomic_exchange_n(p,d,__ATOMIC_SEQ_CST))
static _Thread_local unsigned char *source;
static _Thread_local int pause_after_copy;
static pthread_mutex_t mutex=PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t changed=PTHREAD_COND_INITIALIZER;
static int copied,resume_owner;
static void wait_for(int *flag){
    struct timespec deadline;
    assert(clock_gettime(CLOCK_REALTIME,&deadline)==0);
    deadline.tv_sec+=5;
    while(!*flag)assert(pthread_cond_timedwait(&changed,&mutex,&deadline)==0);
}
static void capture(volatile ULONG64 *a,ULONG64 *p,ULONG count){
    assert((volatile void *)a==source && count==35328 && !((uintptr_t)p&7));
    ++copies;
    // Copy one 64-bit sample at a time without aliasing C struct fields.
    for(ULONG i=0;i<count;i++)memcpy(&p[i],source+8*i,8);
    if(pause_after_copy){
        assert(!pthread_mutex_lock(&mutex));
        copied=1;
        assert(!pthread_cond_signal(&changed));
        wait_for(&resume_owner);
        assert(!pthread_mutex_unlock(&mutex));
    }
}
#define READ_REGISTER_BUFFER_ULONG64 capture
#include "issued.inc"

static void zeroed(void) {
    assert(Table426Busy==0);
    for(unsigned i=0;i<sizeof(Table426Slot.pairs)/8;i++)assert(!Table426Slot.pairs[i]);
}
struct owner_args { CTRL_TRANSPORT *t; unsigned char *ram; int expect; };
static void *hold_slot(void *arg){
    struct owner_args *o=arg;
    source=o->ram;
    pause_after_copy=1;
    measure=0;
    assert(TableIntact(o->t)==o->expect);
    assert(copies==1 && !allocations && !frees);
    return NULL;
}
// Hold the owner between readback and verification while another caller
// completes a different lease image through the private fallback allocation.
static void overlapping(CTRL_TRANSPORT *t,int owner_valid){
    unsigned char *other=aligned_alloc(4096,PLAN_BYTES);
    assert(other);
    memcpy(other,source,PLAN_BYTES);
    struct MSG1_TABLE_IMAGE *bad=(void *)(owner_valid?source:other);
    bad->L2[4][1023]^=1;
    CTRL_TRANSPORT owner=*t;
    owner.Payload=other+PLAN_BYTES;
    struct owner_args args={&owner,other,owner_valid};
    unsigned a=allocations,f=frees,good=gN976nCtrl1.GuardsChecked;
    pthread_t worker;
    copied=resume_owner=0;
    assert(!pthread_create(&worker,NULL,hold_slot,&args));
    assert(!pthread_mutex_lock(&mutex));
    wait_for(&copied);
    assert(!pthread_mutex_unlock(&mutex));
    assert(Table426Busy==1 && !memcmp(&Table426Slot,other,PLAN_BYTES));
    assert(TableIntact(t)==!owner_valid);
    assert(Table426Busy==1 && !memcmp(&Table426Slot,other,PLAN_BYTES));
    assert(allocations==a+1 && frees==f+1);
    assert(!pthread_mutex_lock(&mutex));
    resume_owner=1;
    assert(!pthread_cond_signal(&changed));
    assert(!pthread_mutex_unlock(&mutex));
    assert(!pthread_join(worker,NULL));
    assert(gN976nCtrl1.GuardsChecked==good+1);
    zeroed();
    bad->L2[4][1023]^=1;
    free(other);
}
int main(void){
    RING1_OFFLINE_DOMAIN dom={.Lease={0x80000000u,0x80040000u,0x80045000u,547,0x01000000u,1077,0}};
    struct MSG1_PAGE_MAP *pages=dom.Plan.Pages;
    for(unsigned i=0;i<547;i++)
        pages[i]=(struct MSG1_PAGE_MAP){0x01000000u+(i<530?2*i:i+530)*4096u,i,Msg1DmaReadWrite};
    source=aligned_alloc(4096,PLAN_BYTES+4096);
    assert(source);
    struct MSG1_TABLE_IMAGE *im=(void *)source;
    assert(Msg1BuildPrivateTable(&dom.Lease,pages,547,im));
    CTRL_TRANSPORT t={{&dom},source+PLAN_BYTES};
    for(int i=0;i<32;i++){assert(TableIntact(&t));zeroed();}
    assert(!allocations && !frees && copies==32);
    const unsigned roots[]={0,1,15,16,17,18,19,20,21,65534,65535};
    for(unsigned i=0;i<sizeof(roots)/sizeof(*roots);i++){
        im->L1[roots[i]]^=1u;
        assert(!TableIntact(&t));zeroed();
        im->L1[roots[i]]^=1u;
    }
    const unsigned indices[]={0,1,254,255,256,257,1022,1023};
    for(unsigned j=0;j<5;j++)for(unsigned i=0;i<sizeof(indices)/sizeof(*indices);i++){
        im->L2[j][indices[i]]^=0x80000000u;
        assert(!TableIntact(&t));zeroed();
        im->L2[j][indices[i]]^=0x80000000u;
    }
    pages[546].PayloadPage=0; assert(!TableIntact(&t)); pages[546].PayloadPage=546;
    // Another caller owns the slot. Never inspect, release or overwrite it.
    Table426Busy=1;
    memset(&Table426Slot,0xab,PLAN_BYTES);
    assert(TableIntact(&t));
    im->L2[4][1023]^=1;assert(!TableIntact(&t));im->L2[4][1023]^=1;
    unsigned before=copies;
    alloc_fail=1;assert(!TableIntact(&t));alloc_fail=0;
    assert(copies==before && Table426Busy==1 && allocations==3 && frees==2 && pulse_oom==1);
    for(unsigned i=0;i<PLAN_BYTES;i++)assert(((unsigned char *)&Table426Slot)[i]==0xab);
    Table426Busy=0;
    t.Payload++;assert(!TableIntact(&t));t.Payload--;zeroed();
    assert(copies==before);assert(TableIntact(&t));zeroed();
    TABLE426_STATS *s=&gN976nTable426;
    assert(s->passed==34 && s->allocFail==1 && s->mismatch==53 && s->badAlignment==1);
    assert(s->calls==89 && s->fallback==3 && s->borrowed==86 && s->sequence==178);
    assert(s->passed==gN976nCtrl1.GuardsChecked && pulse==89 && pulse_bad==55);
    assert(s->words==35328 && s->width==8 && s->runLo==1 && s->runHi==3 && s->token==7);
    for(int i=0;i<4;i++)assert(s->ticks[i]==89*50 && s->maxUs[i]==5);
    measure=0;assert(TableIntact(&t));assert(s->calls==89);
    measure=1;rewind_at=clock_calls+3;assert(TableIntact(&t));zeroed();
    assert(s->clockError==1 && s->calls==90 && s->sequence==180);
    measure=0;
    overlapping(&t,1);
    overlapping(&t,0);
    assert(s->calls==90 && s->sequence==180);
    free(source);
    puts("PASS 95 calls, two pthread overlaps with opposite valid images, 32 consecutive full reads, 11 L1 and 40 L2 mutations, alias, busy fallback, OOM, unaligned, ownership, clock");
}
