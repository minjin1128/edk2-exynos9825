// SPDX-License-Identifier: MIT
#pragma once
#include <ntddk.h>

typedef struct {
    ULONG Signature, Version, Bytes, Token, RunLow, RunHigh;
    ULONG Stage, OpenStatus, DomainStatus, PublishStatus, ArmStatus, CommandStatus;
    ULONG StopStatus, FirmwareFence, OfflinePinned, Surprise, IrqsConnected;
} CTRL_HOST_RECEIPT;
