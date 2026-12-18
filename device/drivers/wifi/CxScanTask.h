#pragma once
#include "CxEscan.h"

// All calls originate from the same PASSIVE station worker, including timeouts,
// WDI abort and power-down. There must be a run-qualified backend for this FDO.
struct N976N_CX_SCAN_BACKEND {
    PVOID Context;
    // Validate the parsed task constraints before radio writes. Return success
    // only for an accepted scan with posted event credits and this exact sync ID.
    NTSTATUS (*Start)(PVOID, ULONGLONG, USHORT, const WDI_SCAN_PARAMETERS *);
    // A failing stop fences the transport until its next safe generation.
    NTSTATUS (*StopOrFence)(PVOID, ULONGLONG, USHORT);
};
struct N976N_CX_SCAN_TASK {
    WDFDEVICE Device;
    TLV_CONTEXT *Tlv;
    N976N_CX_SCAN_BACKEND Backend;
    ULONGLONG Run, DeadlineMs, FirstPendingMs;
    USHORT SyncId;
    WDI_MESSAGE_HEADER RequestHeader;
    WDFMEMORY Completion;
    LIST_ENTRY Pending;
    SIZE_T PendingBytes, PendingCount;
    BOOLEAN LiveUpdates, Starting, HaveDeferredEnd, DeferredStop;
    NTSTATUS DeferredStatus;
};

// The caller initializes Task to zero, dispatches only WDI_TASK_SCAN here, and
// supplies a finite local timeout when the request leaves the maximum unspecified.
VOID N976nCxBeginScan(N976N_CX_SCAN_TASK *Task, WDFDEVICE Device, WIFIREQUEST Request,
                      TLV_CONTEXT *Tlv, N976N_CX_SCAN_BACKEND Backend,
                      ULONGLONG Run, USHORT SyncId, ULONG DefaultTimeoutMs, ULONGLONG NowMs);
VOID N976nCxScanEvent(N976N_CX_SCAN_TASK *Task, ULONGLONG Run,
                     const UCHAR *CpuEvent, SIZE_T Bytes, ULONGLONG NowMs);
VOID N976nCxScanTick(N976N_CX_SCAN_TASK *Task, ULONGLONG NowMs);
VOID N976nCxCancelScan(N976N_CX_SCAN_TASK *Task, NTSTATUS Reason);
// For WDI_SET_ABORT_TASK, call this after parsing the abort TLV. D0Exit,
// transport loss, and the deadline worker use N976nCxCancelScan directly.
BOOLEAN N976nCxAbortScanRequest(N976N_CX_SCAN_TASK *Task, WDI_PORT_ID Port,
                               NDIS_OID OriginalOid, ULONG OriginalTransaction);
