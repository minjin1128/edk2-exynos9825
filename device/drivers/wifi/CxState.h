#pragma once
#include "CxWin.h"
#include "WdiBoundary.h"
#include "RxFilter.h"
#include "CxStation.h"
#include "CxScanTask.h"
#include "CxRx.h"

// SPDX-License-Identifier: MIT
// One request per preallocated work item. Never share WinThread's queue.
struct STATS_PENDING {
    WDFWORKITEM Work;
    WIFIREQUEST Request;
    ULONGLONG Generation, Start;
    ULONG Serial;
    BOOLEAN Busy;
};

constexpr ULONG WinPoolTag = 'nW9N';
struct WIN_BSS {
    ULONGLONG Seen;
    ULONGLONG SignalRun, Sample100ns;
    LONG RssiDbm;
    UCHAR Ssid[32], Length, Peer[6], Channel;
    USHORT Chanspec, Capability, BeaconPeriod, IeLength;
    UCHAR *Ies;
};
// NetAdapterCx owns the adapter policy. WDI owns the privacy exemptions.
// Only the serial command/receive worker accesses WDI fields and flags.
struct CX_NET_RECEIVE {
    ULONGLONG Run;
    CX_RX_FILTER Policy;
    BOOLEAN Seen;
};
struct WIN_DEV {
    CX_WIN_PORT Port;
    CX_RX_FILTER Filter;
    WDFDEVICE Device;
    KSPIN_LOCK Lock;
    volatile LONG LifeInitialized;
    WDFWORKITEM LifeWork;
    struct { unsigned Port, Transaction; ULONGLONG Association; } LifeOwners[3];
    BOOLEAN LifeActive, LifeDirty, LifeScheduled, LifeLinkActive;
    WDI_LIFE_RECORD Life, LifePending, LifeWriting;
    NETADAPTER Adapter; // cleared by adapter cleanup, reference under Lock before use
    TLV_CONTEXT Tlv;
    ULONGLONG Run, NextAssociation, Association, Observations;
    WDI_PORT_ID PortId;
    BOOLEAN SoftOn, Associated, Authorized, Pairwise;
    UCHAR Mac[6], Peer[6], Channel;
    WIN_LINK_PROFILE Profile;
    USHORT NextScan;
    WDFMEMORY ConnectM4, DisconnectM4, ResetM4, RadioOffM4;
    USHORT DisconnectIndication;
    BOOLEAN AbortConnect, LinkCleanupFailed;
    N976N_CX_SCAN_TASK Scan;
    WIN_BSS Bss[64]; // evict oldest scan entry when full, prefer most recent sample
    CX_NET_RECEIVE NetRx;
    BOOLEAN WdiMaskSeen, WdiListSeen;
    STATS_PENDING Stats[8];
};
WDF_DECLARE_CONTEXT_TYPE_WITH_NAME(WIN_DEV, WinDev)
struct LIFE_REQUEST { unsigned Message, Port, Transaction; ULONGLONG Run; };
LIFE_REQUEST LifeRequest(WIN_DEV *,WIFIREQUEST);
void LifeRequestEvent(WIN_DEV *,unsigned,LIFE_REQUEST,NTSTATUS);
void LifeEvent(WIN_DEV *,unsigned,unsigned,unsigned,unsigned,NTSTATUS,ULONGLONG);
void LifeComplete(WIN_DEV *,WIFIREQUEST,NTSTATUS,UINT);
NTSTATUS CxSetCapabilities(WDFDEVICE, BOOLEAN, BOOLEAN);
VOID CxWinCommand(WDFDEVICE, PVOID, NTSTATUS);
NTSTATUS CxPrepareEnd(WIN_DEV *, const WDI_MESSAGE_HEADER *, WDFMEMORY *);
VOID CxFinishEnd(WIN_DEV *, WDFMEMORY *, USHORT, NTSTATUS);
NTSTATUS CxSend(WIN_DEV *, USHORT, UCHAR *, ULONG, NTSTATUS);
VOID CxApplyRadio(WIN_DEV *,BOOLEAN,WDFMEMORY *);
VOID CxMedia(WIN_DEV *, BOOLEAN);
VOID CxForgetBss(WIN_DEV *);
VOID CxConnectTask(WIN_DEV *, WIFIREQUEST, const WDI_MESSAGE_HEADER *, const UCHAR *, ULONG);
VOID CxDisconnectTask(WIN_DEV *, WIFIREQUEST, const WDI_MESSAGE_HEADER *, USHORT);
NTSTATUS CxWinKeys(WIN_DEV *, BOOLEAN add, const UCHAR *, ULONG);
