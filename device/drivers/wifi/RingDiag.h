// SPDX-License-Identifier: MIT
#pragma once
#include "RadioStart.h"

enum WIN_RING_TABLE_STATE {
    WinRingUnavailable, WinRingSameTable, WinRingTableChanged
};

typedef struct {
    RADIO_U32 ExpectedLo, ExpectedHi, ExpectedDepth, ExpectedItemBytes;
    RADIO_U32 ActualLo, ActualHi, ActualDepth, ActualItemBytes;
} WIN_RING_SPEC;

typedef struct {
    RADIO_U32 Present, Millis, ValidMask, TableState;
    WIN_RING_SPEC Rings[2];  // RXPOST (1), RX completion (4)
} WIN_RING_SAMPLE;

typedef struct {
    RADIO_U64 Run, Assoc;
    WIN_RING_SAMPLE Before, After;
} WIN_RING_DIAG;
