// SPDX-License-Identifier: MIT
#pragma once
#include <ntddk.h>

// Stable fixed-width debug ABI. PnP rows persist until the driver unloads.
// IsrUnclaimed counts shared vector callbacks only; we never claim or ACK one.
typedef struct _N976N_D0_RECEIPT {
    ULONG Magic, Version, Bytes;
    ULONG PrepareCount, ReleaseHardwareCount;
    ULONG Gsi, Vector, Dirql, Group, AffinityLow, AffinityHigh;
    ULONG D0EntryCount, D0ExitCount, PrevState, TargetState;
    ULONG LastAttempt, ActiveCookie, UnresolvedCookie, LastAcquired, LastReleased;
    ULONG EnterCalls, ExitCalls, EnterStatus, ExitStatus, Quarantined;
    ULONG IrqEnableCount, IrqDisableCount, Connected;
    volatile LONG IsrUnclaimed;
    ULONG SurpriseCount, LastPrepareStatus, LastD0Status, LastFenced;
} N976N_D0_RECEIPT;
