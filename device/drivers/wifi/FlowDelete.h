// SPDX-License-Identifier: MIT
#pragma once
#include "TxSta.h"
struct WIN_FLOW_DELETE {
    RADIO_U64 Start, End, Irq;
    int Posted, HaveReply, Fenced;
};
enum TX_OUTCOME WinFlowDeleteStart(struct WIN_FLOW_DELETE *,struct TX_STA *,RADIO_U64 now);
enum TX_OUTCOME WinFlowDeleteReply(struct WIN_FLOW_DELETE *,struct TX_STA *,
                                  const struct RX_RECEIPT *,const RADIO_U8 *,RADIO_U64 now);
enum TX_OUTCOME WinFlowDeleteProgress(struct WIN_FLOW_DELETE *,struct TX_STA *,RADIO_U64 now);
