// SPDX-License-Identifier: MIT
#include "RingPlan.h"

static const uint32_t Depth[RING1_COMMON]={64,512,64,1024,512};
static const uint32_t ItemBytes[RING1_COMMON]={40,32,24,24,40};

struct Span { uint32_t Start, Size; };

static int InRam(const struct FW_IMAGE *im, struct Span s)
{
    return s.Size && s.Start >= im->RamBase && s.Size <= im->RamBytes &&
           s.Start-im->RamBase <= im->RamBytes-s.Size;
}

static int Distinct(const struct FW_IMAGE *im, const struct Span *s, unsigned n)
{
    for (unsigned i=0;i<n;++i) {
        if (!InRam(im,s[i])) return 0;
        for (unsigned j=0;j<i;++j)
            if (s[i].Start < s[j].Start+s[j].Size && s[j].Start < s[i].Start+s[i].Size)
                return 0;
    }
    return 1;
}

static int Read(const struct FW_BOOT_PORT *p, uint32_t token, uint32_t a, uint32_t *v)
{
    return p->Check(p->Context,token,0)==1 && p->Read32(p->Context,a,v)==1;
}

enum RING1_STATUS Ring1Discover(const struct FW_BOOT_PORT *p, const struct FW_IMAGE *im,
                               const struct FW_RECEIPT *fw, struct RING1_LAYOUT *out)
{
    if (!out) return Ring1NoLease;
    *out=(struct RING1_LAYOUT){0};
    if (!p || !p->Check || !p->Read32 || !fw || !im || fw->Stage!=FwReady ||
        !fw->Token || !fw->SharedPublished) return out->Status=Ring1NoLease;
    if ((fw->Flags&0xff)!=7 || (fw->Flags&0x600)) return out->Status=Ring1NotAbi7;
    if (im->RamBytes<4 || im->RamBase>im->Bar2Bytes ||
        im->RamBytes>im->Bar2Bytes-im->RamBase || ((im->RamBase|im->RamBytes|fw->Shared|fw->RingInfo)&3))
        return out->Status=Ring1BadRange;
    if (fw->SubmissionQueues < 2 || fw->SubmissionQueues>0xffff ||
        fw->CompletionRings < 3 || fw->CompletionRings>0xffff)
        return out->Status=Ring1BadCounts;

    struct Span regions[8]={{im->RamBase+im->RamBytes-4,4},{fw->Shared,0x80},{fw->RingInfo,0x4c}};
    if (!Distinct(im,regions,3)) return out->Status=Ring1BadRange;
    uint32_t flags,info,tail,flags2,counts,completions;
    if (!Read(p,fw->Token,regions[0].Start,&tail) || !Read(p,fw->Token,fw->Shared,&flags) ||
        !Read(p,fw->Token,fw->Shared+0x30,&info) || !Read(p,fw->Token,fw->Shared+0x50,&flags2) ||
        !Read(p,fw->Token,fw->RingInfo+0x34,&counts) || !Read(p,fw->Token,fw->RingInfo+0x38,&completions))
        return out->Status=Ring1NoLease;
    if (tail!=fw->Shared || flags!=fw->Flags || info!=fw->RingInfo ||
        (counts>>16)!=fw->SubmissionQueues || (counts&0xffff)!=fw->MaxFlowRings ||
        (completions&0xffff)!=fw->CompletionRings) return out->Status=Ring1Changed;

    const uint32_t stride=(flags&0x100000u) ? 2u : 4u;
    for (unsigned i=0;i<5;++i) {
        struct Span *s=&regions[3+i];
        if (!Read(p,fw->Token,info+4*i,&s->Start)) return out->Status=Ring1NoLease;
        if (s->Start & ((i ? stride : 4u)-1u)) return out->Status=Ring1BadRange;
        s->Size=i==0 ? RING1_COMMON*16u : stride*(i<=2 ? fw->SubmissionQueues : fw->CompletionRings);
    }
    if (!Distinct(im,regions,8)) return out->Status=Ring1BadRange;
    if (!Read(p,fw->Token,regions[0].Start,&tail) || p->Check(p->Context,fw->Token,0)!=1)
        return out->Status=Ring1NoLease;
    if (tail!=fw->Shared) return out->Status=Ring1Changed;
    out->Token=fw->Token; out->Shared=tail; out->RingInfo=info; out->Flags=flags;
    out->Flags2=flags2; out->IndexStride=stride;
    for (unsigned i=0;i<RING1_COMMON;++i) {
        unsigned first=i<2 ? 4u : 6u, idx=i<2 ? i : i-2u;
        out->Ring[i]=(struct RING1_COMMON_RING){regions[3].Start+16*i,
            regions[first].Start+idx*stride,regions[first+1].Start+idx*stride,Depth[i],ItemBytes[i]};
    }
    return out->Status=Ring1Ready;
}

int Ring1BuildDomain(const struct RING1_LAYOUT *layout, const struct MSG1_TABLE_LEASE *lease,
                     struct RING1_DMA_PLAN *out, struct MSG1_TABLE_IMAGE *image)
{
    if (!image) return 0;
    // Also invalidate a previous offline image on any failed construction.
    if (!out || !layout || !lease || layout->Status!=Ring1Ready || !layout->Token ||
        lease->IovaPages!=RING1_ARENA_PAGES || lease->PayloadPages!=RING1_DMA_PAGES ||
        !lease->FirstIova || ((MSG1_U64)lease->FirstIova+RING1_ARENA_PAGES*MSG1_SMMU_PAGE > ((MSG1_U64)1<<32)))
        goto fail;
    *out=(struct RING1_DMA_PLAN){0};
    uint32_t page=MSG1_ARENA_BYTES/MSG1_SMMU_PAGE, used=0;
    const uint32_t bufPages[]={MSG1_INPUT_OFFSET/MSG1_SMMU_PAGE,MSG1_RESPONSE_OFFSET/MSG1_SMMU_PAGE,
                               MSG1_RESPONSE_OFFSET/MSG1_SMMU_PAGE+1};
    for (unsigned i=0;i<3;++i) {
        out->Page[used]=(struct MSG1_PAGE_MAP){lease->FirstIova+bufPages[i]*MSG1_SMMU_PAGE,used,Msg1DmaReadWrite};
        ++used;
    }
    for (unsigned i=0;i<=RING1_COMMON;++i) {
        uint32_t bytes=8;
        if (i<RING1_COMMON) {
            if (layout->Ring[i].Depth!=Depth[i] || layout->Ring[i].ItemBytes!=ItemBytes[i]) goto fail;
            bytes=Depth[i]*ItemBytes[i];
            out->RingIova[i]=lease->FirstIova+page*MSG1_SMMU_PAGE;
        } else out->ScratchIova=lease->FirstIova+page*MSG1_SMMU_PAGE;
        const uint32_t pages=(bytes+MSG1_SMMU_PAGE-1)/MSG1_SMMU_PAGE;
        for (unsigned j=0;j<pages;++j,++page,++used)
            out->Page[used]=(struct MSG1_PAGE_MAP){lease->FirstIova+page*MSG1_SMMU_PAGE,used,Msg1DmaReadWrite};
        ++page; // unmapped trailing guard, also precedes the next ring
    }
    if (used==RING1_DMA_PAGES && page==RING1_ARENA_PAGES &&
        Msg1BuildPrivateTable(lease,out->Page,used,image) && Msg1VerifyPrivateTable(lease,out->Page,used,image))
        return 1;
fail:
    if (out) *out=(struct RING1_DMA_PLAN){0};
    (void)Msg1BuildPrivateTable(NULL,NULL,0,image);
    return 0;
}
