// SPDX-License-Identifier: MIT
#pragma once
#include "RadioStart.h"

enum RX_TRACE_POINT { RxTraceBegin, RxTraceAssociation, RxTracePoll, RxTraceGap,
                      RxTraceLoss, RxTraceEnd, RxTracePoints };
typedef struct {
    RADIO_U32 Present, Millis, Valid, Ring1Write, Ring1ChipRead, Ring4ChipWrite, Ring4HostRead;
    RADIO_U32 IrqBefore, Covered, IrqAfter, Accepted, Retired, Buffers, DataCompletions;
} RX_TRACE_SAMPLE;

typedef struct {
    RADIO_U32 Sequence, Attempt, RunLow, RunHigh, AssocLow, AssocHigh, Token, Finished;
    RADIO_U32 Polls, EventType, EventStatus, EventReason, EventFlags, LinkState, LocalLeave, NamedPeer;
    RADIO_U32 EndResult;
    RX_TRACE_SAMPLE Samples[RxTracePoints];
} RX_TRACE_RECORD;

void WinRxTrace(void *device, RADIO_U64 run, RADIO_U64 assoc, enum RX_TRACE_POINT point,
                RADIO_U32 type, RADIO_U32 status, RADIO_U32 reason, RADIO_U32 flags,
                RADIO_U32 state, RADIO_U32 sentLeave, RADIO_U32 namedPeer);
