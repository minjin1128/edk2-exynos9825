// SPDX-License-Identifier: MIT
#pragma once
#include <ntddk.h>

typedef enum { PortGeneration, PortEnter, PortExit, PortPowerExit, PortModule, PortFwOpen, PortFwCheck, PortFwHalt, PortFwStart, PortFwClose, PortSmmuCheck, PortCtrlOpen, PortCtrlCheck, PortCtrlOff, PortCtrlEnable, PortCtrlDisable, PortCtrlClose, PortCtrlQuarantine } PORT_METHOD;
typedef NTSTATUS (*PORT_CALL)(void *context, PORT_METHOD method, ULONG cookie, ULONG *reply);

typedef struct _N976N_PORT_LEASE {
    ULONG Cookie;             // Retained even if the acquire or release reply was lost.
    BOOLEAN Active;
    BOOLEAN Quarantined;
    ULONG LastAcquired;
    ULONG LastReleased;
    ULONG LastFenced;         // DEXT after a failed/lost acquire reply.
    ULONG LastAttempt;
    NTSTATUS EnterStatus;
    NTSTATUS ExitStatus;
    ULONG EnterCalls;
    ULONG ExitCalls;
} N976N_PORT_LEASE;

NTSTATUS PortAcquire(N976N_PORT_LEASE *lease, PORT_CALL call, void *context);
NTSTATUS PortRelease(N976N_PORT_LEASE *lease, PORT_CALL call, void *context, PORT_METHOD reason);
