// SPDX-License-Identifier: MIT
#pragma once
#include "FirstLoss.h"

// Save the correlation number before completion. Never access the request,
// buffer or header on the return side of the framework call.
static inline void FlComplete(WIFIREQUEST request, NTSTATUS status, UINT written)
{
    const unsigned serial=FlRequest(request,LossM3Enter,(unsigned)status);
    WifiRequestComplete(request,status,written);
    FlReturned(serial,(unsigned)status);
}
