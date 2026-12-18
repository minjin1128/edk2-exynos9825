/* SPDX-License-Identifier: MIT */
#ifndef N976N_WIFI_RETIRE_H
#define N976N_WIFI_RETIRE_H
#include "WifiLease.h"
#include <Library/IoLib.h>

// Only a validated, current-boot journal can be retired. Protect unrelated bits
// and re-read before each write to detect loss of the owned fields.
STATIC BOOLEAN WifiRestoreWord (UINTN A, UINT32 M, UINT32 From, UINT32 To) {
  UINT32 V = MmioRead32 (A);
  if (V == MAX_UINT32 || (V & M) != From) return FALSE;
  MmioWrite32 (A, (V & ~M) | To);
  V = MmioRead32 (A);
  return V != MAX_UINT32 && (V & M) == To;
}
STATIC BOOLEAN WifiRetireRetained (N976N_WIFI_LEASE *L) {
  if (!WifiLeaseValid (L) || L->Data.Flags != WIFI_RETAINED) return FALSE;
  // Observe the rail and sources before touching the local controller.
  for (UINTN I=0; I<WIFI_FIELDS; ++I) {
    UINT32 V=MmioRead32 (mWifiFields[I].Address);
    if (V==MAX_UINT32 || (V&mWifiFields[I].Mask)!=L->Field[I].Live) return FALSE;
  }
  UINT32 Rc=MmioRead32 (0x13F00004U);
  if ((Rc&7) || !WifiRestoreWord (0x13ED002CU,MAX_UINT32,1,0) ||
      !WifiRestoreWord (0x13C40024U,4,4,0)) return FALSE;
  for (INTN I=24; I>=22; --I)
    if (!WifiRestoreWord(mWifiFields[I].Address,mWifiFields[I].Mask,L->Field[I].Live,L->Field[I].Original)) return FALSE;
  if (!WifiRestoreWord(0x10430084U,32,32,0)) return FALSE;
  // Dedicated port standby + reset sequence, before closing the PHY power gate.
  if (!WifiRestoreWord(0x13EF015CU,MAX_UINT32,0x7e,0xfe) ||
      !WifiRestoreWord(0x13EF0080U,MAX_UINT32,0xc0,0xc1) ||
      !WifiRestoreWord(0x13EE0100U,0x40,0,0x40) ||
      !WifiRestoreWord(0x13EE0104U,0x80,0,0x80)) return FALSE;
  if (!WifiRestoreWord(0x13ED01D0U,MAX_UINT32,1,0)) return FALSE;
  for (INTN I=21; I>=0; --I)
    if (!WifiRestoreWord(mWifiFields[I].Address,mWifiFields[I].Mask,I<2?0:L->Field[I].Live,L->Field[I].Original)) return FALSE;
  return TRUE;
}
#endif
