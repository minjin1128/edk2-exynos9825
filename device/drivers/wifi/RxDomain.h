// SPDX-License-Identifier: MIT
#ifndef N976N_WIFI_RX_DOMAIN_H
#define N976N_WIFI_RX_DOMAIN_H
#include "RingPlan.h"

enum { RadioEventSlots = 8, RadioRxSlots = 511, RadioCreditSlots = RadioEventSlots + RadioRxSlots,
       RadioPayloadPages = RING1_DMA_PAGES + RadioCreditSlots,
       RadioIovaPages = RING1_ARENA_PAGES + 2 * RadioCreditSlots };

struct RADIO_DMA_PLAN {
    struct RING1_DMA_PLAN Control;
    struct MSG1_PAGE_MAP Pages[RadioPayloadPages];
};

/* Constructs an offline, exclusively owned table image. Does not mutate a
   live domain. Metadata for a larger allocation must be obtained from the OS
   before calling. Event slots precede RX slots, one physical page per slot. */
int RadioBuildReceiveInto(const struct RING1_LAYOUT *, const struct MSG1_TABLE_LEASE *,
                          struct RING1_DMA_PLAN *, struct MSG1_PAGE_MAP *, unsigned capacity,
                          struct MSG1_TABLE_IMAGE *);
int RadioBuildReceiveDomain(const struct RING1_LAYOUT *, const struct MSG1_TABLE_LEASE *,
                           struct RADIO_DMA_PLAN *, struct MSG1_TABLE_IMAGE *);
#endif
