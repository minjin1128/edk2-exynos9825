/* SPDX-License-Identifier: MIT */
#ifndef N976N_WIFI_BOARD_H
#define N976N_WIFI_BOARD_H
#include <Base.h>

enum {
  WifiBoardInvalidDt = BIT0, WifiBoardWrongPort = BIT1,
  WifiBoardPortResources = BIT2, WifiBoardGpio = BIT3,
  WifiBoardPinState = BIT4, WifiBoardProviders = BIT5,
  WifiBoardPortConflict = BIT6
};

/* Input must be the already bounded, structurally parsed current-boot DT.
   Zero identifies the board resources only; no MMIO access occurs here. */
UINT32 N976nWifi1BoardReasons (CONST VOID *Dt, UINTN Bytes);

#endif
