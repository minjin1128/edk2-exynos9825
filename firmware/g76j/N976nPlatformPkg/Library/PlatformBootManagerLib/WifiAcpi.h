/* SPDX-License-Identifier: MIT */
#include "WifiRetire.h"
STATIC N976N_WIFI_LEASE mWifiAcpiLease;
STATIC BOOLEAN mWifiCaptured, mWifiFinalized;
STATIC BOOLEAN WifiLoadHob (BOOLEAN Phone) {
  VOID *H = GetFirstGuidHob (&mWifiLeaseGuid);
  if (!Phone) return H==NULL;
  if (mWifiCaptured || mWifiFinalized || H==NULL ||
      GET_GUID_HOB_DATA_SIZE(H)!=sizeof(mWifiAcpiLease) ||
      GetNextGuidHob(&mWifiLeaseGuid,GET_NEXT_HOB(H))!=NULL) return FALSE;
  CopyMem(&mWifiAcpiLease,GET_GUID_HOB_DATA(H),sizeof(mWifiAcpiLease));
  if (!WifiLeaseValid(&mWifiAcpiLease)) return FALSE;
  mWifiCaptured=TRUE;
  return TRUE;
}
BOOLEAN N976nWifiAbandonBeforeOs (VOID) {
  if (mWifiFinalized) return TRUE;
  if (!mWifiCaptured && !WifiLoadHob(FixedPcdGet32(PcdN976nPlatformProfile)==N976N_PLATFORM_PROFILE_PHONE)) return FALSE;
  if (!mWifiCaptured) return TRUE;
  mWifiFinalized=TRUE;
  return !mWifiAcpiLease.Data.Flags || WifiRetireRetained(&mWifiAcpiLease);
}
VOID N976nWifiOsOwnsPort (VOID) { mWifiFinalized=TRUE; }
STATIC BOOLEAN WifiPatchDsdt (UINT8 *Dst, UINTN Bytes) {
  if (N976N_WIFI_ENABLE_OFFSET >= Bytes || Dst[N976N_WIFI_ENABLE_OFFSET] != 0xD7 ||
      N976N_WIFI_DATA_OFFSET + sizeof(WIFI_RECEIPT) > Bytes ||
      N976N_WIFI_JOURNAL_OFFSET + sizeof(mWifiAcpiLease.Field) > Bytes) return FALSE;
  for (UINTN I=0; I<sizeof(WIFI_RECEIPT); ++I)
    if (Dst[N976N_WIFI_DATA_OFFSET+I] != (UINT8)(0x90+I)) return FALSE;
  for (UINTN I=0; I<sizeof(mWifiAcpiLease.Field); ++I)
    if (Dst[N976N_WIFI_JOURNAL_OFFSET+I] != (UINT8)(0x55^I)) return FALSE;
  Dst[N976N_WIFI_ENABLE_OFFSET] = mWifiCaptured && !mWifiFinalized && mWifiAcpiLease.Data.Flags==WIFI_RETAINED ? 1 : 0;
  CopyMem(Dst+N976N_WIFI_DATA_OFFSET, &mWifiAcpiLease.Data, sizeof(WIFI_RECEIPT));
  CopyMem(Dst+N976N_WIFI_JOURNAL_OFFSET, mWifiAcpiLease.Field, sizeof(mWifiAcpiLease.Field));
  return TRUE;
}
