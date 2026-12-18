// SPDX-License-Identifier: MIT
#pragma once
#include "RadioStart.h"

// Counts and public ring metadata only. No packet, key or DMA payload bytes.
typedef struct {
    RADIO_U32 Id, Iova, Bytes, Diff;
} RX_POST_READBACK;
enum { RxPostIdDiff=1, RxPostAddressDiff=2, RxPostLengthDiff=4, RxPostHeaderDiff=8 };
typedef struct {
    RADIO_U32 Present, Millis, Slot, Type, Epoch, ExpectedEpoch, Status, Length;
    RADIO_U32 Nonzero, XorValid, KnownPostedId, Id, PositionMask, Producer, Covered, Consumer;
} RX_SLOT_OBSERVATION;
typedef struct {
    RADIO_U64 Started100ns;
    RADIO_U32 ProducerMs, RetiredSeen, RetiredMs, RetiredSlot;
    RADIO_U32 Calls, Positions, ProducerSeen, Producer, Consumer, IrqCovered, IrqSerial;
    RADIO_U32 IrqSlots, HeaderSeen, Slot, Type, Epoch, ExpectedEpoch, XorValid, FirstResult;
} RX_PUMP_OBSERVATION;
typedef struct {
    RX_PUMP_OBSERVATION Pump;
    RADIO_U64 Run, Assoc;
    RADIO_U32 Target, Checked, Matched, PostValid;
    RX_POST_READBACK FirstPost, LastPost;
    RADIO_U32 Samples, Unstable, Changed, AfterRetired;
    RX_SLOT_OBSERVATION Before, FirstChange, Latest;
} RX_EVIDENCE;
