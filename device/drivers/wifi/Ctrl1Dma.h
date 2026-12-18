// SPDX-License-Identifier: MIT
#pragma once
#include "OfflineDomain.h"

// Internal D0 callbacks, always at PASSIVE_LEVEL. PortOwned validates the
// token and owned clock, link and windows in their current transport mode.
typedef struct {
    PVOID Context;
    BOOLEAN (*PortOwned)(PVOID, ULONG);
    BOOLEAN (*MasterIsOff)(PVOID, ULONG);
    BOOLEAN (*SetMaster)(PVOID, ULONG, BOOLEAN);
    // Optional positive fence for all outstanding accesses after BME-off.
    // FALSE/NULL retains both protection and allocation until power cycle.
    BOOLEAN (*DrainComplete)(PVOID, ULONG);
} CTRL1_DMA_OPS;

typedef struct {
    ULONG Token, Version, OriginalCtrl, OriginalRoot, OriginalCfg, OriginalTlb0;
    ULONG PrivateRoot, Touched, Ctrl, Status, Root, FaultStatus;
    ULONG FaultLow, FaultInfo, Polls, MasterAttempted, MasterArmed;
    ULONG FirstFailure, Pinned, Restored, BlockConfirmed, MasterOff;
    ULONG InitialValid, OriginalState, OriginalIntStatus, OriginalFaultLow, OriginalFaultInfo;
    ULONG RecheckValid, RecheckCtrl, RecheckRoot, RecheckState, RecheckIntStatus;
    ULONG RecheckFaultLow, RecheckFaultInfo, RecheckCfg, RecheckTlb0, Admission;
} CTRL1_DMA_RECEIPT;

typedef struct {
    CTRL1_DMA_RECEIPT Report;
    CTRL1_DMA_OPS Ops;
    RING1_OFFLINE_DOMAIN *Domain;
    PUCHAR Regs;
    KIRQL FaultDirql;
    KSPIN_LOCK Lock; // All MMIO, including the fault ISR, is serialized.
    volatile LONG Removed, Faulted, Active;
} CTRL1_DMA;

NTSTATUS Ctrl1DmaMap(CTRL1_DMA *, PCM_PARTIAL_RESOURCE_DESCRIPTOR, KIRQL faultDirql);
NTSTATUS Ctrl1DmaStart(CTRL1_DMA *, RING1_OFFLINE_DOMAIN *, const struct RING1_LAYOUT *,
                      ULONG token, const CTRL1_DMA_OPS *);
NTSTATUS Ctrl1DmaArmMaster(CTRL1_DMA *);
BOOLEAN Ctrl1DmaUsable(CTRL1_DMA *, ULONG token);
BOOLEAN Ctrl1DmaFaultIsr(CTRL1_DMA *);
// Stop submissions, join all producers and mask the PCIe source first.
// Caller must initiate peer D3 quiescence *before* asking Stop to remove BME.
NTSTATUS Ctrl1DmaStop(CTRL1_DMA *, RING1_OFFLINE_DOMAIN *);
void Ctrl1DmaSurprise(CTRL1_DMA *);
void Ctrl1DmaRelease(CTRL1_DMA *, RING1_OFFLINE_DOMAIN *);
