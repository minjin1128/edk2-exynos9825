/* SPDX-License-Identifier: MIT */
// Validate installed EFI address-map coverage and actual page-table protection.
// The reset driver already owns the runtime PMU page; the nine remaining
// pages describe firmware-reserved peripherals. No Wi-Fi PnP resource overlaps
// the TSP0 read-only view of other pads in the same GPIO page.
STATIC BOOLEAN WifiAddressMap (CONST ACPI_MEMORY_SNAPSHOT *S, EFI_MEMORY_ATTRIBUTE_PROTOCOL *Memory) {
  if (!mWifiCaptured || !mWifiAcpiLease.Data.Flags) return TRUE;
  for (UINTN I=0; I<ARRAY_SIZE(mWifiPages); ++I) {
    UINT64 A=mWifiPages[I], Protection=0;
    BOOLEAN Pmu=A==0x15860000U, Found=FALSE;
    for (UINTN O=0; O<S->Bytes; O+=S->Stride) {
      CONST EFI_MEMORY_DESCRIPTOR *D=(CONST VOID *)((CONST UINT8 *)S->Map+O);
      if (D->PhysicalStart>A || ((A-D->PhysicalStart)>>EFI_PAGE_SHIFT)>=D->NumberOfPages) continue;
      if (Found || D->Type!=(Pmu ? EfiMemoryMappedIO : EfiReservedMemoryType) ||
          (D->Attribute & (EFI_MEMORY_UC|EFI_MEMORY_WT|EFI_MEMORY_WB|EFI_MEMORY_WC|EFI_MEMORY_RUNTIME))
            != (EFI_MEMORY_UC | (Pmu ? EFI_MEMORY_RUNTIME : 0))) return FALSE;
      Found=TRUE;
    }
    if (!Found || EFI_ERROR(Memory->GetMemoryAttributes(Memory,A,EFI_PAGE_SIZE,&Protection)) ||
        Protection!=EFI_MEMORY_XP) return FALSE;
  }
  return TRUE;
}
