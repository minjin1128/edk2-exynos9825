// SPDX-License-Identifier: MIT
#pragma once
#include "WdiLife.h"
#ifdef __cplusplus
extern "C" {
#endif
// For lifecycle points in C code; command events retain the request header in C++.
void WdiLifeBoundary(WDFDEVICE device, unsigned step);
void WdiLifeBoundaryResult(WDFDEVICE device, unsigned step, NTSTATUS status);
#ifdef __cplusplus
}
#endif
