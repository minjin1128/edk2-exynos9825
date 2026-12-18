// SPDX-License-Identifier: MIT
#pragma once
#include <ntddk.h>
#include "TxDomain.h"

// This object's root is never installed into a SysMMU and its IOVAs are
// never published to the firmware. A live domain needs a separate drain.
typedef struct {
    PVOID Allocation;
    struct MSG1_TABLE_LEASE Lease;
    struct TX_DMA_PLAN Plan;
} RING1_OFFLINE_DOMAIN;

NTSTATUS Ring1PrepareOffline(RING1_OFFLINE_DOMAIN *, const struct RING1_LAYOUT *);
void Ring1ReleaseOffline(RING1_OFFLINE_DOMAIN *);
