// SPDX-License-Identifier: MIT
#pragma once
#include <ntddk.h>
#include <wdf.h>
#ifdef __cplusplus
extern "C" {
#endif
typedef struct WIN_WIFI_STA_INFO {
    ULONG Signature, Format, Size, Sequence, RunLow, RunHigh, D0ReadyStatus, QueueConfigureStatus;
    ULONG ScanAccepted, ScanBss, ScanTerminal, Associations, LinkState, Profile, PrivacyConfirmed;
    ULONG M3Seen, M4Retired, PtkPresent, GtkMask, DataPortAllowed, RxDataQueued, TxDataRetired;
    ULONG LastLinkFailure, Closing, PortAuthorizedCount;
} WIN_WIFI_STA_INFO;
extern volatile WIN_WIFI_STA_INFO gN976nWifiStaInfo;
NTSTATUS N976nWinBeforeCreate(PWDFDEVICE_INIT Init);
// Call after WinPortInit on the same FDO, before Add returns success.
NTSTATUS N976nWinAfterCreate(WDFDEVICE Device);
#ifdef __cplusplus
}
#endif
