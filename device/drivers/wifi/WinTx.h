// SPDX-License-Identifier: MIT
#pragma once
#include <ntddk.h>
#include <wdf.h>
#include <netadaptercx.h>
#ifdef __cplusplus
extern "C" {
#endif
enum WIN_TX_MODE { WinTxDisabled, WinTxOpen, WinTxEapol, WinTxSecure };
typedef void (*WIN_TX_RETIRED)(WDFDEVICE,ULONGLONG,ULONGLONG,const UCHAR *,USHORT);
NTSTATUS N976nTxInitialize(NETADAPTER,WDFDEVICE);
EVT_NET_ADAPTER_CREATE_TXQUEUE N976nTxCreateQueue;
BOOLEAN N976nTxSetPeer(NETADAPTER,ULONGLONG,ULONGLONG,const UCHAR sta[6],const UCHAR peer[6],enum WIN_TX_MODE);
void N976nTxSetObserver(NETADAPTER,WIN_TX_RETIRED);
void N976nTxGatePeer(NETADAPTER,ULONGLONG,ULONGLONG);
void N976nTxClearPeer(NETADAPTER,ULONGLONG,ULONGLONG);
void N976nTxPump(NETADAPTER,ULONGLONG,ULONGLONG);
BOOLEAN N976nTxQuiescent(NETADAPTER,ULONGLONG,ULONGLONG);
#ifdef __cplusplus
}
#endif
