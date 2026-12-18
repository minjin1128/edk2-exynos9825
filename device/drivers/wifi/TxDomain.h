// SPDX-License-Identifier: MIT
#ifndef N976N_TX_DOMAIN_H
#define N976N_TX_DOMAIN_H
#include "RxDomain.h"

enum { TxStaFlowId=2, TxStaDepth=512, TxStaItem=48, TxStaPayload=2048,
       TxStaRingPages=6, TxPayloadPages=RadioPayloadPages+TxStaRingPages+1,
       TxIovaPages=RadioIovaPages+TxStaRingPages+3 };

struct TX_DMA_PLAN {
    struct RING1_DMA_PLAN Control;
    struct MSG1_PAGE_MAP Pages[TxPayloadPages];
    MSG1_U32 FlowIova, PayloadIova;
};
int TxBuildDomain(const struct RING1_LAYOUT *,const struct MSG1_TABLE_LEASE *,
                  struct TX_DMA_PLAN *,struct MSG1_TABLE_IMAGE *);
#endif
