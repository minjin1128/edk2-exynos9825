// SPDX-License-Identifier: MIT
#include "TxDomain.h"
#include <string.h>

int TxBuildDomain(const struct RING1_LAYOUT *layout,const struct MSG1_TABLE_LEASE *lease,
                  struct TX_DMA_PLAN *out,struct MSG1_TABLE_IMAGE *table)
{
    if (!table) return 0;
    if (!out || !lease || lease->PayloadPages!=TxPayloadPages || lease->IovaPages!=TxIovaPages ||
        (MSG1_U64)lease->FirstIova+(MSG1_U64)TxIovaPages*MSG1_SMMU_PAGE > ((MSG1_U64)1<<32))
        goto fail;
    struct MSG1_TABLE_LEASE rx=*lease;
    rx.PayloadPages=RadioPayloadPages;
    rx.IovaPages=RadioIovaPages;
    if (!RadioBuildReceiveInto(layout,&rx,&out->Control,out->Pages,TxPayloadPages,table))
        goto fail;
    // The preceding RX object ends in a guard. The six contiguous ring pages
    // get a guard before the private bounce page, and a guard after the page.
    out->FlowIova=lease->FirstIova+RadioIovaPages*MSG1_SMMU_PAGE;
    for (unsigned i=0;i<TxStaRingPages;i++) {
        unsigned physical=RadioPayloadPages+i;
        out->Pages[physical]=(struct MSG1_PAGE_MAP){
            out->FlowIova+i*MSG1_SMMU_PAGE,physical,Msg1DmaReadWrite};
    }
    out->PayloadIova=out->FlowIova+(TxStaRingPages+1)*MSG1_SMMU_PAGE;
    out->Pages[TxPayloadPages-1]=(struct MSG1_PAGE_MAP){
        out->PayloadIova,TxPayloadPages-1,Msg1DmaReadWrite};
    if (Msg1BuildPrivateTable(lease,out->Pages,TxPayloadPages,table) &&
        Msg1VerifyPrivateTable(lease,out->Pages,TxPayloadPages,table)) return 1;
fail:
    if (out) memset(out,0,sizeof(*out));
    (void)Msg1BuildPrivateTable(0,0,0,table);
    return 0;
}
