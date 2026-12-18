// SPDX-License-Identifier: MIT
#pragma once
#include <ntddk.h>

enum { SmmuPcieIrq, SmmuFaultIrq, SmmuIrqCount };
enum { SmmuBar0 = 1, SmmuBar2 = 2, SmmuRegisters = 4, SmmuPcieLine = 8, SmmuFaultLine = 16 };

typedef struct {
    ULONG Signature, Version, Bytes, ResourceMask;
    ULONG SysMmuPhysical, SysMmuBytes, PcieGsi, PcieVector;
    ULONG PcieDirql, FaultGsi, FaultVector, FaultDirql;
    ULONG Generation, GateCalls, GateStatus, GateReply;
    ULONG ExitCandidate, ExitStatus, LastReleased;
    volatile LONG ConnectedMask, PcieCallbacks, FaultCallbacks;
} SMMU1_RECEIPT;
C_ASSERT(sizeof(SMMU1_RECEIPT) == 22 * sizeof(ULONG));
