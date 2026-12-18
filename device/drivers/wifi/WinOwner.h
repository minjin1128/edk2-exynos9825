// SPDX-License-Identifier: MIT
#pragma once
#include "WinTransport.h"
#include "CtrlTransport.h"
typedef struct WIN_OWNER WIN_OWNER;
struct WIN_OWNER {
    KSPIN_LOCK Lock;
    KEVENT Started, Published, Wake;
    HANDLE Thread;
    PETHREAD Worker;
    WDFDEVICE Device;
    CTRL_TRANSPORT *Transport;
    PVOID Live;
    LIST_ENTRY Queue;
    ULONG Queued;
    BOOLEAN Ready, Registered;
    UCHAR Mac[6];
    volatile LONG Closing;
    NTSTATUS StartStatus;
    ULONGLONG Run;
    WIN_PORT_HOOKS Hooks;
    WDFWORKITEM FailureWork;
    ULONGLONG FailedRun;
    BOOLEAN ExternalClose, ReportQueued, ReportStarted;
};
NTSTATUS WinExitInit(WIN_OWNER *);
WIN_OWNER *WinPortOwner(WDFDEVICE);
void WinPortFence(WDFDEVICE);
void WinPortInit(WIN_OWNER *, WDFDEVICE);
NTSTATUS WinPortStart(WIN_OWNER *,CTRL_TRANSPORT *);
void WinPortClose(WIN_OWNER *);
void WinPortCloseGate(WIN_OWNER *);
void WinPortScrubFenced(WIN_OWNER *,BOOLEAN);
