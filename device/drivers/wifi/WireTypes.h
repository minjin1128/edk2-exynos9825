// SPDX-License-Identifier: MIT
#ifndef N976N_WIFI_WIRE_TYPES_H
#define N976N_WIFI_WIRE_TYPES_H

#ifdef _KERNEL_MODE
// The WDK supplies its own CRT headers. Use the WDK's fixed-width types so
// that portable code does not mix kernel crtdefs.h with the MSVC user CRT.
#include <ntdef.h>
typedef UINT8 uint8_t;
typedef UINT32 uint32_t;
typedef UINT_PTR uintptr_t;
#else
#include <stddef.h>
#include <stdint.h>
#endif

#endif
