/* SPDX-License-Identifier: MIT */
#ifndef N976N_WIFI_LEASE_H
#define N976N_WIFI_LEASE_H
#include <Uefi.h>
#include <Library/BaseLib.h>

#define WIFI_LEASE_MAGIC 0x31484357U
#define WIFI_BAR_GATE 0x31484357U
#define WIFI_VERSION 6U
#define WIFI_STOP_MAX 16U
#define WIFI_SECBAR_STOP 16U
#define WIFI_RETAINED 2U
#define WIFI_FIELDS 25U
STATIC CONST EFI_GUID mWifiLeaseGuid =
  {0x9a17a36e,0x31bb,0x4f77,{0x88,0x05,0x08,0xb7,0x7a,0x6b,0x06,0x37}};
typedef struct {
  UINT32 Magic, Version, Bytes, Flags;
  UINT32 Id, Command, ClassRevision, Subsystem, Ltssm, LinkStatus;
  UINT32 Initial, AfterMux, AfterLane, Stage, Stop, Cleanup;
} WIFI_RECEIPT;
typedef struct {
  WIFI_RECEIPT Data;
  struct { UINT32 Original, Live; } Field[WIFI_FIELDS];
  UINT32 Crc, Inverse;
} N976N_WIFI_LEASE;
STATIC_ASSERT(sizeof(WIFI_RECEIPT)==64 && sizeof(N976N_WIFI_LEASE)==272, "WINCHIP1 retained journal ABI");
#include "WifiFields.h"

enum {
  SecBarComplete=1, SecBarGuard, SecBarLoadFailed, SecBarStoreFailed,
  SecBarBadMask, SecBarSizeOnly, SecBarProbeRefused
};
typedef struct {
  UINT32 Mask[4], Size[2], Value, Valid, Outcome;
  UINT32 ProbeResult, Esr, Far;
  UINT32 RootCommandStatus, EpCommandStatus, PcieDeviceCtlStatusBefore, PcieDeviceCtlStatusAfter;
  UINT32 AerOffset, AerUncorrectableBefore, AerUncorrectableAfter;
  UINT32 AerCorrectableBefore, AerCorrectableAfter, AerRootBefore, AerRootAfter;
  UINT32 RootStatusAfter, LinkStatusAfter;
} WIFI_SECBAR_SAMPLE;
STATIC_ASSERT(OFFSET_OF(WIFI_SECBAR_SAMPLE,Value)==24 && OFFSET_OF(WIFI_SECBAR_SAMPLE,Esr)==40 &&
              OFFSET_OF(WIFI_SECBAR_SAMPLE,Far)==44, "SEC fixed load assembly ABI");
// Only the observed 64-bit, non-prefetchable memory BAR type is supported.
// Return zero for a non-contiguous address mask or an unrepresentable size.
STATIC inline UINT32 WifiSecBarSize (UINT32 Low, UINT32 High) {
  if ((Low & 15U) != 4U || High != MAX_UINT32) return 0;
  UINT32 Mask = Low & ~15U;
  UINT32 Size = 0U - Mask;
  return Size && !(Size & (Size-1)) ? Size : 0;
}



// A same-boot exception or sticky error ends the test in SEC. Only an
// ordinary all-ones returned word on this identified function admits AML.
STATIC inline BOOLEAN WifiNegativeCanaryPassed (CONST WIFI_SECBAR_SAMPLE *S) {
  return S->Outcome==SecBarComplete && S->Valid==0x7ff && S->ProbeResult==1 &&
    S->Value==MAX_UINT32 && !S->Esr && !S->Far &&
    S->Mask[0]==0xffff0004 && S->Mask[1]==MAX_UINT32 &&
    S->Mask[2]==0xffc00004 && S->Mask[3]==MAX_UINT32 &&
    S->Size[0]==0x10000 && S->Size[1]==0x400000 &&
    (S->RootCommandStatus & 0xf900ffffU)==2 && !(S->EpCommandStatus & 0xf900ffffU) &&
    (S->RootStatusAfter & 0xf900ffffU)==2 && ((S->LinkStatusAfter>>16)&0xbff)==0x11 &&
    S->AerOffset==0x100 && !(S->PcieDeviceCtlStatusBefore & 0xf000f) &&
    !(S->PcieDeviceCtlStatusAfter & 0xf000f) &&
    !S->AerUncorrectableBefore && !S->AerUncorrectableAfter &&
    !S->AerCorrectableBefore && !S->AerCorrectableAfter &&
    !(S->AerRootBefore & 0x7fU) && !(S->AerRootAfter & 0x7fU);
}

STATIC inline BOOLEAN WifiLeaseValid (N976N_WIFI_LEASE *L) {
  WIFI_RECEIPT *D = &L->Data;
  if (D->Magic != WIFI_LEASE_MAGIC || D->Version != WIFI_VERSION || D->Bytes != sizeof (*D) ||
      L->Inverse != ~L->Crc || L->Crc != CalculateCrc32 (L, OFFSET_OF (N976N_WIFI_LEASE, Crc))) return FALSE;
  if (!D->Flags) {
    CONST UINT8 *B = (CONST UINT8 *)L;
    if (D->Stop > WIFI_STOP_MAX || D->Stage > 12 || (!D->Stop && (D->Stage || D->Cleanup))) return FALSE;
    if (D->Id) return FALSE;
    for (UINTN I = OFFSET_OF (WIFI_RECEIPT, Command); I < OFFSET_OF (WIFI_RECEIPT, Stage); ++I)
      if (B[I]) return FALSE;
    for (UINTN I = sizeof(*D); I < OFFSET_OF (N976N_WIFI_LEASE, Crc); ++I)
      if (B[I]) return FALSE;
    return TRUE;
  }
  if (D->Flags != WIFI_RETAINED || D->Id != 0x447514E4U || D->Command == MAX_UINT32 ||
      (D->Command & 0xf900ffffU) || D->ClassRevision != 0x02800005U || D->Subsystem != 0x437514E4U ||
      (D->Ltssm & 31) != 0x11 || ((D->LinkStatus >> 16) & 0xBFF) != 0x11 ||
      D->Initial == MAX_UINT32 || D->AfterMux == MAX_UINT32 || D->AfterLane == MAX_UINT32 ||
      (D->AfterMux & 0xf6) != 4 || ((D->Initial ^ D->AfterMux) & 0x1000) ||
      (D->AfterLane & 0x1000) == 0 || ((D->AfterMux ^ D->AfterLane) & 0xfe) ||
      D->Stage != 7 || D->Stop != WIFI_BAR_GATE || D->Cleanup) return FALSE;
  for (UINTN I = 0; I < WIFI_FIELDS; ++I) {
    UINT32 Live = I == 23 ? (D->AfterMux & 0xfe) : mWifiFields[I].Live;
    if (L->Field[I].Live != Live || (L->Field[I].Original & ~mWifiFields[I].Mask)) return FALSE;
  }
  return L->Field[0].Original == 0 && L->Field[1].Original == 0 &&
    L->Field[23].Original == (D->Initial & 0xfe) && L->Field[24].Original == (D->AfterMux & 0x1000);
}
STATIC inline VOID WifiSeal (N976N_WIFI_LEASE *L) {
  L->Data.Magic = WIFI_LEASE_MAGIC;
  L->Data.Version = WIFI_VERSION;
  L->Data.Bytes = sizeof (L->Data);
  L->Crc = CalculateCrc32 (L, OFFSET_OF (N976N_WIFI_LEASE,Crc));
  L->Inverse = ~L->Crc;
}
#endif
