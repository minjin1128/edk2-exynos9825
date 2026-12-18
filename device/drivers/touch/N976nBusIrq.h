/* SPDX-License-Identifier: GPL-2.0-only */
#pragma once
#include <ntddk.h>
#include <wdf.h>
struct _N976N_DEMO_RUNTIME;
NTSTATUS N976nBusIrqPrepare(WDFDEVICE device,WDFCMRESLIST raw,WDFCMRESLIST translated,
                            ULONG index,struct _N976N_DEMO_RUNTIME *runtime);
void N976nBusIrqCancel(struct _N976N_DEMO_RUNTIME *runtime);
void N976nBusIrqAllowCleanup(struct _N976N_DEMO_RUNTIME *runtime);
void N976nBusIrqRelease(struct _N976N_DEMO_RUNTIME *runtime);
