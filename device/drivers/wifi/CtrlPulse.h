// SPDX-License-Identifier: MIT
#pragma once
#include <ntddk.h>

#define CTRL_PULSE_SIGNATURE 0x31534c50u
typedef struct {
    ULONG Signature, Version, Bytes, Token, RunLow, RunHigh;
    ULONG PulseAttempted, PulseReturned, PulseRaw;
    ULONG LtssmAttempted, LtssmReturned, LtssmRaw;
} CTRL_PULSE_RECEIPT;
C_ASSERT(sizeof(CTRL_PULSE_RECEIPT) == 12 * sizeof(ULONG));
extern volatile CTRL_PULSE_RECEIPT gN976nCtrlPulse;
void CtrlPulseBegin(ULONG token, ULONGLONG run);
