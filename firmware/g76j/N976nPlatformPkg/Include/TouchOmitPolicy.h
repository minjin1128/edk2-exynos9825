/* SPDX-License-Identifier: MIT */
#ifndef N976N_TOUCH_OMIT_POLICY_H_
#define N976N_TOUCH_OMIT_POLICY_H_

#include <N976nAcpm.h>
#include <N976nTouchProbe.h>
#include <N976nTouchHandoff.h>
#include <N976nTouchOffline.h>
#include <TouchWarmRails.h>

/* This policy examines frozen records. It never accesses a device or creates
 * a lease. Both the hardware preparation and its ordinary validation keep
 * their original contracts. */
STATIC inline BOOLEAN
TouchOmitZero (CONST VOID *Buffer, UINTN Bytes)
{
  CONST UINT8 *Data = Buffer;
  for (UINTN I = 0; I < Bytes; ++I) {
    if (Data[I] != 0) return FALSE;
  }
  return TRUE;
}

STATIC inline BOOLEAN
TouchOmitUntouched (CONST N976N_TOUCH_SNAPSHOT *T)
{
  return T != NULL && T->Magic == N976N_TOUCH_SNAPSHOT_MAGIC &&
    T->Version == 8 && T->Size == sizeof (*T) &&
    T->Profile == N976N_PLATFORM_PROFILE_PHONE &&
    T->Phase == 1 && T->Reason == 0x700 && T->Checks == 0 &&
    !T->ReadCount && !T->WriteCount && !T->TransactionCount && !T->Quarantined;
}

STATIC inline BOOLEAN
TouchOmitDt (CONST N976N_TOUCH_ADMISSION *A, CONST N976N_TOUCH_SNAPSHOT *T)
{
  return A != NULL && A->Magic == N976N_TOUCH_ADMISSION_MAGIC &&
    A->Version == 1 && A->Size == sizeof (*A) &&
    A->Profile == N976N_PLATFORM_PROFILE_PHONE && A->Reason == 5 &&
    A->Admitted == 0 && A->Checks == 0 &&
    /* Reason 5 precedes publication of every hardware resource. */
    TouchOmitZero (&A->Hsi2c, sizeof (*A) - OFFSET_OF (N976N_TOUCH_ADMISSION, Hsi2c)) &&
    TouchOmitUntouched (T);
}

STATIC inline BOOLEAN
TouchOmitReceiptSafe (UINT32 Reason, CONST N976N_TOUCH_SNAPSHOT *T,
  CONST N976N_ACPM_SNAPSHOT *R)
{
  /* An unsupported panel never entered the PMIC path. A missing receipt
   * represents "not attempted", which grants no hardware ownership. */
  if (Reason == N976N_TOUCH_OFFLINE_PANEL) {
    return R == NULL && TouchOmitUntouched (T);
  }
  if (Reason != N976N_TOUCH_OFFLINE_RAILS || T == NULL || R == NULL) return FALSE;

  /* This branch ran the preliminary touch observation. Any local writes
   * must already have been restored before the power-retain refusal. */
  if (T->Magic != N976N_TOUCH_SNAPSHOT_MAGIC || T->Version != 8 ||
      T->Size != sizeof (*T) || T->Profile != N976N_PLATFORM_PROFILE_PHONE ||
      T->Phase != 8 || !(T->Checks & BIT7) || T->Quarantined || T->CleanupReason ||
      (T->WriteCount && T->RestoreChecks != TOUCH_RESTORE_ALL)) return FALSE;

  if (R->Magic != N976N_ACPM_SNAPSHOT_MAGIC || R->Version != N976N_ACPM_SNAPSHOT_VERSION ||
      R->Size != sizeof (*R) || R->Profile != N976N_PLATFORM_PROFILE_PHONE ||
      R->Phase != 8 || R->PowerMode != 2 || R->ValidValues != 3 ||
      R->RequestCount != R->ResponseCount || R->RetireCheck != ACPM_RETIRE_ALL ||
      !(R->Checks & ACPM_CHECK_RETIRED) || R->Quarantined || R->TransportFailure ||
      R->PowerAttempted || R->PowerChanged) return FALSE;

  /* Partial, conditional and unexpected live regulator settings were
   * observed and left alone. Preserve the original WARM1 fallback. */
  if (R->PowerReason == 0x760)
    return (R->LdoValues & 0xC0C0) && R->RequestCount == 2 && !R->PowerCallbackCount;
  if (R->LdoValues != N976N_TOUCH_WARM_LDOS || R->Reason != R->PowerReason ||
      !EFI_ERROR(R->PowerStatus) || !EFI_ERROR(R->Status) || R->PowerRestoreMask ||
      R->PowerRestoreReason || R->PowerCallbackRetired) return FALSE;
  /* These failures occur before the sensor callback and any power change.
   * An unmatched IPC response, or a callback that left hardware owned,
   * cannot pass this test. */
  if ((R->PowerReason == 0x731 || R->PowerReason == 0x733) && R->RequestCount == 2)
    return !R->PowerCallbackCount && !R->PowerValid;
  if (R->RequestCount != 4 || R->PowerValid != 3) return FALSE;
  if (R->PowerReason == 0x763)
    return !R->PowerCallbackCount && R->PowerEnabled != R->LdoValues;
  return R->PowerReason == 0x734 && R->PowerCallbackCount == 1 &&
    R->PowerEnabled == R->LdoValues && T->Status != EFI_SUCCESS && T->Reason != 0;
}

STATIC inline BOOLEAN
TouchOmitSafe (CONST N976N_TOUCH_ADMISSION *A, CONST N976N_TOUCH_SNAPSHOT *T,
  CONST N976N_ACPM_SNAPSHOT *R, CONST N976N_TOUCH_HANDOFF *Lease)
{
  if (A == NULL || Lease == NULL || !TouchOmitZero (Lease, sizeof (*Lease))) return FALSE;
  if (TouchOmitDt (A, T)) return TouchOmitReceiptSafe (N976N_TOUCH_OFFLINE_PANEL, T, R);
  return A->Magic == N976N_TOUCH_ADMISSION_MAGIC && A->Version == 1 &&
    A->Size == sizeof (*A) && A->Profile == N976N_PLATFORM_PROFILE_PHONE &&
    A->Admitted == 1 && A->Reason == 0 && A->Checks == N976N_TOUCH_ADMISSION_CHECKS &&
    TouchOmitReceiptSafe (N976N_TOUCH_OFFLINE_RAILS, T, R);
}

#endif
