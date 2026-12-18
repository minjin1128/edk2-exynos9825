// SPDX-License-Identifier: MIT
#include "RxDomain.h"
#include <string.h>

int RadioBuildReceiveDomain(const struct RING1_LAYOUT *layout, const struct MSG1_TABLE_LEASE *lease,
                           struct RADIO_DMA_PLAN *out, struct MSG1_TABLE_IMAGE *image)
{
    return RadioBuildReceiveInto(layout, lease, out ? &out->Control : NULL,
                                 out ? out->Pages : NULL, RadioPayloadPages, image);
}

int RadioBuildReceiveInto(const struct RING1_LAYOUT *layout, const struct MSG1_TABLE_LEASE *lease,
                          struct RING1_DMA_PLAN *plan, struct MSG1_PAGE_MAP *pages, unsigned capacity,
                          struct MSG1_TABLE_IMAGE *image)
{
    struct MSG1_TABLE_LEASE control;
    unsigned i;
    if (!image) return 0;
    if (!plan || !pages || capacity < RadioPayloadPages || !lease ||
        lease->PayloadPages != RadioPayloadPages ||
        lease->IovaPages != RadioIovaPages ||
        (MSG1_U64)lease->FirstIova + (MSG1_U64)RadioIovaPages * MSG1_SMMU_PAGE > ((MSG1_U64)1 << 32))
        goto fail;

    control = *lease;
    control.PayloadPages = RING1_DMA_PAGES;
    control.IovaPages = RING1_ARENA_PAGES;
    if (!Ring1BuildDomain(layout, &control, plan, image))
        goto fail;
    for (i = 0; i < RING1_DMA_PAGES; ++i)
        pages[i] = plan->Page[i];
    /* The last page of the original aperture is already a guard. Reserve an
       additional unmapped page after every event/RX page, including the last. */
    for (i = 0; i < RadioCreditSlots; ++i) {
        unsigned payload = RING1_DMA_PAGES + i;
        unsigned page = RING1_ARENA_PAGES + 2 * i;
        pages[payload] = (struct MSG1_PAGE_MAP){
            lease->FirstIova + page * MSG1_SMMU_PAGE, payload, Msg1DmaReadWrite};
    }
    if (Msg1BuildPrivateTable(lease, pages, RadioPayloadPages, image) &&
        Msg1VerifyPrivateTable(lease, pages, RadioPayloadPages, image))
        return 1;
fail:
    if (plan) memset(plan, 0, sizeof(*plan));
    if (pages && capacity >= RadioPayloadPages) memset(pages, 0, RadioPayloadPages * sizeof(*pages));
    (void)Msg1BuildPrivateTable(0, 0, 0, image);
    return 0;
}
