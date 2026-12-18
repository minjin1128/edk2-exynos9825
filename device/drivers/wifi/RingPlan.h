// SPDX-License-Identifier: MIT
#pragma once
#include "FirmwareBoot.h"
#include "PrivateTable.h"

#define RING1_COMMON 5u
#define RING1_DMA_PAGES 21u    /* 17 ring pages, one scratch page and three IOCTL pages */
#define RING1_ARENA_PAGES 30u  /* Includes unmapped guards around each object. */

struct RING1_COMMON_RING {
    uint32_t Descriptor, Producer, Consumer;
    uint32_t Depth, ItemBytes;
};

enum RING1_STATUS {
    Ring1Empty, Ring1Ready, Ring1NoLease, Ring1NotAbi7, Ring1BadRange,
    Ring1BadCounts, Ring1Changed
};

struct RING1_LAYOUT {
    enum RING1_STATUS Status;
    uint32_t Token, Shared, RingInfo, Flags, Flags2, IndexStride;
    struct RING1_COMMON_RING Ring[RING1_COMMON];
};

// Pure discovery under the existing MSE-only TCM lease. The result is bound
// to this firmware generation, never permission to enable DMA or publish.
enum RING1_STATUS Ring1Discover(const struct FW_BOOT_PORT *, const struct FW_IMAGE *,
                               const struct FW_RECEIPT *, struct RING1_LAYOUT *);

struct RING1_DMA_PLAN {
    uint32_t RingIova[RING1_COMMON], ScratchIova;
    struct MSG1_PAGE_MAP Page[RING1_DMA_PAGES];
};

// The private allocator supplies its own IOVA and physical lease. The table
// remains offline. The five rings and 8-byte scratch each start on a new
// page, have an unmapped page on either side and share no IOCTL pages.
int Ring1BuildDomain(const struct RING1_LAYOUT *, const struct MSG1_TABLE_LEASE *,
                     struct RING1_DMA_PLAN *, struct MSG1_TABLE_IMAGE *);
