/* SPDX-License-Identifier: MIT
 * SEC owns the fixed physical window. BDS validates its full runtime memory
 * descriptor, arms a fresh role-specific nonce and cleans it before Windows.
 * The only retained address below is converted explicitly, separately from
 * the mandatory five-register group. No OS reset-buffer pointer is consumed.
 */
STATIC UINTN mMarkVa;
STATIC UINT64 mFirstEntryNonce;
STATIC BOOLEAN mMarkVaSeen;
STATIC volatile UINT32 mRuntimeResetBusy;

STATIC VOID
ConvertMarkAddress (VOID)
{
  VOID *Ptr = (VOID *)(UINTN)RM_PAGE_BASE;
  mMarkVaSeen = TRUE;
  mMarkVa = 0;
  if (!EFI_ERROR (EfiConvertPointer (0, &Ptr)) && Ptr != NULL &&
      (((UINTN)Ptr & EFI_PAGE_MASK) == 0) &&
      ((UINTN)Ptr <= MAX_UINTN - sizeof (RM_JOURNAL))) {
    mMarkVa = (UINTN)Ptr;
  }
}

STATIC BOOLEAN
PublishResetMark (UINT32 Stage, EFI_RESET_TYPE ResetType)
{
  volatile RM_JOURNAL *Journal;
  if (!mReady || (EfiGoneVirtual () != mMarkVaSeen)) {
    return FALSE;
  }
  Journal = (volatile RM_JOURNAL *)(mMarkVaSeen ? mMarkVa : (UINTN)RM_PAGE_BASE);
  if (Journal == NULL) {
    return FALSE;
  }
  // PRE_PMU may belong to a cold fallback after a declined warm request. Only
  // extend an ENTRY published by this runtime image in this boot/role/nonce.
  RM_RESULT Prior = RmRead (Journal);
  if ((Stage == RM_PRE_PMU && (mFirstEntryNonce == 0 || Prior.Nonce != mFirstEntryNonce)) ||
      !RmCommit (Journal, Stage, (UINT32)ResetType)) {
    return FALSE;
  }
  // WriteBackDataCacheRange uses DC CVAC, then DSB SY for the entire range.
  WriteBackDataCacheRange ((VOID *)(UINTN)Journal, sizeof (*Journal));
  if (Stage == RM_ENTRY) {
    mFirstEntryNonce = Prior.Nonce;
  }
  return TRUE;
}
