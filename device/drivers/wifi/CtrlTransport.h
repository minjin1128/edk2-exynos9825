// SPDX-License-Identifier: MIT
#pragma once
#include <ntddk.h>
#include "OfflineDomain.h"
#include "ControlChannel.h"
#include "CtrlPulse.h"

// Check is a nonblocking, nonpageable gate. Its caller owns port/link/window,
// fault interrupt and SMMU fencing. It must revoke access on surprise removal.
// Cold: live MSE, BME off, private domain; Master: same generation and BME on;
// Window: stable owned MSE, including while turning bus mastering off.
enum CTRL_CHECK { CtrlCold, CtrlMaster, CtrlWindow };
typedef struct {
    PUCHAR Tcm, Bar0, Elbi;
    RING1_OFFLINE_DOMAIN *Domain;
    const struct RING1_LAYOUT *Layout;
    ULONGLONG Run;
    void *Context;
    BOOLEAN (*Check)(void *, ULONG token, enum CTRL_CHECK);
    PULONG Ltssm; // Separate, read-only WTR0 memory resource.
} CTRL_RESOURCES;

typedef struct {
    ULONG Signature, Version, Bytes, Token, Stage, Status, ConfiguredRings;
    ULONG HostCap, HostReady, Doorbells, IrqSerial, RootPending, EndpointPending;
    ULONG H2dProducer, H2dConsumer, D2hProducer, D2hConsumer;
    ULONG State, Reason, ChannelFault, Committed, ResponseVersion;
    ULONG LastSlot[6], AckSerial, ResultSerial, GuardsChecked, MaskRestored;
} CTRL_RECEIPT;
extern volatile CTRL_RECEIPT gN976nCtrl1;

typedef struct {
    CTRL_RESOURCES R;
    struct RING1_LAYOUT Layout;
    struct CONTROL_CHANNEL Channel;
    PUCHAR Payload;
    KEVENT Work;
    volatile LONG Listening, BadLink, Serial, Issued;
    DECLSPEC_ALIGN(8) volatile LONG64 TxIrqWatermark;
    DECLSPEC_ALIGN(8) volatile LONG64 IrqWatermark;  // serial:32, D2H producer:16
    BOOLEAN LimitProducer;  // sole PASSIVE owner while servicing this snapshot
    USHORT ProducerAtIrq;
    ULONG SavedMask;
    BOOLEAN MaskSaved, Configured;
} CTRL_TRANSPORT;

// One zero-initialized object per fresh, cold-started firmware generation.
// The owner serializes Prepare/Run/Stop with PnP. ISR concurrent only with
// Run: open Listening after prepare, drain via WDF before Stop and unmap.
NTSTATUS CtrlPrepare(CTRL_TRANSPORT *, const CTRL_RESOURCES *);  // BME off
NTSTATUS CtrlRun(CTRL_TRANSPORT *);                              // BME on, PASSIVE
BOOLEAN CtrlIsr(CTRL_TRANSPORT *);                              // true => queue DPC
int CtrlScanVerifyClm(CTRL_TRANSPORT *, ULONGLONG, const UCHAR *, ULONG, const UCHAR digest[32]);
NTSTATUS CtrlRadioMac(CTRL_TRANSPORT *);
NTSTATUS CtrlRadioScan(CTRL_TRANSPORT *);
void CtrlDpc(CTRL_TRANSPORT *);                                 // signal worker
void CtrlDisarm(CTRL_TRANSPORT *);                               // under IRQ lock
NTSTATUS CtrlStop(CTRL_TRANSPORT *);                             // PASSIVE; no free
