// SPDX-License-Identifier: MIT
// Host only. Exercise the G76J table builders and AP identity checks.
// The six reports below are synthetic. No address in a report is dereferenced.
#include <stdio.h>
#include <string.h>
#undef NULL  // Base.h defines its own NULL after the host headers.
#include <N976nAcpiPlatform.h>
#include <N976nA55Probe.h>
#include <Library/BaseLib.h>
#include <Library/BaseMemoryLib.h>

#define REQUIRE(expr) do { if (!(expr)) { \
    fprintf(stderr, "line %d failed: %s\n", __LINE__, #expr); return 1; \
} } while (0)

VOID *EFIAPI ZeroMem(VOID *dst, UINTN n) {
  return memset(dst, 0, n);
}
VOID *EFIAPI CopyMem(VOID *dst, CONST VOID *src, UINTN n) {
  return memcpy(dst, src, n);
}
UINT8 EFIAPI CalculateSum8(CONST UINT8 *p, UINTN n) {
  UINT8 total = 0;
  while (n--) total += *p++;
  return total;
}
UINT8 EFIAPI CalculateCheckSum8(CONST UINT8 *p, UINTN n) {
  return (UINT8)-CalculateSum8(p, n);
}

// Model the two memory predicates only. The real identity and publication
// functions, including their error returns, are extracted by reproduce.py.
static UINT64 arena(UINTN i) {
  return 0x95000000ULL + i * 0x10000;
}
static BOOLEAN A55Maps(UINT64 base) {
  for (UINTN i = 0; i < 6; ++i)
    if (base == arena(i)) return TRUE;
  return FALSE;
}
static BOOLEAN A55Contents(UINTN i, UINTN mode) {
  return i < 6 && mode == 1 && mN976nA55ProbeReport.Ap[i].Arena == arena(i);
}
#include "publication.inc"

static const N976N_ACPI_ADMISSION phone = {
  .Magic = N976N_ACPI_ADMISSION_MAGIC, .Version = N976N_ACPI_ABI_VERSION,
  .Size = sizeof(N976N_ACPI_ADMISSION), .Profile = N976N_PLATFORM_PROFILE_PHONE,
  .Admitted = 1, .Checks = N976N_ACPI_ADMISSION_CHECKS,
  .CpuCount = 8, .CpuMpidr = {0, 1, 2, 3, 4, 5, 0x100, 0x101},
  .GicVersion = 2, .GicBase = {0x10101000, 0x10102000, 0x10104000, 0x10106000},
  .GicBytes = {4096, 4096, 8192, 8192}, .GicMaintenanceGsiv = 25,
  .TimerGsiv = {29, 30, 27, 26}, .TimerFlags = {2, 2, 2, 2},
  .CounterFrequency = 26000000
};

static void reports(void) {
  static const UINT64 targets[] = {2, 3, 0x100, 0x101, 4, 5};
  static const UINT64 interfaces[] = {2, 3, 6, 7, 4, 5};
  static const UINT64 mpidr[] = {
    0x81000200, 0x81000300, 0x80000100, 0x80000101, 0x81000400, 0x81000500
  };
  static const UINT64 midr[] = {
    0x411fd050, 0x411fd050, 0x531f0030, 0x531f0030, 0x412fd0a1, 0x412fd0a1
  };
  N976N_A55_PROBE_REPORT r = {
    .Phase = 9, .AttemptedMask = 63, .ParkedMask = 63, .MapMask = 63, .GuardMask = 63,
    .BspMpidr = 0x81000000, .BspMidr = 0x411fd050, .BspEl = 4, .Frequency = 26000000
  };
  for (UINTN i = 0; i < 6; ++i) {
    r.Ap[i].Arena = arena(i);
    r.Ap[i].Entry = (N976N_A55_ENTRY_WITNESS) {
      .Magic = N976N_A55_ENTRY_MAGIC, .Version = N976N_A55_ENTRY_VERSION,
      .Bytes = sizeof(N976N_A55_ENTRY_WITNESS), .ExpectedAffinity = mpidr[i] & 0xffffff,
      .Mpidr = mpidr[i], .Midr = midr[i], .CurrentEl = 4, .CpuOnTarget = targets[i],
      .Cntfrq = r.Frequency, .GicInterface = interfaces[i], .GicTarget = 1ULL << interfaces[i],
      .GicCtlr = 1, .GicPmr = 0xf0, .ReadyDaif = 0x3c0, .Parked = N976N_A55_ENTRY_PARKED
    };
  }
  mN976nA55ProbeReport = r;
}

int main(void) {
  N976N_ACPI_MADT initial, madt;
  N976N_ACPI_PPTT pptt;
  EFI_ACPI_6_5_GENERIC_TIMER_DESCRIPTION_TABLE gtdt;
  REQUIRE(N976nBuildAcpiTables(&phone, &initial, &gtdt) == EFI_SUCCESS);
  REQUIRE(N976nBuildAcpiPptt(0, &initial, &pptt) == EFI_COMPROMISED_DATA);

  // A rejected call may have prepared a prefix. Discard it completely.
  reports();
  mN976nA55ProbeReport.ParkedMask &= ~BIT3;
  madt = initial;
  REQUIRE(N976nA55PublishAcpi(0, &madt) == EFI_NOT_READY);
  reports();
  mN976nA55ProbeReport.Ap[2].Entry.Midr = 0x411fd050;
  madt = initial;
  REQUIRE(N976nA55PublishAcpi(0, &madt) == EFI_SECURITY_VIOLATION);
  reports();
  mN976nA55ProbeReport.Ap[0].Entry.CpuOnTarget = 0x200;
  madt = initial;
  REQUIRE(N976nA55PublishAcpi(0, &madt) == EFI_SECURITY_VIOLATION);

  reports();
  madt = initial;
  REQUIRE(N976nA55PublishAcpi(0, &madt) == EFI_SUCCESS);
  N976N_ACPI_MADT duplicate = madt;
  duplicate.GiccAp[3].MPIDR = duplicate.GiccAp[2].MPIDR;
  duplicate.Header.Header.Checksum = 0;
  duplicate.Header.Header.Checksum = CalculateCheckSum8((UINT8 *)&duplicate, sizeof(duplicate));
  REQUIRE(N976nBuildAcpiPptt(0, &duplicate, &pptt) == EFI_COMPROMISED_DATA);
  REQUIRE(N976nBuildAcpiPptt(0, &madt, &pptt) == EFI_SUCCESS);
  REQUIRE(fwrite(&madt, sizeof(madt), 1, stdout) == 1);
  REQUIRE(fwrite(&pptt, sizeof(pptt), 1, stdout) == 1);
  return 0;
}
