/* N976N BCM4375 scan event to WiFiCx. See SOURCES.md and LICENSE-9820.txt. */
#pragma once
#include <ntddk.h>
#include <wdf.h>
#include <netadaptercx.h>
#include <wificx.h>
#include <TlvGeneratorParser.hpp>
#include "EscanBss.h"

struct N976N_CX_BSS_REPORT {
    WDFMEMORY Memory;
    WDFDEVICE Device;
    ULONGLONG Run;
    USHORT SyncId;
};

/* The station worker owns the run, sync ID, and a reference to Device until
   dispatch or cancellation. Frame is the exact CPU-owned event extent.
   Out is set only for a reportable BSS. Its generated TLV owns all bytes.
   Out must be zero-initialized. On cancellation consume it with ScanRun=0. */
_IRQL_requires_(PASSIVE_LEVEL)
NTSTATUS N976nCxBuildBss(WDFDEVICE Device, WDI_PORT_ID Port, TLV_CONTEXT *Tlv,
                        ULONGLONG ScanRun, ULONGLONG EventRun, USHORT SyncId,
                        const UCHAR *Frame, SIZE_T FrameBytes,
                        N976N_ESCAN_RESULT *Decoded, N976N_CX_BSS_REPORT *Out);

/* Consume exactly one pending indication. A stale run drops its buffer. */
_IRQL_requires_(PASSIVE_LEVEL)
VOID N976nCxPublishBss(WDFDEVICE Device, ULONGLONG ScanRun, USHORT SyncId,
                       N976N_CX_BSS_REPORT *Pending);
