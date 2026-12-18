// SPDX-License-Identifier: MIT
#pragma once
#include <ntddk.h>
#include <wdf.h>
#include "RadioStart.h"
#ifdef __cplusplus
extern "C" {
#endif

typedef void (*WIN_PORT_WORK)(WDFDEVICE, void *, NTSTATUS);
typedef struct {
    NTSTATUS (*OnReady)(WDFDEVICE, ULONGLONG run, const UCHAR mac[6]);
    void (*OnFrame)(WDFDEVICE, ULONGLONG run, BOOLEAN event, const UCHAR *, ULONG);
    unsigned (*OnData)(WDFDEVICE,ULONGLONG run,UCHAR ifId,USHORT flags,const UCHAR *,ULONG);
    void (*OnTick)(WDFDEVICE, ULONGLONG run, ULONGLONG nowMs);
    void (*OnClosing)(WDFDEVICE, ULONGLONG run);
} WIN_PORT_HOOKS;

// Register during DeviceAdd. Joined D0 shutdown runs all accepted callbacks
// once. A failed enqueue retains caller ownership; accepted work runs PASSIVE.
NTSTATUS WinTransportSetHooks(WDFDEVICE,const WIN_PORT_HOOKS *);
NTSTATUS WinTransportQueue(WDFDEVICE,WIN_PORT_WORK,void *);
NTSTATUS WinTransportStation(WDFDEVICE,ULONGLONG *,UCHAR mac[6]);

// Only from the same port's serialized worker. No synchronous command from ISR,
// DPC or physical RX commit callback. OnFrame receives a private transient copy.
NTSTATUS WinTransportScan(WDFDEVICE,ULONGLONG run,USHORT sync);
NTSTATUS WinTransportStopScan(WDFDEVICE,ULONGLONG run,USHORT sync);
NTSTATUS WinTransportSetRadio(WDFDEVICE,BOOLEAN up);
int WinJoinExchange(void *,RADIO_U64,RADIO_U32,const RADIO_U8 *,RADIO_U16,
                    RADIO_U8 *,RADIO_U16,RADIO_U16 *,RADIO_I32 *,RADIO_U64);
int WinTransportExchange(void *,RADIO_U64,RADIO_U32,const RADIO_U8 *,RADIO_U16,
                         RADIO_U8 *,RADIO_U16,RADIO_U16 *,RADIO_I32 *);
int WinTransportSecretExchange(void *,RADIO_U64,RADIO_U32,const RADIO_U8 *,RADIO_U16,
                               RADIO_U8 *,RADIO_U16,RADIO_U16 *,RADIO_I32 *);

// Open accepts a peer already proved by association. Owner must keep its
// context until OnClosing or successful explicit flow delete/drain.
typedef int (*WIN_PORT_ASSOCIATED)(void *,ULONGLONG,ULONGLONG);
int WinTransportFlowOpen(WDFDEVICE,ULONGLONG run,ULONGLONG link,const UCHAR peer[6],
                         void *ctx,WIN_PORT_ASSOCIATED);
int WinTransportFlowSubmit(WDFDEVICE,ULONGLONG run,ULONGLONG link,const UCHAR *,USHORT);
int WinTransportFlowPump(WDFDEVICE,ULONGLONG run,ULONGLONG link);
int WinTransportFlowClose(WDFDEVICE,ULONGLONG run,ULONGLONG link);
// Returns TX_OUTCOME values in TxSta.h. An admitted TX is copied into
// per-port storage until confirmed or fenced; no upper frame pointer is retained.

int WinTransportCutRx(WDFDEVICE,ULONGLONG run,ULONGLONG association);

int WinStationIdle(WDFDEVICE,ULONGLONG,ULONGLONG);
void WinTransportFail(WDFDEVICE,ULONGLONG run);
// Queue callbacks only signal the owning worker. Extra TX passes are PASSIVE.
void WinTransportTxWake(WDFDEVICE,ULONGLONG run);
void N976nWinFastTx(WDFDEVICE,ULONGLONG run);
#ifdef __cplusplus
}
#endif
