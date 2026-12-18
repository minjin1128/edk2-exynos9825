// SPDX-License-Identifier: MIT
#pragma once
#include "WinRxTrace.h"
#include "RxPath.h"
#include "FwCounts.h"
#include "JoinProgress.h"
#include "RingDiag.h"
#include "RxEvidence.h"
enum { RxSavedMagic=0x44345752, RxSavedVersion=9, RxSavedProgress=4 };
typedef struct {
    unsigned Magic, Version, Size, SavePoint;
    RADIO_U64 Utc100ns, Uptime100ns, JoinStartUtc100ns;
    RADIO_U8 StationMac[6], TargetBssid[6];
    RX_TRACE_RECORD Trace;
    RX_PATH_COUNTS Path;
    unsigned IncompleteHeaders, Reserved[2];
    FW_RX_COUNTERS Before, After;
    unsigned PostedTarget, PostedBytes, RxOffset, FwRxBudget;
    unsigned BatchTarget, BatchStaged, BatchProducerAttempts, BatchDoorbellAttempts, BatchCommitted;
    unsigned JoinValid;
    WIN_JOIN_PROGRESS Join;
    WIN_RING_DIAG RingDiag;
    RX_EVIDENCE Evidence;
} RX_SAVED;
