// The port controller and the WiFiCx station share one WDFDEVICE and one D0 owner.
#pragma once
#include <ntddk.h>
#include <wdf.h>
#include <netadaptercx.h>
#include <wificx.h>
#include "WinLink.h"
#ifdef __cplusplus
extern "C" {
#endif
typedef VOID (*CX_WIN_WORK)(WDFDEVICE, PVOID, NTSTATUS);
typedef struct CX_WIN_KEY {
    UCHAR Pairwise, Index, HasRsc, Present, Key[16], Rsc[6];
} CX_WIN_KEY;
typedef struct CX_WIN_PORT {
    NTSTATUS (*Queue)(WDFDEVICE, CX_WIN_WORK, PVOID);
    NTSTATUS (*Station)(WDFDEVICE, ULONGLONG *, UCHAR mac[6]);
    NTSTATUS (*SetRadio)(WDFDEVICE, BOOLEAN);
    NTSTATUS (*Scan)(WDFDEVICE, ULONGLONG, USHORT);
    NTSTATUS (*StopScan)(WDFDEVICE, ULONGLONG, USHORT);
    NTSTATUS (*Connect)(WDFDEVICE, ULONGLONG, ULONGLONG, const struct WIN_LINK_TARGET *);
    NTSTATUS (*Disconnect)(WDFDEVICE, ULONGLONG, ULONGLONG);
    // The owner validates current peer and association, orders EAPOL before keys,
    // and closes the port if applying any member of the validated batch fails.
    NTSTATUS (*Keys)(WDFDEVICE, ULONGLONG, ULONGLONG, const UCHAR peer[6],
                     const CX_WIN_KEY *, ULONG count);
    NTSTATUS (*ConfigureQueues)(WDFDEVICE, ULONGLONG, NETADAPTER);
    PFN_NET_ADAPTER_CREATE_TXQUEUE CreateTx;
    PFN_NET_ADAPTER_CREATE_RXQUEUE CreateRx;
    BOOLEAN PskCcmp;
} CX_WIN_PORT;
NETADAPTER CxWinReferenceAdapter(WDFDEVICE Device); // caller dereferences
NTSTATUS CxWinDeviceInit(PWDFDEVICE_INIT Init);
NTSTATUS CxWinDeviceAdd(WDFDEVICE Device, const CX_WIN_PORT *Port);
// Called once per D0 after real firmware startup, before WiFiCx creates the STA.
NTSTATUS CxWinD0Ready(WDFDEVICE Device, ULONGLONG Run, const UCHAR Mac[6], BOOLEAN SoftwareOn);
VOID CxWinD0Closing(WDFDEVICE Device, ULONGLONG Run);
unsigned CxWinRxResult(WDFDEVICE, ULONGLONG run, ULONGLONG association, const UCHAR *eth, USHORT bytes);
VOID CxWinScanEvent(WDFDEVICE Device, ULONGLONG Run, const UCHAR *CpuFrame, ULONG Length);
VOID CxWinTick(WDFDEVICE Device, ULONGLONG NowMs);
VOID CxWinLinkEvent(WDFDEVICE Device, ULONGLONG Run, ULONGLONG Association,
                    enum WIN_LINK_NOTICE Notice, enum WIN_LINK_RESULT Result,
                    const UCHAR Peer[6], const struct WIN_LINK_ASSOC *Bodies, BOOLEAN reachedIdle);
#ifdef __cplusplus
}
#endif
