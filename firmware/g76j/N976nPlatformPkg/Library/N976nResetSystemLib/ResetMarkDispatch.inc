/* SPDX-License-Identifier: MIT */
STATIC BOOLEAN
ClaimRuntimeReset (VOID)
{
  // Weak compare/exchange permits a bounded number of exclusive-store retries.
  // A nested call returns on the first observed owner and never waits for it.
  for (UINT32 I = 0; I < 32; ++I) {
    UINT32 Expected = 0;
    if (__atomic_compare_exchange_n (&mRuntimeResetBusy, &Expected, 1, TRUE,
                                     __ATOMIC_ACQUIRE, __ATOMIC_RELAXED)) {
      return TRUE;
    }
    if (Expected != 0) {
      return FALSE;
    }
  }
  return FALSE;
}

VOID EFIAPI
N976nRuntimeReset (EFI_RESET_TYPE ResetType)
{
  if (!ClaimRuntimeReset ()) {
    return;
  }
  PublishResetMark (RM_ENTRY, ResetType);
  switch (ResetType) {
    case EfiResetCold:
    case EfiResetWarm:
    case EfiResetPlatformSpecific:
      // The original board-specific provider maps platform-specific to cold.
      FinalReset (FALSE, TRUE, ResetType);
      break;
    case EfiResetShutdown:
      FinalReset (TRUE, FALSE, ResetType);
      break;
    default:
      break;
  }
  // If a guard declined or the hardware write returned, allow the OS fallback.
  // ENTRY remains the first type; PRE_PMU can record the eventual fallback type.
  __atomic_store_n (&mRuntimeResetBusy, 0, __ATOMIC_RELEASE);
}
