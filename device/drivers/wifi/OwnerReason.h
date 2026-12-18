// SPDX-License-Identifier: MIT
#pragma once
enum { OwnerReasonMagic = 0x36315243 };
enum { CtqtPostOpen=1, CtqtPostCleanup, CtqtPreExit, CtqtPortFence, CtqtD0Exit, CtqtRelease };
enum { CtqtOpen=1, CtqtDmaStop, CtqtTransportStop, CtqtMasterAttempted, CtqtClose };
typedef struct {
    unsigned Magic, Size, Token, Caller, Reason, DmaStatus, TransportStatus, AcpiStatus;
    unsigned MasterAttempted, MasterOff, BlockConfirmed, Pinned, DmaFirstFailure, HasDrainCheck;
    unsigned long long Run, Utc100ns;
} OWNER_REASON;
