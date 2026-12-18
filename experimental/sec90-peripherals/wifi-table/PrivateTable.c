// SPDX-License-Identifier: MIT
#include "PrivateTable.h"
#if defined(_KERNEL_MODE)
#include <ntddk.h>
#define ZeroImage(image) RtlZeroMemory((image),sizeof(*(image)))
#else
#include <string.h>
#define ZeroImage(image) memset((image),0,sizeof(*(image)))
#endif

#define PA_LIMIT (((MSG1_U64)1) << 36)
#define IOVA_LIMIT (((MSG1_U64)1) << 32)
#define L1_ALIGN (MSG1_SMMU_L1_WORDS * sizeof(MSG1_U32))
#define L2_BYTES (MSG1_SMMU_L2_PAGES * MSG1_SMMU_PAGE)

static int PhysicalSpan(MSG1_U64 start, MSG1_U64 bytes, MSG1_U32 alignment)
{
    return start && bytes && !(start & (alignment-1)) &&
           start < PA_LIMIT && bytes <= PA_LIMIT - start;
}

// Caller has verified that both exclusive ends are representable.
static int Overlap(MSG1_U64 a, MSG1_U64 aBytes, MSG1_U64 b, MSG1_U64 bBytes)
{
    return a < b + bBytes && b < a + aBytes;
}

static int CheckPlan(const struct MSG1_TABLE_LEASE *lease, const struct MSG1_PAGE_MAP *map,
                     MSG1_U32 count, MSG1_U32 *usedLeaves)
{
    MSG1_U64 bytes, iovaEnd;
    MSG1_U32 i, leaf, used = 0;
    MSG1_U32 seen[(MSG1_SMMU_L2_PAGES * MSG1_SMMU_L2_WORDS + 31u) / 32u] = {0};
    if (!lease || (!map && count) || !lease->PayloadPages || !lease->IovaPages ||
        lease->PayloadPages > MSG1_SMMU_L2_PAGES * MSG1_SMMU_L2_WORDS ||
        count > lease->IovaPages || count > lease->PayloadPages || lease->Shareable > 1)
        return 0;
    bytes = (MSG1_U64)lease->PayloadPages * MSG1_SMMU_PAGE;
    if (!PhysicalSpan(lease->PayloadPhysical, bytes, MSG1_SMMU_PAGE) ||
        !PhysicalSpan(lease->L1Physical, L1_ALIGN, L1_ALIGN) ||
        !PhysicalSpan(lease->L2Physical, L2_BYTES, MSG1_SMMU_PAGE) ||
        Overlap(lease->L1Physical,L1_ALIGN,lease->L2Physical,L2_BYTES) ||
        Overlap(lease->L1Physical,L1_ALIGN,lease->PayloadPhysical,bytes) ||
        Overlap(lease->L2Physical,L2_BYTES,lease->PayloadPhysical,bytes))
        return 0;
    iovaEnd = lease->FirstIova + (MSG1_U64)lease->IovaPages * MSG1_SMMU_PAGE;
    if (!lease->FirstIova || (lease->FirstIova & (MSG1_SMMU_PAGE-1)) ||
        iovaEnd > IOVA_LIMIT || ((iovaEnd-1) >> 20) - (lease->FirstIova >> 20) >= MSG1_SMMU_L2_PAGES)
        return 0;
    for (i = 0; i < count; ++i) {
        if (map[i].Access != Msg1DmaReadWrite || map[i].Iova < lease->FirstIova ||
            map[i].Iova >= iovaEnd || (map[i].Iova & (MSG1_SMMU_PAGE-1)) ||
            map[i].PayloadPage >= lease->PayloadPages || (i && map[i].Iova <= map[i-1].Iova))
            return 0;
        MSG1_U32 word = map[i].PayloadPage >> 5;
        MSG1_U32 bit = 1u << (map[i].PayloadPage & 31u);
        if (seen[word] & bit) return 0;
        seen[word] |= bit;
        leaf = (map[i].Iova >> 20) - (lease->FirstIova >> 20);
        used |= 1u << leaf;
    }
    *usedLeaves = used;
    return 1;
}

static MSG1_U32 LeafDescriptor(const struct MSG1_TABLE_LEASE *lease, MSG1_U32 leaf)
{
    MSG1_U64 page = lease->L2Physical + (MSG1_U64)leaf * MSG1_SMMU_PAGE;
    return (MSG1_U32)(page >> 4) | 1u;
}

static MSG1_U32 PageDescriptor(const struct MSG1_TABLE_LEASE *lease, MSG1_U32 page)
{
    MSG1_U64 pa = lease->PayloadPhysical + (MSG1_U64)page * MSG1_SMMU_PAGE;
    return (MSG1_U32)(pa >> 4) | 2u | (lease->Shareable << 4);
}

int Msg1BuildPrivateTable(const struct MSG1_TABLE_LEASE *lease, const struct MSG1_PAGE_MAP *map,
                          MSG1_U32 count, struct MSG1_TABLE_IMAGE *image)
{
    MSG1_U32 used, i, root, leaf, slot;
    if (!image) return 0;
    ZeroImage(image);
    if (!CheckPlan(lease,map,count,&used)) return 0;
    root = lease->FirstIova >> 20;
    for (leaf = 0; leaf < MSG1_SMMU_L2_PAGES; ++leaf)
        if (used & (1u << leaf)) image->L1[root + leaf] = LeafDescriptor(lease,leaf);
    for (i = 0; i < count; ++i) {
        leaf = (map[i].Iova >> 20) - root;
        slot = (map[i].Iova >> 12) & (MSG1_SMMU_L2_WORDS-1);
        image->L2[leaf][slot] = PageDescriptor(lease,map[i].PayloadPage);
    }
    return 1;
}

int Msg1VerifyPrivateTable(const struct MSG1_TABLE_LEASE *lease, const struct MSG1_PAGE_MAP *map,
                           MSG1_U32 count, const struct MSG1_TABLE_IMAGE *image)
{
    MSG1_U32 used, root, leaf, i, slot, expected, next = 0;
    if (!image || !CheckPlan(lease,map,count,&used)) return 0;
    root = lease->FirstIova >> 20;
    for (i = 0; i < MSG1_SMMU_L1_WORDS; ++i) {
        expected = 0;
        if (i >= root && i-root < MSG1_SMMU_L2_PAGES && (used & (1u << (i-root))))
            expected = LeafDescriptor(lease,i-root);
        if (image->L1[i] != expected) return 0;
    }
    for (leaf = 0; leaf < MSG1_SMMU_L2_PAGES; ++leaf) {
        for (slot = 0; slot < MSG1_SMMU_PAGE / sizeof(MSG1_U32); ++slot) {
            expected = 0;
            if (slot < MSG1_SMMU_L2_WORDS && next < count &&
                (map[next].Iova >> 12) == (root + leaf) * MSG1_SMMU_L2_WORDS + slot) {
                expected = PageDescriptor(lease,map[next].PayloadPage);
                ++next;
            }
            if (image->L2[leaf][slot] != expected) return 0;
        }
    }
    return next == count;
}
