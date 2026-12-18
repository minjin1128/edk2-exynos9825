// SPDX-License-Identifier: MIT
#ifndef N976N_MSG1_PRIVATE_TABLE_H
#define N976N_MSG1_PRIVATE_TABLE_H

#include "Msg1.h"

#define MSG1_SMMU_PAGE 4096u
#define MSG1_SMMU_L1_WORDS 65536u
#define MSG1_SMMU_L2_WORDS 256u
#define MSG1_SMMU_L2_PAGES 5u

enum MSG1_DMA_ACCESS { Msg1DmaRead = 1, Msg1DmaWrite = 2, Msg1DmaReadWrite = 3 };

// Trusted OS allocation receipt for a fresh, exclusively owned and OFFLINE
// domain. Each physical span is contiguous; L2 is five dedicated 4 KiB pages.
// The builder cannot acquire or authenticate physical ownership.
struct MSG1_TABLE_LEASE {
    MSG1_U64 L1Physical, L2Physical, PayloadPhysical;
    MSG1_U32 PayloadPages, FirstIova, IovaPages, Shareable;
};

// Increasing, aligned IOVAs within the lease. PayloadPage is an index into
// its exclusive payload allocation; a physical page cannot be mapped twice.
struct MSG1_PAGE_MAP {
    MSG1_U32 Iova, PayloadPage;
    enum MSG1_DMA_ACCESS Access;
};

// Caller-supplied non-stack host scratch, disjoint from the plan and lease.
// These are ordinary CPU bytes. This object is never itself handed to HW.
struct MSG1_TABLE_IMAGE {
    MSG1_U32 L1[MSG1_SMMU_L1_WORDS];
    MSG1_U32 L2[MSG1_SMMU_L2_PAGES][MSG1_SMMU_PAGE / sizeof(MSG1_U32)];
};

// Only allow device RW mappings: Samsung's PCIe mapper encodes no separate R
// or W protection. If the caller requires unidirectional enforcement it fails.
// An empty plan builds an all-fault image. Any rejected plan zeroes the image.
int Msg1BuildPrivateTable(const struct MSG1_TABLE_LEASE *, const struct MSG1_PAGE_MAP *,
                          MSG1_U32 count, struct MSG1_TABLE_IMAGE *);
// Checks every word, including otherwise unused root, leaf, and padding words.
int Msg1VerifyPrivateTable(const struct MSG1_TABLE_LEASE *, const struct MSG1_PAGE_MAP *,
                           MSG1_U32 count, const struct MSG1_TABLE_IMAGE *);

#endif
