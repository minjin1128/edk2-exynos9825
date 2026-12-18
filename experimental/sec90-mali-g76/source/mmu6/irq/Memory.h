/* SPDX-License-Identifier: GPL-2.0-only
 * N976N MMU6. CPU-only preparation for Samsung bv_r32p1 AArch64 4K.
 * After JOB retirement and teardown of all six mappings, never publish a root,
 * program a device address, issue a transfer, or treat CPU readback as a
 * DMA completion. No addresses or raw descriptors leave this routine.
 */
#pragma once

#define G76_PAGES 11u
#define G76_BYTES (G76_PAGES * G76_PAGE)
#define G76_MASK ((1u << G76_PAGES) - 1u)
#define G76_QWORDS (G76_PAGE / 8u)
#define G76_TEST_VA ((1ull << 39) | (2ull << 30) | (3ull << 21) | (4ull << 12))
enum {
    MP_NOT_RUN, MP_CAPS, MP_ADAPTER, MP_ALLOC, MP_RANGE, MP_MAPPING,
    MP_CHANGED, MP_MISMATCH, MP_WIPE, MP_VERIFIED
};
typedef char G76PageSize[(PAGE_SIZE == G76_PAGE) ? 1 : -1];

static G76Address Mark(unsigned page, unsigned index)
{
    return (page==9u ? 0x3c9467df8790120aull : 0x62797061a19fb629ull)
        ^ ((G76Address)page << 32) ^ index;
}

/* Only the WDF logical address enters this construction. MmGetPhysicalAddress
 * is used independently to reject translated or discontiguous CPU pages. */
static void BuildPages(volatile G76Address *p, G76Address bus)
{
    unsigned i,j;
    for(i=0;i<G76_PAGES;++i)
        for(j=0;j<G76_QWORDS;++j)
            p[i*G76_QWORDS+j]=((i & 1u) && i<9u) ? 2ull : Mark(i,j);
    for(i=0;i<4;++i) {
        unsigned table=7u-2u*i;
        unsigned slot=(unsigned)((G76_TEST_VA >> (12u+9u*i)) & 511u);
        G76Address flags=3u | (1u<<10);
        if(!i) flags |= (3u<<6) | (5u<<2) | (1ull<<54);
        p[table*G76_QWORDS+slot]=(bus+(table+2u)*G76_PAGE) | flags;
    }
    KeMemoryBarrier();
}

/* Compare against independently specified slots and exact attributes.
 * No pointer is ever dereferenced from a descriptor. */
static unsigned CheckPages(volatile G76Address *p, G76Address bus, int cleared)
{
    unsigned i,j,mask=0;
    for(i=0;i<G76_PAGES;++i) {
        unsigned good=1;
        for(j=0;j<G76_QWORDS;++j) {
            G76Address expected=0;
            if (!cleared) {
                if (i==1u || i==3u || i==5u || i==7u) {
                    expected=(j==(i+1u)/2u)
                        ? (bus+(i+2u)*4096ull) | (i==7u ? 0x00400000000004d7ull : 0x403ull)
                        : 2ull;
                } else expected=Mark(i,j);
            }
            if (p[i*G76_QWORDS+j]!=expected) good=0;
        }
        if(good) mask|=1u<<i;
    }
    return mask;
}

/* CPU-only bounded walk. Follow a descriptor only after checking the full
 * address and attributes against the next page in our private buffer. */
static void WalkPages(G76Report *s,volatile G76Address *p,G76Address bus)
{
    unsigned page=1, level, slot=0;
    s->Walk.Built=1;
    for(level=0;level<4;++level) {
        G76Address entry,flags=level==3 ? 0x00400000000004d7ull : 0x403ull;
        slot=(unsigned)((G76_TEST_VA>>(39u-9u*level))&511u);
        entry=p[page*G76_QWORDS+slot];
        if(entry!=((bus+(3u+level*2u)*G76_PAGE)|flags)) {
            s->Walk.Mismatch=1u<<level;
            return;
        }
        s->Walk.Levels|=1u<<level;
        if(level==3) {
            if(slot && p[page*G76_QWORDS+slot-1]==2) s->Walk.Boundary|=1;
            if(slot+1<G76_QWORDS && p[page*G76_QWORDS+slot+1]==2) s->Walk.Boundary|=2;
        }
        page=(unsigned)(((entry&0xfffff000ull)-bus)/G76_PAGE);
    }
    s->Walk.Leaf=page==9 && p[page*G76_QWORDS]==Mark(9,0) &&
        p[page*G76_QWORDS+511]==Mark(9,511);
    if(!s->Walk.Leaf) s->Walk.Mismatch|=16;
    if(s->Walk.Boundary!=3) s->Walk.Mismatch|=32;
    s->Walk.Verified=!s->Walk.Mismatch;
}

static void ObservePages(G76Report *s, PUCHAR va, G76Address bus, int post)
{
    unsigned i;
    for(i=0;i<G76_PAGES;++i) {
        G76Address cpu=(G76Address)MmGetPhysicalAddress(va+i*G76_PAGE).QuadPart;
        if(cpu==bus+i*G76_PAGE) {
            if(post) s->Memory.PostMask |= 1u<<i;
            else s->Memory.IdentityMask |= 1u<<i;
        }
        if(!post && cpu && cpu<=0xfffff000ull && !(cpu & (G76_PAGE-1u)))
            s->Memory.LowMask |= 1u<<i;
    }
}

/* Local CPU model, never a window or an address for DMA. Model a
 * non-sharing WB + read-allocate PTW policy, not an observed fabric mode.
 * Byte 5 is the R32P1 JM AArch64 non-cacheable leaf attribute. */
typedef struct { G76Address Config, Root, Attr; } G76Shadow;
#define G76_MODEL_OFF  0x42000001ull
#define G76_MODEL_MAP  0x42000006ull
#define G76_MODEL_ATTR 0x4c8d888d8f88ull

static int ModelReady(const G76Report *s)
{
    const G76Plan *q=&s->Plan;
    const G76Inventory *a=&s->AfterJobAs;
    unsigned i,mask=0;
    if(q->AsMatched!=1 || q->JobQuiet!=1 || q->Blocked!=G76_AS_BLOCKED ||
       q->OwnerProof || q->UnmappedWrites || q->UnmappedVerified || q->RootWrites ||
       q->RootVerified || q->Restored || q->AsError || q->AsDetail ||
       q->CpuPlan || q->CpuAttach || q->CpuWalk || q->CpuDetach || q->CpuRestore || q->GuardVerified ||
       a->Empty!=255 || a->Valid!=255 || a->Table || a->Lock || a->Attr || a->CfgExtra ||
       a->Unstable || s->AfterJobMmu.Valid!=511 || s->AfterJobMmu.Raw ||
       s->AfterJobMmu.Mask || s->AfterJobMmu.Pending) return 0;
    for(i=0;i<8;++i) {
        unsigned mode=(a->Modes>>(4*i))&15u;
        if(mode>1 || s->AfterJobMmu.Status[i] || s->AfterJobMmu.Fault[i]) return 0;
        mask|=mode<<i;
    }
    return q->UnmappedMask==mask && q->LegacyMask==(255u^mask) &&
        q->SlotBit==(mask ? mask & (0u-mask) : 1u);
}

/* Resolve only the one bounded page, never cast a descriptor to a pointer.
 * All neighbours are checked independently at each translation level. */
static int ModelWalk(const volatile G76Shadow *bank,volatile G76Address *p,G76Address bus)
{
    unsigned l,i;
    G76Address root=bank->Root;
    if(bank->Config!=G76_MODEL_MAP || bank->Attr!=G76_MODEL_ATTR ||
       root!=bus+G76_PAGE) return 0;
    for(l=0;l<4;++l) {
        unsigned page=(unsigned)((root-bus)/G76_PAGE);
        unsigned slot=l+1;
        G76Address desc;
        if(page!=1+2*l) return 0;
        i=page*G76_QWORDS+slot;
        if(p[i-1]!=2 || p[i+1]!=2) return 0;
        desc=p[i];
        if(desc!=((bus+(page+2u)*G76_PAGE)|(l==3?0x00400000000004d7ull:0x403ull)))
            return 0;
        root=desc&0xfffff000ull;
    }
    if(root!=bus+9*G76_PAGE) return 0;
    for(i=0;i<G76_QWORDS;++i) if(p[9*G76_QWORDS+i]!=Mark(9,i)) return 0;
    return 1;
}

static int ModelBank(const volatile G76Shadow *b,unsigned modes,unsigned selected,
                     G76Address cfg,G76Address root,G76Address attr)
{
    unsigned i;
    for(i=0;i<8;++i) {
        if(i==selected) {
            if(b[i].Config!=cfg || b[i].Root!=root || b[i].Attr!=attr) return 0;
        } else if(b[i].Config!=((modes>>(4*i))&15u) || b[i].Root || b[i].Attr) return 0;
    }
    return 1;
}

static int Rehearse(G76Report *s,volatile G76Address *words,G76Address bus)
{
    volatile G76Shadow bank[8];
    G76Plan *q=&s->Plan;
    unsigned modes=s->AfterJobAs.Modes,i,k=8;
    G76Address old;
    if(!ModelReady(s) || !bus || (bus&4095) || bus>0x100000000ull-G76_BYTES) return 0;
    for(i=0;i<8;++i) {
        bank[i].Config=(modes>>(4*i))&15u;
        bank[i].Attr=bank[i].Root=0;
        if(q->SlotBit==(1u<<i)) k=i;
    }
    if(k>=8) return 0;
    old=(modes>>(4*k))&15u;
    if(!ModelBank(bank,modes,k,old,0,0)) return 0;
    if(!old) bank[k].Config=G76_MODEL_OFF;
    if(!ModelBank(bank,modes,k,old?old:G76_MODEL_OFF,0,0)) return 0;
    q->CpuPlan=1;
    bank[k].Config=G76_MODEL_MAP;
    bank[k].Root=bus+G76_PAGE;
    bank[k].Attr=G76_MODEL_ATTR;
    q->CpuAttach=ModelBank(bank,modes,k,G76_MODEL_MAP,bus+G76_PAGE,G76_MODEL_ATTR);
    q->CpuWalk=q->CpuAttach && ModelWalk(&bank[k],words,bus);
    bank[k].Config=G76_MODEL_OFF;
    bank[k].Root=0;
    q->CpuDetach=ModelBank(bank,modes,k,G76_MODEL_OFF,0,G76_MODEL_ATTR);
    bank[k].Attr=0;
    bank[k].Config=old;
    q->CpuRestore=ModelBank(bank,modes,k,old,0,0);
    return q->CpuWalk && q->CpuDetach && q->CpuRestore;
}

static void QualifyMemory(MP_DEVICE *c)
{
    G76Report *s=&c->Last;
    WDFCOMMONBUFFER block=NULL;
    NTSTATUS status;
    PUCHAR va;
    G76Address bus;
    volatile G76Address *words;
    unsigned i;
    s->Memory.EnablerStatus=(G76Word)c->DmaStatus;
    if(!ModelReady(s) || s->Result!=G76_MEASURED || !s->Complete || s->Phase!=G76_DONE ||
       !s->Irq.Claimed || !s->Irq.AckChecked || s->Irq.Error ||
       c->JobFlight || !c->JobOnline || !s->Job.Claimed || !s->Job.Drained || !s->Job.PostChecked || s->Job.Error ||
       c->MmuFlight || !c->MmuOnline || !s->Test.Claimed || !s->Test.Drained || s->Test.Error ||
       c->InFlight || !c->Online || !c->Prepared || KeGetCurrentIrql()!=PASSIVE_LEVEL)
        return;
    for(i=0;i<G76_WINDOWS;++i) if(c->Mapping[i]) return;
    /* Exact capability tuple recorded with G76I IRQ1 in the same platform. */
    if(!s->Irq.CapsValid || s->Id!=G76_ID || s->Irq.MemFeatures!=0x301 ||
       s->Irq.MmuFeatures!=0x2830 || s->Irq.AsPresent!=0xff || s->Irq.JsPresent!=7) {
        s->Memory.Result=MP_CAPS;
        return;
    }
    if(!NT_SUCCESS(c->DmaStatus) || !c->Dma) {
        s->Memory.Result=MP_ADAPTER;
        return;
    }
    s->Memory.Bytes=G76_BYTES;
    status=WdfCommonBufferCreate(c->Dma,G76_BYTES,WDF_NO_OBJECT_ATTRIBUTES,&block);
    s->Memory.BufferStatus=(G76Word)status;
    if(!NT_SUCCESS(status)) {
        s->Memory.Result=MP_ALLOC;
        return;
    }
    va=(PUCHAR)WdfCommonBufferGetAlignedVirtualAddress(block);
    bus=(G76Address)WdfCommonBufferGetAlignedLogicalAddress(block).QuadPart;
    s->Memory.LengthOK=(WdfCommonBufferGetLength(block)==G76_BYTES);
    s->Memory.VaAligned=(va!=NULL && !((ULONG_PTR)va & (G76_PAGE-1u)));
    s->Memory.BusAligned=!(bus & (G76_PAGE-1u));
    s->Memory.BusLow=(bus && bus<=0x100000000ull-G76_BYTES);
    if(!s->Memory.LengthOK || !s->Memory.VaAligned ||
       !s->Memory.BusAligned || !s->Memory.BusLow) {
        s->Memory.Result=MP_RANGE;
        goto release;
    }
    ObservePages(s,va,bus,0);
    if(s->Memory.IdentityMask!=G76_MASK || s->Memory.LowMask!=G76_MASK) {
        s->Memory.Result=MP_MAPPING;
        goto release;
    }
    words=(volatile G76Address *)va;
    BuildPages(words,bus);
    s->Memory.Built=1;
    if (WdfCommonBufferGetLength(block)!=G76_BYTES ||
        WdfCommonBufferGetAlignedVirtualAddress(block)!=va ||
        (G76Address)WdfCommonBufferGetAlignedLogicalAddress(block).QuadPart!=bus) {
        s->Memory.Result=MP_CHANGED;
        goto hold;
    }
    ObservePages(s,va,bus,1);
    if(s->Memory.PostMask!=G76_MASK) {
        s->Memory.Result=MP_CHANGED;
        goto hold;
    }
    s->Memory.CheckedPages=CheckPages(words,bus,0);
    WalkPages(s,words,bus);
    if(s->Memory.CheckedPages!=G76_MASK || !s->Walk.Verified) {
        s->Memory.Result=MP_MISMATCH;
        goto hold;
    }
    if(!Rehearse(s,words,bus)) {
        s->Plan.AsError=4;
        s->Memory.Result=MP_MISMATCH;
        goto hold;
    }
    if(WdfCommonBufferGetLength(block)!=G76_BYTES ||
       WdfCommonBufferGetAlignedVirtualAddress(block)!=va ||
       (G76Address)WdfCommonBufferGetAlignedLogicalAddress(block).QuadPart!=bus) {
        s->Plan.AsError=5;
        s->Memory.Result=MP_CHANGED;
        goto hold;
    }
    for(i=0;i<G76_PAGES;++i) {
        if((G76Address)MmGetPhysicalAddress(va+i*G76_PAGE).QuadPart!=bus+i*G76_PAGE) {
            s->Plan.AsError=5;
            s->Plan.AsDetail=1u<<i;
            s->Memory.Result=MP_CHANGED;
            goto hold;
        }
    }
    s->Memory.CheckedPages=CheckPages(words,bus,0);
    if(s->Memory.CheckedPages!=G76_MASK) {
        s->Plan.AsError=6;
        s->Memory.Result=MP_MISMATCH;
        goto hold;
    }
    for(i=0;i<G76_PAGES*G76_QWORDS;++i) words[i]=0;
    KeMemoryBarrier();
    s->Memory.ClearedPages=CheckPages(words,bus,1);
    if (s->Memory.ClearedPages!=G76_MASK) {
        s->Memory.Result=MP_WIPE;
        goto hold;
    }
    s->Memory.Result=MP_VERIFIED;
release:
    WdfObjectDelete(block);
    s->Memory.DeleteRequested=1;
    if(s->Memory.Result==MP_VERIFIED) s->Plan.GuardVerified=1;
    return;
hold:
    /* Retain a suspect unpublished buffer under its owning enabler until
     * KMDF removes the device. There is no second allocation or retry. */
    s->Memory.Quarantined=1;
}

