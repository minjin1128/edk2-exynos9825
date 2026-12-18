/* SPDX-License-Identifier: MIT */
#pragma once
#include <wdf.h>
#include "N976nTouchPinInterface.h"

typedef struct {
    WDFIOTARGET Target;
    N976N_TOUCH_PIN_INTERFACE Api;
    ULONGLONG Generation;
} N976N_PIN_CLIENT;
NTSTATUS N976nPinOpen(WDFDEVICE Device,N976N_PIN_CLIENT *Pin);
NTSTATUS N976nPinBegin(N976N_PIN_CLIENT *Pin);
NTSTATUS N976nPinSetGate(N976N_PIN_CLIENT *Pin,N976N_TOUCH_PIN_GATE Gate);
int N976nPinRead(N976N_PIN_CLIENT *Pin,ULONG Offset,ULONG *Value);
VOID N976nPinClose(N976N_PIN_CLIENT *Pin);
