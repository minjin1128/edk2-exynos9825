/* SPDX-License-Identifier: MIT
 * SEC49 exercises the real BdsDxe entry and standard services. There is no
 * Windows service replacement, caller-PC allowlist or simulated arch protocol.
 */
#include <A55Lease.h>
#include <PiDxe.h>
#include <N976nPlatform.h>
#include <N976nBootTiming.h>
#include <N976nBootFiles.h>
#include <N976nWindowsBoot.h>
#include <N976nOsHandoff.h>
#include <N976nHandoffMemory.h>
#include <N976nFramebuffer.h>
#include <N976nGopViewport.h>
#include <N976nUfs.h>
#include <N976nUfsDiag.h>
#include <N976nGpt.h>
#include <N976nUfsBlock.h>
#include <N976nUfsService.h>
#include <N976nUfsFileSystem.h>
#include <N976nBootMedia.h>
#include <N976nUfsImage.h>
#include <N976nAcpiPlatform.h>
#include <N976nA55Probe.h>
#include <N976nHighRam.h>
#include <N976nSystemProbe.h>
#include <N976nSystemVolume.h>
#include <N976nSystemVolumeFixture.h>
#include <N976nPowerOff.h>
#include <N976nBatteryLive.h>
#include <N976nChargeObservation.h>
#include <N976nAdcPreflight.h>
#include <N976nAdcConversion.h>
#include <N976nBatteryProbe.h>
#include "BatteryBus.h"
#include <N976nTouchLease.h>
#include <N976nUartKd.h>
#include <N976nUartDiag.h>
#include <Library/UefiLib.h>
#include <Library/BaseLib.h>
#include <Library/BaseMemoryLib.h>
#include <Library/DebugLib.h>
#include <Library/HobLib.h>
#include <Library/PcdLib.h>
#include <Library/PlatformBootManagerLib.h>
#include <Library/TimerLib.h>
#include <Library/UefiBootServicesTableLib.h>
#include <Library/UefiBootManagerLib.h>
#include <Library/UefiRuntimeServicesTableLib.h>
#include <Protocol/Bds.h>
#include <N976nEbsCheckpoint.h>
#include <N976nSec78DiagnosticMode.h>
#include <Protocol/Capsule.h>
#include <Protocol/Cpu.h>
#include <Protocol/LoadedImage.h>
#include <Protocol/DevicePath.h>
#include <Protocol/GraphicsOutput.h>
#include <Protocol/SimpleTextOut.h>
#include <Protocol/MemoryAttribute.h>
#include <Protocol/Metronome.h>
#include <Protocol/MonotonicCounter.h>
#include <Protocol/RealTimeClock.h>
#include <Protocol/Reset.h>
#include <Protocol/Runtime.h>
#include <Protocol/Security.h>
#include <Protocol/Timer.h>
#include <Protocol/Variable.h>
#include <Protocol/VariableWrite.h>
#include <Protocol/WatchdogTimer.h>

volatile N976N_BDS_REPORT mN976nBdsReport;
STATIC N976N_PLATFORM_HANDOFF mHandoff;
STATIC EFI_MEMORY_ATTRIBUTE_PROTOCOL *mMemoryAttribute;
STATIC EFI_HANDLE mGopHandle;
STATIC EFI_GRAPHICS_OUTPUT_PROTOCOL *mGop;
STATIC N976N_PLATFORM_FB_INFO mMarginFb;
STATIC BOOLEAN mMarginsReady, mMarginsCleared;
STATIC BOOLEAN mTerminalReady;
STATIC volatile UINT64 *mBootTiming;
STATIC BOOLEAN mA55Diagnostic;
STATIC BOOLEAN mChargeDiagnostic;
typedef VOID (EFIAPI *N976N_SCREEN)(UINT64 Event, UINT64 Value);
STATIC N976N_SCREEN mScreen;
STATIC BOOLEAN mChildOwnsDisplay;
#include "BatteryDiagDisplay.inc"

STATIC VOID Screen (UINT64 Event, UINT64 Value)
{
  if (mChildOwnsDisplay) { return; }
  if (mScreen != NULL) { mScreen (Event, Value); }
}

VOID N976nFirmwarePhase (N976N_BAND_PHASE Phase)
{
  if (!mTerminalReady) { Screen (70, Phase); }
}

VOID N976nFirmwareReadProgress (UINT64 Bytes)
{
  /* ChunkLoads counts completed, guard-checked private cache fills. Throttle
   * only this display; never allocate, issue a read, or change a report. */
  STATIC BOOLEAN Armed;
  STATIC UINT64 Frequency, Previous;
  if (mChildOwnsDisplay || mTerminalReady || N976nUfsExecutionActive () ||
      N976nOsHandoffAttempted ()) { return; }
  if (!Armed) {
    Frequency = GetPerformanceCounterProperties (NULL, NULL);
    if (Frequency == 0 || Frequency > 1000000000ULL) { return; }
    Previous = GetPerformanceCounter ();
    Armed = TRUE;
  } else {
    UINT64 Now = GetPerformanceCounter ();
    UINT64 Elapsed = Now - Previous;
    if (Elapsed > MAX_INT64) { Previous = Now; return; }
    if (Elapsed < 2 * Frequency) { return; }
    Previous = Now;
  }
  Screen (65, Bytes);
}

/* Windows receives the complete GOP viewport. Lock raw display callbacks as
 * well, and reopen only if the EFI child returned without attempting EBS. */
VOID N976nChildDisplayTake (VOID)
{
  N976nFirmwarePhase (N976nBandWindowsHandoff);
  Screen (68, 0);
  mChildOwnsDisplay = TRUE;
  MemoryFence ();
}

VOID N976nChildDisplayReturn (VOID)
{
  if (N976nOsHandoffAttempted ()) { return; }
  mChildOwnsDisplay = FALSE;
  MemoryFence ();
  Screen (69, 0);
}

/* FIX1 replaces timing-only display slots with cached EBS checkpoints.
 * The remaining progress, memory, DMA and integrity fields are unchanged. */
VOID N976nSystemScreen (VOID)
{
  if(mChargeDiagnostic) {
    CONST volatile N976N_ADC_CONVERSION_REPORT *R=&mN976nAdcConversionReport;
    UINT64 V[24]={R->Phase,R->Status,R->Reason,R->Channel,R->Issued,R->Irqs,
      R->DataRaw,R->Data12,R->Ack,R->Eoi,R->EoiStatus,R->IrqDisableStatus,
      R->Registered,R->Enabled,R->Disabled,R->Unregistered,R->Retired,R->Restored,
      R->Quarantine,R->Unexpected,R->Pending,R->Active,
      mN976nPowerReport.Phase,mN976nPowerReport.Status};
    for(UINTN I=0;I<ARRAY_SIZE(V);I++)Screen(9+I,V[I]);return;
  }
  if(mN976nBatteryDiagReached) {
    CONST volatile N976N_POWER_DIAG_REPORT *D=&mN976nPowerDiagReport;
    CONST volatile N976N_BATTERY_LIVE_REPORT *L=&mN976nBatteryLiveReport;
    CONST volatile N976N_BAT_BUS_REPORT *F=D->FirstFailure.Reason?&D->FirstFailure:&L->Capture;
    UINT64 V[24]={D->Phase,D->Status,D->Reason,D->Count,D->Complete,D->Restored,
      D->Quarantine,D->AcquireStatus,D->ReleaseStatus,F->Reason,F->FailurePhase,
      F->FirstAddress,F->FirstExpected,F->FirstActual,F->FirstMask,
      D->Gauge[0].ValidMask,D->Charger[0].ValidMask,D->Values[0].SocPermille,
      D->Values[0].VoltageMv,L->Phase,L->Reason,L->Published,
      mN976nPowerReport.Phase,mN976nPowerReport.Status};
    for(UINTN I=0;I<ARRAY_SIZE(V);I++)Screen(9+I,V[I]);return;
  }
  if (mA55Diagnostic) {
    CONST volatile N976N_A55_PROBE_REPORT *R = &mN976nA55ProbeReport;
    UINT64 V[24] = {R->Phase,R->Status,R->Reason,R->AttemptedMask,R->ParkedMask,
      R->MapMask,R->GuardMask,R->Clock.Reason,R->Clock.Hertz,R->Clock.Source,
      R->ClockRaw.Mux1000Before,R->ClockRaw.Mux1008Before,
      R->ClockRaw.Apll100Before,R->ClockRaw.Pll160Before,
      R->Ap[0].SmcReturn,R->Ap[0].Entry.CurrentEl,R->Ap[0].Entry.Sctlr,
      R->Ap[1].SmcReturn,R->Ap[1].Entry.CurrentEl,R->Ap[1].Entry.Sctlr,
      R->Ap[2].SmcReturn,R->Ap[2].Entry.CurrentEl,R->Ap[2].Entry.Sctlr,R->BspMidr};
    for (UINTN I=0; I<ARRAY_SIZE(V); ++I) Screen(9+I,V[I]);
    return;
  }
  UINT64 Values[24] = {
    mN976nWindowsReport.Outcome, mN976nWindowsReport.Status, mN976nOsHandoffReport.Phase,
    mN976nOsHandoffReport.Reason, N976nSec78DiagnosticMode,
    mN976nEbsCheckpointReport.Mark, mN976nOsHandoffReport.BeforeCount,
    mN976nOsHandoffReport.ExitCount,
    mN976nSystemRunReport.Calls, mN976nSystemRunReport.Bytes,
    mN976nSystemRunReport.SdiBytes, mN976nSystemRunReport.WimBytes,
    mN976nEbsCheckpointReport.PauseExit, mN976nEbsCheckpointReport.Count,
    mN976nSystemRunReport.Rejected,
    mN976nOsHandoffReport.Checks, mN976nHandoffMemoryReport.Checks,
    mN976nHighRamReport[2], mN976nUfsReport.Phase, mN976nUfsReport.Status,
    mN976nUfsExitReport.Checks, mN976nEbsCheckpointReport.Seen,
    N976nSystemWindowsProgress (), mN976nOsHandoffReport.FailedCount
  };
  for (UINTN I = 0; I < ARRAY_SIZE (Values); I++) Screen (9 + I, Values[I]);
}

/* Captured RAM/volume progress only; never allocate or touch the controller. */
VOID N976nHighRamScreen (VOID) { N976nSystemScreen (); }

STATIC EFI_STATUS BlackScreen (VOID)
{
  if (mChildOwnsDisplay) { return EFI_ACCESS_DENIED; }
  if (mGop == NULL || !N976nGopViewModeValid (mGop->Mode)) return EFI_SECURITY_VIOLATION;
  return mGop->SetMode (mGop, 0);
}

/* Accepted-EBS final paint may have touched physical pixels below the public
 * view. Use only the pre-admitted cached HOB; no protocol, allocation, timer or
 * Boot Services call is permitted here. The full maintenance view is a no-op. */
VOID N976nClearDisplayMarginsForExit (VOID)
{
  if (mChildOwnsDisplay) { return; }
  if (N976N_GOP_Y_INSET == 0 || !mMarginsReady || mMarginsCleared ||
      !N976nFbInfoValid (&mMarginFb)) return;
  mMarginsCleared = TRUE;
  UINT32 Black = (UINT32)mMarginFb.ReservedByteValue << 24;
  UINTN Pixels = (UINTN)(N976N_GOP_Y_INSET * mMarginFb.PitchBytes / 4);
  volatile UINT32 *Top = (volatile UINT32 *)(UINTN)mMarginFb.Base;
  volatile UINT32 *Bottom = (volatile UINT32 *)(UINTN)
    (mMarginFb.Base + mMarginFb.VisibleBytes - (UINT64)Pixels * 4);
  for (UINTN I = 0; I < Pixels; ++I) { Top[I] = Black; Bottom[I] = Black; }
  __asm__ __volatile__ ("dsb sy" ::: "memory");
}

VOID EFIAPI N976nWindowsScreen (UINT64 Outcome, UINT64 Status, UINT64 Checks)
{
  (VOID)Outcome; (VOID)Status; (VOID)Checks;
  N976nHighRamScreen ();
}
VOID N976nUfsWindowsObserved (VOID)
{
  /* The native observer has recorded its outcome. These values describe live
     storage; absence of a returned child never claims successful retirement. */
  N976nPublishUfsObservation ();
}
STATIC CONST EFI_GUID mProbeVariableGuid =
  {0x76bade54,0xcf8d,0x4289,{0xac,0x02,0xcd,0x23,0x57,0x5a,0x1d,0x31}};
STATIC CHAR16 mProbeVariableName[] = L"N976nSec43BdsProbe";

STATIC BOOLEAN Span (UINT64 Base, UINT64 Size)
{
  return Base != 0 && Size != 0 && ((Base | Size) & 4095) == 0 && Size <= MAX_UINT64 - Base;
}

STATIC BOOLEAN Contains (UINT64 Base, UINT64 Size, UINT64 Address, UINT64 Bytes)
{
  return Address >= Base && Address - Base <= Size && Bytes <= Size - (Address - Base);
}

STATIC BOOLEAN Overlap (UINT64 A, UINT64 An, UINT64 B, UINT64 Bn)
{
  return A < B + Bn && B < A + An;
}

/* Source masking could not be proved. Do not invoke GOP, console, timers,
 * protocols or ordinary shutdown: GOP SetMode restores TPL and can enable IRQs.
 * Static handler/context stay resident; only the admitted raw callback runs. */
__attribute__((noinline, noreturn))
VOID N976nAdcIrqUnsafeStop (EFI_STATUS Status)
{
  DisableInterrupts ();
  mN976nBdsReport.Status=Status;mN976nBdsReport.Stage=8;
  Screen(1,8);Screen(2,Status);N976nSystemScreen();MemoryFence();
  for (;;) { CpuDeadLoop (); }
}

__attribute__((noinline, noreturn))
VOID EFIAPI N976nBdsStop (EFI_STATUS Status)
{
  extern BOOLEAN N976nWifiAbandonBeforeOs (VOID);
  if (!N976nWifiAbandonBeforeOs()) Status=EFI_SECURITY_VIOLATION;
  mN976nBdsReport.Status = Status;
  __asm__ __volatile__ ("mrs %0, sctlr_el1" : "=r" (mN976nBdsReport.Sctlr));
  __asm__ __volatile__ ("mrs %0, mair_el1" : "=r" (mN976nBdsReport.Mair));
  __asm__ __volatile__ ("mrs %0, daif" : "=r" (mN976nBdsReport.Daif));
  DisableInterrupts ();
  Screen (1, mN976nBdsReport.Stage);
  Screen (2, mN976nBdsReport.Status);
  Screen (3, mN976nBdsReport.Checks);
  Screen (4, mN976nBdsReport.ArchMask);
  Screen (8, mN976nBdsReport.Complete);
  MemoryFence ();
  if (mTerminalReady) {
    N976nPreparePowerOff (&mHandoff, (mA55Diagnostic || mChargeDiagnostic) ? N976nUfsUntouched () : N976nUfsShutdownSafe ());
    N976nSystemScreen ();
  }
  /* The terminal marker also commits the final diagnostic rendering. */
  DEBUG ((DEBUG_ERROR, "SEC49 BDS STOP status=%r stage=%Lu checks=%Lx arch=%Lx\n",
          Status, mN976nBdsReport.Stage, mN976nBdsReport.Checks, mN976nBdsReport.ArchMask));
  if (mTerminalReady) {
    N976nPowerOffWait (&mHandoff, (mA55Diagnostic || mChargeDiagnostic) ? N976nUfsUntouched () : N976nUfsShutdownSafe (), BlackScreen, N976nSystemScreen);
  }
  for (;;) { CpuDeadLoop (); }
}

STATIC VOID ReadHandoff (VOID)
{
  VOID *Hob = GetFirstGuidHob (&gN976nPlatformHandoffGuid);
  if (Hob == NULL || GET_GUID_HOB_DATA_SIZE (Hob) != sizeof (mHandoff)) {
    N976nBdsStop (EFI_COMPROMISED_DATA);
  }
  CopyMem (&mHandoff, GET_GUID_HOB_DATA (Hob), sizeof (mHandoff));
  if (mHandoff.Magic != N976N_PLATFORM_HANDOFF_MAGIC ||
      mHandoff.Version != N976N_PLATFORM_ABI_VERSION || mHandoff.Size != sizeof (mHandoff) ||
      mHandoff.Profile != PcdGet32 (PcdN976nPlatformProfile) || mHandoff.Profile > 1 ||
      mHandoff.Reserved != 0 || !Span (mHandoff.FirmwareBase, mHandoff.FirmwareSize) ||
      !Span (mHandoff.HeapBase, mHandoff.HeapSize) || !Span (mHandoff.StackBase, mHandoff.StackSize) ||
      Overlap (mHandoff.FirmwareBase, mHandoff.FirmwareSize, mHandoff.HeapBase, mHandoff.HeapSize) ||
      Overlap (mHandoff.FirmwareBase, mHandoff.FirmwareSize, mHandoff.StackBase, mHandoff.StackSize) ||
      Overlap (mHandoff.HeapBase, mHandoff.HeapSize, mHandoff.StackBase, mHandoff.StackSize) ||
      !Span (mHandoff.ImageBase, mHandoff.ImageSize) || (mHandoff.Screen & 3) != 0 ||
      !Contains (mHandoff.ImageBase, mHandoff.ImageSize, mHandoff.Screen, 4) ||
      !Contains (mHandoff.ImageBase, mHandoff.ImageSize, mHandoff.ReportAddress, 512)) {
    N976nBdsStop (EFI_COMPROMISED_DATA);
  }
  /* The SEC admitted this callback as part of the owned wrapper image. Check
     its current permissions before it becomes an error-reporting path. */
  UINT64 ScreenAttributes, ReportAttributes;
  EFI_STATUS Status = gBS->LocateProtocol (&gEfiMemoryAttributeProtocolGuid, NULL, (VOID **)&mMemoryAttribute);
  if (EFI_ERROR (Status) || mMemoryAttribute == NULL ||
      EFI_ERROR (mMemoryAttribute->GetMemoryAttributes (mMemoryAttribute,
        mHandoff.Screen & ~4095ULL, 4096, &ScreenAttributes)) ||
      EFI_ERROR (mMemoryAttribute->GetMemoryAttributes (mMemoryAttribute,
        mHandoff.ReportAddress, 512, &ReportAttributes)) ||
      (ScreenAttributes & (EFI_MEMORY_RO | EFI_MEMORY_XP | EFI_MEMORY_RP)) != EFI_MEMORY_RO ||
      (ReportAttributes & (EFI_MEMORY_RO | EFI_MEMORY_XP | EFI_MEMORY_RP)) != EFI_MEMORY_XP) {
    N976nBdsStop (EFI_SECURITY_VIOLATION);
  }
  mScreen = (N976N_SCREEN)(UINTN)mHandoff.Screen;
  mN976nBdsReport.Profile = mHandoff.Profile;
  mN976nBdsReport.Checks |= 1;
}

STATIC VOID CheckArch (VOID)
{
  EFI_GUID *Protocols[] = {
    &gEfiSecurityArchProtocolGuid, &gEfiCpuArchProtocolGuid, &gEfiMetronomeArchProtocolGuid,
    &gEfiTimerArchProtocolGuid, &gEfiBdsArchProtocolGuid, &gEfiWatchdogTimerArchProtocolGuid,
    &gEfiRuntimeArchProtocolGuid, &gEfiVariableArchProtocolGuid, &gEfiVariableWriteArchProtocolGuid,
    &gEfiCapsuleArchProtocolGuid, &gEfiMonotonicCounterArchProtocolGuid,
    &gEfiResetArchProtocolGuid, &gEfiRealTimeClockArchProtocolGuid
  };
  VOID *Interface;
  for (UINTN I = 0; I < ARRAY_SIZE (Protocols); I++) {
    Interface = NULL;
    EFI_STATUS Status = gBS->LocateProtocol (Protocols[I], NULL, &Interface);
    /* Variable/reset/etc. architectural protocols legitimately have NULL interfaces. */
    if (EFI_ERROR (Status)) { N976nBdsStop (Status); }
    mN976nBdsReport.ArchMask |= LShiftU64 (1, I);
  }
  mN976nBdsReport.Checks |= 2;
}

STATIC BOOLEAN TableCrc (EFI_TABLE_HEADER *Header, UINT64 Signature, UINTN Size)
{
  UINT8 Copy[512];
  UINT32 Crc;
  if (Header == NULL || Header->Signature != Signature || Header->HeaderSize != Size ||
      Size > sizeof (Copy) || Header->Reserved != 0) { return FALSE; }
  CopyMem (Copy, Header, Size);
  ((EFI_TABLE_HEADER *)Copy)->CRC32 = 0;
  return !EFI_ERROR (gBS->CalculateCrc32 (Copy, Size, &Crc)) && Crc == Header->CRC32;
}

STATIC VOID CheckTables (VOID)
{
  if (gST->BootServices != gBS || gST->RuntimeServices != gRT ||
      !TableCrc (&gST->Hdr, EFI_SYSTEM_TABLE_SIGNATURE, sizeof (*gST)) ||
      !TableCrc (&gBS->Hdr, EFI_BOOT_SERVICES_SIGNATURE, sizeof (*gBS)) ||
      !TableCrc (&gRT->Hdr, EFI_RUNTIME_SERVICES_SIGNATURE, sizeof (*gRT))) {
    N976nBdsStop (EFI_CRC_ERROR);
  }
  mN976nBdsReport.Checks |= 4;
}

STATIC VOID CheckVariables (VOID)
{
  CONST UINT64 Expected[2] = {0x5345433432424453ULL, 0xFEDCBA9876543210ULL};
  UINT64 Actual[2] = {0, 0};
  UINT32 Attributes = 0;
  UINTN Size = sizeof (Actual);
  EFI_STATUS Status = gRT->GetVariable (mProbeVariableName, (EFI_GUID *)&mProbeVariableGuid,
                                      &Attributes, &Size, Actual);
  if (Status != EFI_NOT_FOUND) { mN976nBdsReport.VariableStatus = Status; N976nBdsStop (EFI_COMPROMISED_DATA); }
  Status = gRT->SetVariable (mProbeVariableName, (EFI_GUID *)&mProbeVariableGuid,
                            EFI_VARIABLE_BOOTSERVICE_ACCESS | EFI_VARIABLE_RUNTIME_ACCESS,
                            sizeof (Expected), (VOID *)Expected);
  if (EFI_ERROR (Status)) { mN976nBdsReport.VariableStatus = Status; N976nBdsStop (Status); }
  Size = sizeof (Actual);
  Status = gRT->GetVariable (mProbeVariableName, (EFI_GUID *)&mProbeVariableGuid,
                            &Attributes, &Size, Actual);
  BOOLEAN Valid = !EFI_ERROR (Status) && Size == sizeof (Expected) &&
    Attributes == (EFI_VARIABLE_BOOTSERVICE_ACCESS | EFI_VARIABLE_RUNTIME_ACCESS) &&
    CompareMem (Actual, Expected, sizeof (Expected)) == 0;
  EFI_STATUS Delete = gRT->SetVariable (mProbeVariableName, (EFI_GUID *)&mProbeVariableGuid, 0, 0, NULL);
  if (!Valid || EFI_ERROR (Delete)) {
    mN976nBdsReport.VariableStatus = Valid ? Delete : EFI_COMPROMISED_DATA;
    N976nBdsStop ((EFI_STATUS)mN976nBdsReport.VariableStatus);
  }
  Size = sizeof (Actual);
  Status = gRT->GetVariable (mProbeVariableName, (EFI_GUID *)&mProbeVariableGuid, NULL, &Size, Actual);
  mN976nBdsReport.VariableStatus = Status;
  if (Status != EFI_NOT_FOUND) { N976nBdsStop (EFI_COMPROMISED_DATA); }
  mN976nBdsReport.Checks |= 8;
}

STATIC EFI_STATUS Attributes (UINT64 Address, UINT64 *Value)
{
  return mMemoryAttribute->GetMemoryAttributes (mMemoryAttribute, Address & ~4095ULL, 4096, Value);
}

STATIC VOID CheckMemory (VOID)
{
  EFI_LOADED_IMAGE_PROTOCOL *Loaded = NULL;
  UINT64 StackObject = 0, Code, Data, Stack;
  EFI_STATUS Status = gBS->HandleProtocol (gImageHandle, &gEfiLoadedImageProtocolGuid, (VOID **)&Loaded);
  if (EFI_ERROR (Status) || Loaded == NULL ||
      !Contains (mHandoff.HeapBase, mHandoff.HeapSize, (UINT64)(UINTN)Loaded->ImageBase, Loaded->ImageSize) ||
      !Contains ((UINT64)(UINTN)Loaded->ImageBase, Loaded->ImageSize, (UINT64)(UINTN)CheckMemory, 4) ||
      !Contains ((UINT64)(UINTN)Loaded->ImageBase, Loaded->ImageSize, (UINT64)(UINTN)&mN976nBdsReport, sizeof (mN976nBdsReport)) ||
      !Contains (mHandoff.StackBase, mHandoff.StackSize, (UINT64)(UINTN)&StackObject, sizeof (StackObject))) {
    N976nBdsStop (EFI_COMPROMISED_DATA);
  }
  mN976nBdsReport.ImageBase = (UINT64)(UINTN)Loaded->ImageBase;
  mN976nBdsReport.ImageSize = Loaded->ImageSize;
  Status = gBS->LocateProtocol (&gEfiMemoryAttributeProtocolGuid, NULL, (VOID **)&mMemoryAttribute);
  if (EFI_ERROR (Status) || mMemoryAttribute == NULL) { N976nBdsStop (EFI_UNSUPPORTED); }
  if (EFI_ERROR (Attributes ((UINT64)(UINTN)CheckMemory, &Code)) ||
      EFI_ERROR (Attributes ((UINT64)(UINTN)&mN976nBdsReport, &Data)) ||
      EFI_ERROR (Attributes ((UINT64)(UINTN)&StackObject, &Stack))) { N976nBdsStop (EFI_DEVICE_ERROR); }
  mN976nBdsReport.CodeAttributes = Code;
  mN976nBdsReport.DataAttributes = Data;
  mN976nBdsReport.StackAttributes = Stack;
  if ((Code & (EFI_MEMORY_RO | EFI_MEMORY_XP)) != EFI_MEMORY_RO ||
      (Data & (EFI_MEMORY_RO | EFI_MEMORY_XP)) != EFI_MEMORY_XP ||
      (Stack & (EFI_MEMORY_RO | EFI_MEMORY_XP)) != EFI_MEMORY_XP) {
    N976nBdsStop (EFI_SECURITY_VIOLATION);
  }
  mN976nBdsReport.Checks |= 0x20;
  EFI_PHYSICAL_ADDRESS Page = 0;
  Status = gBS->AllocatePages (AllocateAnyPages, EfiBootServicesData, 1, &Page);
  mN976nBdsReport.MemoryStatus = Status;
  if (EFI_ERROR (Status)) { N976nBdsStop (Status); }
  mN976nBdsReport.AllocationAddress = Page;
  UINT64 PageAttributes = 0;
  BOOLEAN Valid = Contains (mHandoff.HeapBase, mHandoff.HeapSize, Page, 4096) &&
    !EFI_ERROR (Attributes (Page, &PageAttributes)) &&
    (PageAttributes & (EFI_MEMORY_RO | EFI_MEMORY_XP)) == EFI_MEMORY_XP;
  mN976nBdsReport.AllocationAttributes = PageAttributes;
  Status = gBS->FreePages (Page, 1);
  mN976nBdsReport.MemoryStatus = Status;
  if (!Valid || EFI_ERROR (Status)) { N976nBdsStop (EFI_SECURITY_VIOLATION); }
  mN976nBdsReport.Checks |= 0x40;

  /* A code allocation is writable storage until the sealed-image loader has
     validated and published its individual executable sections. */
  Page = 0;
  Status = gBS->AllocatePages (AllocateAnyPages, EfiBootServicesCode, 1, &Page);
  mN976nBdsReport.CodeAllocationStatus = Status;
  if (EFI_ERROR (Status)) { N976nBdsStop (Status); }
  mN976nBdsReport.CodeAllocationAddress = Page;
  PageAttributes = 0;
  Valid = (Page & 4095) == 0 &&
    Contains (mHandoff.HeapBase, mHandoff.HeapSize, Page, 4096) &&
    !EFI_ERROR (Attributes (Page, &PageAttributes)) &&
    (PageAttributes & (EFI_MEMORY_RO | EFI_MEMORY_XP)) == EFI_MEMORY_XP;
  mN976nBdsReport.CodeAllocationAttributes = PageAttributes;
  Status = gBS->FreePages (Page, 1);
  mN976nBdsReport.CodeAllocationStatus = Status;
  if (!Valid || EFI_ERROR (Status)) { N976nBdsStop (EFI_SECURITY_VIOLATION); }
  mN976nBdsReport.Checks |= 0x80;
}

STATIC VOID CheckTimer (VOID)
{
  EFI_EVENT Event = NULL;
  UINT64 Frequency = GetPerformanceCounterProperties (NULL, NULL);
  mN976nBdsReport.Frequency = Frequency;
  if (Frequency == 0 || Frequency > 1000000000ULL) { N976nBdsStop (EFI_DEVICE_ERROR); }
  EFI_STATUS Status = gBS->CreateEvent (EVT_TIMER, TPL_CALLBACK, NULL, NULL, &Event);
  if (EFI_ERROR (Status)) { mN976nBdsReport.TimerStatus = Status; N976nBdsStop (Status); }
  UINT64 Start = GetPerformanceCounter ();
  mN976nBdsReport.CounterStart = Start;
  Status = gBS->SetTimer (Event, TimerRelative, 100000); /* 10ms, actual interrupt-driven event. */
  if (!EFI_ERROR (Status)) {
    Status = EFI_TIMEOUT;
    for (UINTN Poll = 0; Poll < 2000000; Poll++) {
      EFI_STATUS Check = gBS->CheckEvent (Event);
      UINT64 Now = GetPerformanceCounter ();
      mN976nBdsReport.TimerPolls = Poll + 1;
      mN976nBdsReport.CounterEnd = Now;
      if (Check == EFI_SUCCESS) { Status = EFI_SUCCESS; break; }
      if (Check != EFI_NOT_READY) { Status = Check; break; }
      if (Now - Start >= 2 * Frequency) { break; }
      CpuPause ();
    }
  }
  EFI_STATUS Cancel = gBS->SetTimer (Event, TimerCancel, 0);
  EFI_STATUS Close = gBS->CloseEvent (Event);
  if (!EFI_ERROR (Status) && EFI_ERROR (Cancel)) { Status = Cancel; }
  if (!EFI_ERROR (Status) && EFI_ERROR (Close)) { Status = Close; }
  mN976nBdsReport.TimerStatus = Status;
  if (EFI_ERROR (Status) || mN976nBdsReport.CounterEnd <= Start) {
    N976nBdsStop (EFI_ERROR (Status) ? Status : EFI_DEVICE_ERROR);
  }
  mN976nBdsReport.Checks |= 0x10;
}

/* NTDEV's narrow console pattern: publish the actual GOP device path as
 * ConOut, then let standard BDS connect GraphicsConsole/ConSplitter. The boot
 * file self-check is separate; no SoC reset or reference-platform MMIO is used. */
STATIC VOID RegisterConsole (VOID)
{
  EFI_HANDLE *Handles = NULL;
  UINTN Count = 0;
  EFI_STATUS Status = gBS->LocateHandleBuffer (ByProtocol, &gEfiGraphicsOutputProtocolGuid,
                                              NULL, &Count, &Handles);
  if (EFI_ERROR (Status) || Count != 1 || Handles == NULL) {
    if (Handles != NULL) { gBS->FreePool (Handles); }
    mN976nBdsReport.GopStatus = EFI_ERROR (Status) ? Status : EFI_COMPROMISED_DATA;
    N976nBdsStop ((EFI_STATUS)mN976nBdsReport.GopStatus);
  }
  mGopHandle = Handles[0];
  gBS->FreePool (Handles);
  EFI_GRAPHICS_OUTPUT_PROTOCOL *Gop = NULL;
  EFI_DEVICE_PATH_PROTOCOL *Path = NULL;
  Status = gBS->HandleProtocol (mGopHandle, &gEfiGraphicsOutputProtocolGuid, (VOID **)&Gop);
  if (EFI_ERROR (Status) || Gop == NULL || !N976nGopViewModeValid (Gop->Mode)) {
    mN976nBdsReport.GopStatus = EFI_COMPROMISED_DATA; N976nBdsStop (EFI_COMPROMISED_DATA);
  }
  EFI_GRAPHICS_OUTPUT_MODE_INFORMATION *Info = NULL;
  UINTN Size = 0;
  Status = Gop->QueryMode (Gop, 0, &Size, &Info);
  mN976nBdsReport.GopStatus = Status;
  BOOLEAN Valid = !EFI_ERROR (Status) && Info != NULL && Size == sizeof (*Info) &&
    N976nGopViewInfoValid (Info);
  if (Info != NULL && EFI_ERROR (gBS->FreePool (Info))) { Valid = FALSE; }
  if (!Valid) { N976nBdsStop (EFI_COMPROMISED_DATA); }
  VOID *FbHob = GetFirstGuidHob (&gN976nFramebufferHobGuid);
  if (FbHob == NULL || GET_GUID_HOB_DATA_SIZE (FbHob) != sizeof (N976N_PLATFORM_FB_REPORT)) {
    N976nBdsStop (EFI_COMPROMISED_DATA);
  }
  CONST N976N_PLATFORM_FB_REPORT *FbReport = GET_GUID_HOB_DATA (FbHob);
  if (FbReport->Raw[0] != 0xFF || FbReport->Raw[1] != 0 || FbReport->Raw[2] != 0 ||
      FbReport->Raw[31] != 0 || !N976nFbInfoValid (&FbReport->Info)) {
    N976nBdsStop (EFI_COMPROMISED_DATA);
  }
  CopyMem (&mMarginFb, &FbReport->Info, sizeof (mMarginFb));
  mMarginsReady = TRUE;
  mGop = Gop;
  mN976nBdsReport.ConsoleChecks |= 1;
  Status = gBS->HandleProtocol (mGopHandle, &gEfiDevicePathProtocolGuid, (VOID **)&Path);
  if (!EFI_ERROR (Status) && Path != NULL) { Status = EfiBootManagerUpdateConsoleVariable (ConOut, Path, NULL); }
  else if (!EFI_ERROR (Status)) { Status = EFI_COMPROMISED_DATA; }
  mN976nBdsReport.ConsoleStatus = Status;
  if (EFI_ERROR (Status)) { N976nBdsStop (Status); }
}

STATIC VOID CheckConsole (VOID)
{
  EFI_SIMPLE_TEXT_OUTPUT_PROTOCOL *Native = NULL;
  EFI_STATUS Status = gBS->HandleProtocol (mGopHandle, &gEfiSimpleTextOutProtocolGuid, (VOID **)&Native);
  if (EFI_ERROR (Status) || Native == NULL || gST->ConOut == NULL || gST->ConOut->Mode == NULL ||
      gST->ConOut->Mode->Mode < 0 || gST->ConOut->Mode->Mode >= gST->ConOut->Mode->MaxMode) {
    mN976nBdsReport.ConsoleStatus = EFI_NOT_READY; N976nBdsStop (EFI_NOT_READY);
  }
  mN976nBdsReport.ConsoleChecks |= 2;
  Status = gST->ConOut->SetAttribute (gST->ConOut, EFI_WHITE | EFI_BACKGROUND_BLACK);
  if (!EFI_ERROR (Status)) { Status = gST->ConOut->ClearScreen (gST->ConOut); }
  if (!EFI_ERROR (Status)) {
    Status = gST->ConOut->OutputString (gST->ConOut,
      L"\r\n  N976N SEC89 BOOT PERF1 - Standard UEFI\r\n"
      L"  DXE / BDS graphics console connected.\r\n"
      L"  Checking variables, timer and memory protection.\r\n");
  }
  mN976nBdsReport.ConsoleStatus = Status;
  if (EFI_ERROR (Status)) { N976nBdsStop (Status); }
  /* Pixel output is observed independently by the local test and on hardware;
     this bit records the actual standard console call's successful return. */
  mN976nBdsReport.ConsoleChecks |= 4;
  NbpMark(mBootTiming,63);
  /* One summary after console connection, never one repaint per sample. */
  STATIC CONST CHAR16 *Names[]={L"SEC CRC",L"FV CRC",L"relocate/sync",L"SEC/DT plan",
    L"other admission",L"shared DT",L"touch/ACPM",L"display",L"external IVAC",L"HOB/MMU",L"DXE",L"console"};
  Print(L"  BOOT PERF1 elapsed ms (CRC start -> first console):\r\n");
  for (UINTN I=0; I<12; I++) {
    UINT64 Ms;
    if (NbpMilliseconds(mBootTiming,51+(unsigned)I,52+(unsigned)I,&Ms))
      Print(L"  %s=%Lu%s",Names[I],Ms,(I%3==2)?L"\r\n":L"  ");
    else Print(L"  %s=unavailable%s",Names[I],(I%3==2)?L"\r\n":L"  ");
  }
}

VOID EFIAPI PlatformBootManagerBeforeConsole (VOID)
{
  ZeroMem ((VOID *)&mN976nBdsReport, sizeof (mN976nBdsReport));
  mN976nBdsReport.Magic = N976N_BDS_REPORT_MAGIC;
  mN976nBdsReport.Version = N976N_PLATFORM_ABI_VERSION;
  mN976nBdsReport.Size = sizeof (mN976nBdsReport);
  mN976nBdsReport.Stage = 1;
  mN976nBdsReport.Status = EFI_NOT_STARTED;
  ReadHandoff ();
  mBootTiming=(volatile UINT64 *)(UINTN)mHandoff.ReportAddress;
  NbpMark(mBootTiming,62);
  Screen (1, 1);
  N976nFirmwarePhase (N976nBandConsole);
  RegisterConsole ();
}

/* Diagnostic display consumes the validated in-memory SYSTEM identity and
   completed probe report only. It does not obtain a new read capability. */
STATIC EFI_STATUS ShowSystemResult (VOID)
{
  if (mChildOwnsDisplay) { return EFI_ACCESS_DENIED; }
  if(mN976nBatteryDiagReached)return ShowBatteryDiagnostics();
  /* Terminal display must not call readiness predicates or re-read MMIO.
   * Keep the first UART/mux stop after cleanup, instead of erasing its detail. */
  if (mHandoff.Profile == N976N_PLATFORM_PROFILE_PHONE && N976nUartKdReport ()->Phase != 0) {
    CONST N976N_UART_DIAG_CONTEXT Context = {
      mN976nWindowsReport.Outcome, mN976nWindowsReport.Status,
      mN976nWindowsReport.Stage, mN976nWindowsReport.StartCount,
      mN976nAcpiReport.Phase, mN976nOsHandoffReport.BeforeCount, mN976nOsHandoffReport.ExitCount,
      mN976nUfsReport.Phase, mN976nUfsReport.Status, mN976nUfsReport.Restore, mN976nUfsReport.Quarantined
    };
    return N976nShowUartDiagnostics (&Context);
  }
  UINTN Columns = 0, Rows = 0;
  EFI_STATUS Status = gST->ConOut->QueryMode (gST->ConOut,
    (UINTN)gST->ConOut->Mode->Mode, &Columns, &Rows);
  if (EFI_ERROR (Status)) return Status;
  if (Columns < 80 || Rows < 25) return EFI_UNSUPPORTED;
  Status = gST->ConOut->ClearScreen (gST->ConOut);
  if (EFI_ERROR (Status)) return Status;
  Print (L"SEC85: SYSTEM FAT Windows execution result\r\n");
  Print (L"Windows outcome %Lx status %r stage %Lx; start %Lx\r\n",
    mN976nWindowsReport.Outcome, (EFI_STATUS)mN976nWindowsReport.Status,
    mN976nWindowsReport.Stage, mN976nWindowsReport.StartCount);
  Print (L"Volume %r reason %Lx checks %Lx; UFS restore %Lx\r\n",
    (EFI_STATUS)mN976nSystemVolumeReport.Status, mN976nSystemVolumeReport.Reason,
    mN976nSystemVolumeReport.Checks, mN976nUfsReport.Restore);
  Print (L"ACPI phase %Lx status %r reason %Lx checks %Lx\r\n",
    mN976nAcpiReport.Phase, (EFI_STATUS)mN976nAcpiReport.Status,
    mN976nAcpiReport.Reason, mN976nAcpiReport.Checks);
  Print (L"UFS reason %Lx quarantine %Lx; RAM phase %Lx status %r\r\n",
    mN976nUfsReport.Reason, mN976nUfsReport.Quarantined,
    mN976nHighRamReport[0], (EFI_STATUS)mN976nHighRamReport[1]);
  Print (L"Windows reads %Lx bytes %Lx; SDI %Lx WIM %Lx\r\n",
    mN976nSystemRunReport.Calls, mN976nSystemRunReport.Bytes,
    mN976nSystemRunReport.SdiBytes, mN976nSystemRunReport.WimBytes);
  Print (L"Read counters include repeated file extents; not a full-file hash.\r\n");
  Print (L"High CPU reads %Lx bytes %Lx; rejected %Lx\r\n",
    mN976nSystemRunReport.HighCalls, mN976nSystemRunReport.HighBytes,
    mN976nSystemRunReport.Rejected);
  if (mHandoff.Profile == N976N_PLATFORM_PROFILE_QEMU)
    Print (L"QEMU host-file fixture only; physical UFS NOT TESTED.\r\n");
  Print (L"Read-only SYSTEM; no partition writes or completed OS handoff.\r\n"
         L"After safe cleanup: unplug USB/charger and release Power.\r\n"
         L"Safe shutdown: Photo120s or VolumeDown2s then release.\r\n"
         L"If shutdown is refused, diagnostics remain visible; no power request.\r\n");
  return EFI_SUCCESS;
}

/* The report is from the same boot's early SEC, not a live Windows reading. */
#include <N976nGet1.h>
STATIC BOOLEAN ConfirmPllSample (CONST UINT32 Raw[8], UINT32 Khz)
{
  N976N_A55_CLOCK_SAMPLE Sample;
  STATIC_ASSERT(sizeof(Sample)==8*sizeof(UINT32),"PLL report size");
  CopyMem(&Sample,Raw,sizeof(Sample));
  N976N_A55_CLOCK_RESULT Result=N976nA55ClockDecode(&Sample);
  return Result.Reason==N976nA55ClockPll && Result.WithinDtPolicy &&
         Result.Hertz==(UINT64)Khz*1000;
}

STATIC BOOLEAN ConfirmBoost1 (CONST N976N_GET1 *D, CONST N976N_GET1_GATE *G)
{
  return D->Outcome==Get1Matched && !D->Reason && !D->Predicate &&
    G->Stage==StepEnd && G->BoardOk==1 && !G->GateMask && G->PmicRetired==1 &&
    G->ThermalRequests==1 && G->ThermalReplies==1 && G->ThermalRetire==ACPM_RETIRE_ALL &&
    G->TempC>=10 && G->TempC<=65 && G->TmuWord1==((G->TempC<<24)|0x020002U) && !(G->TmuWord2&255) &&
    (G->FvHeader&0xffffff)==0x031302U && G->StartUv==STEP_START_UV && G->TargetUv==STEP_TARGET_UV &&
    D->Requests==2 && D->Responses==2 && D->Retire==ACPM_RETIRE_ALL &&
    G->UpRetire==ACPM_RETIRE_ALL && G->DownRetire==ACPM_RETIRE_ALL &&
    G->UpSequence>=1 && G->UpSequence<=63 && G->DownSequence>=1 && G->DownSequence<=63 &&
    G->UpSequence!=G->DownSequence && D->Sequence==G->DownSequence &&
    D->BeforeKhz==STEP_START_KHZ && D->AfterKhz==STEP_TARGET_KHZ && G->ReturnedKhz==STEP_START_KHZ &&
    ConfirmPllSample(D->RawPllBefore,STEP_START_KHZ) && ConfirmPllSample(D->RawPllAfter,STEP_TARGET_KHZ) &&
    ConfirmPllSample(G->RawPllRestored,STEP_START_KHZ);
}

__attribute__((noinline,noreturn))
STATIC VOID Boost1Hold (CONST N976N_GET1_PHOTO *Photo)
{
  EFI_STATUS Watchdog=gBS->SetWatchdogTimer(0,0,0,NULL);
  gST->ConOut->ClearScreen(gST->ConOut);
  Print(L"SEC90 A55 BOOST1   |   BOOT ONLY   |   HOLD\r\n");
  if (Photo==NULL) {
    Print(L"INVALID REPORT - missing, duplicate, or incompatible HOB\r\n");
  } else {
    CONST N976N_GET1 *D=&Photo->Get;
    CONST N976N_GET1_GATE *G=&Photo->Gate;
    Print(L"%s   stage %u  reason %x  predicate %u\r\n",
      D->Outcome==Get1Refused?L"REFUSED":D->Outcome==Get1Matched?L"INCONSISTENT REPORT":L"UNCONFIRMED",
      G->Stage,D->Reason,D->Predicate);
    Print(L"DT %s   entry mask %x   PMIC retired %u\r\n",G->BoardOk?L"OK":L"FAIL",G->GateMask,G->PmicRetired);
    if (!G->BoardOk) Print(L"DT rule: %a\r\n",G->Rule);
    Print(L"LITTLE %u C   TMU %08x %08x   retire %x\r\n",G->TempC,G->TmuWord1,G->TmuWord2,G->ThermalRetire);
    Print(L"FVMap +%x   header %08x   uV %u / %u\r\n",G->FvBase,G->FvHeader,G->StartUv,G->TargetUv);
    Print(L"PLL before %u   raised %u   restored %u kHz\r\n",D->BeforeKhz,D->AfterKhz,G->ReturnedKhz);
    Print(L"ch0 request %u  reply %u  up/down seq %u/%u\r\n",D->Requests,D->Responses,G->UpSequence,G->DownSequence);
    Print(L"ch0 up/down retire %x/%x   last %x\r\n",G->UpRetire,G->DownRetire,D->Retire);
  }
  Print(L"Watchdog off: %r   |   Photograph this screen.\r\n",Watchdog);
  Print(L"Power-key restart to download mode for BOOT restore.\r\n");
  DisableInterrupts();
  MemoryFence();
  for (;;) __asm__ volatile ("wfi" ::: "memory");
}

__attribute__((noinline))
STATIC VOID Boost1CheckBeforeWindows (VOID)
{
  EFI_GUID Guid=GET1_PHOTO_GUID;
  VOID *Hob=GetFirstGuidHob(&Guid);
  if (!Hob || GET_HOB_LENGTH(Hob)!=sizeof(EFI_HOB_GUID_TYPE)+sizeof(N976N_GET1_PHOTO) ||
      GetNextGuidHob(&Guid,GET_NEXT_HOB(Hob))!=NULL)
    Boost1Hold(NULL);
  N976N_GET1_PHOTO Photo;
  CopyMem(&Photo,GET_GUID_HOB_DATA(Hob),sizeof(Photo));
  CONST N976N_GET1 *D=&Photo.Get;
  CONST N976N_GET1_GATE *G=&Photo.Gate;
  if (D->Magic!=GET1_MAGIC || D->Version!=3 || D->Bytes!=sizeof(*D) ||
      G->Rule[sizeof(G->Rule)-1] || G->ObservedText[sizeof(G->ObservedText)-1])
    Boost1Hold(NULL);
  if (!ConfirmBoost1(D,G) || EFI_ERROR(A55LeasePublish(&Photo))) Boost1Hold(&Photo);
  Print(L"SEC90 BOOST1  %u / %u / %u kHz   MATCH + RESTORED   |   Windows\r\n",
        D->BeforeKhz,D->AfterKhz,G->ReturnedKhz);
}

STATIC VOID A55Show (VOID)
{
  STATIC CONST UINT8 Physical[] = {2, 3, 6, 7, 4, 5};
  CONST volatile N976N_A55_PROBE_REPORT *R=&mN976nA55ProbeReport;
  gST->ConOut->ClearScreen(gST->ConOut);
  Print(L"N976N M4 WIN7 ORDER | Windows parking handoff\r\n");
  Print(L"Phase %Lu status %016Lx reason %Lx\r\n",R->Phase,R->Status,R->Reason);
  Print(L"Attempted / validated %Lx / %Lx | mapping / guards %Lx / %Lx\r\n",
        R->AttemptedMask,R->ParkedMask,R->MapMask,R->GuardMask);
  for (UINTN I=0; I<ARRAY_SIZE(R->Ap); ++I) {
    CONST volatile N976N_A55_AP_REPORT *A=&R->Ap[I];
    Print(L"CPU%u UID%u  SMC %Lx  ready %u  MPIDR %Lx  MIDR %Lx\r\n", (UINT32)Physical[I], (UINT32)I+1,
          A->SmcReturn,(UINT32)((R->ParkedMask>>I)&1),A->Entry.Mpidr,A->Entry.Midr);
    if (Physical[I]>=4) {
      Print(L"  witness %Lx  status %Lx  GIC %Lu  wait %Lu us\r\n",
            A->Entry.Parked,A->Entry.Status,A->Entry.GicInterface,A->WaitUs);
    }
  }
  if (R->Phase >= 3 && R->Phase < 3 + ARRAY_SIZE(Physical)) { Screen (66, Physical[R->Phase - 3]); }
  else { N976nFirmwarePhase (N976nBandA55); }
  N976nSystemScreen();
}

__attribute__((noinline))
VOID N976nA55DiagnosticComplete(EFI_STATUS Status)
{
  /* A unique observation boundary for generic QEMU; no synthetic hardware PASS. */
  DEBUG((DEBUG_ERROR,"SEC88 SMP2 COMPLETE status=%r reason=%Lx\n",Status,mN976nA55ProbeReport.Reason));
  MemoryFence();
}

#include <ResetMarkJournal.h>
/* Copyright (c) 2006 - 2008, Intel Corporation. All rights reserved.
 * SPDX-License-Identifier: BSD-2-Clause-Patent
 * Source: EDK2 GraphicsConsoleDxe/LaffStd.c */
STATIC CONST UINT8 mRmPhotoGlyph[][19] = {
  {0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00},
  {0x00,0x00,0x00,0x18,0x3C,0x3C,0x3C,0x18,0x18,0x18,0x18,0x18,0x00,0x18,0x18,0x00,0x00,0x00,0x00},
  {0x00,0x00,0x00,0x6C,0x6C,0x6C,0x28,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00},
  {0x00,0x00,0x00,0x00,0x6C,0x6C,0x6C,0xFE,0x6C,0x6C,0x6C,0xFE,0x6C,0x6C,0x6C,0x00,0x00,0x00,0x00},
  {0x00,0x00,0x18,0x18,0x7C,0xC6,0xC6,0x60,0x38,0x0C,0x06,0xC6,0xC6,0x7C,0x18,0x18,0x00,0x00,0x00},
  {0x00,0x00,0x00,0xC6,0xC6,0x0C,0x0C,0x18,0x18,0x30,0x30,0x60,0x60,0xC6,0xC6,0x00,0x00,0x00,0x00},
  {0x00,0x00,0x00,0x78,0xCC,0xCC,0xCC,0x78,0x76,0xDC,0xCC,0xCC,0xCC,0xCC,0x76,0x00,0x00,0x00,0x00},
  {0x00,0x00,0x18,0x18,0x18,0x30,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00},
  {0x00,0x00,0x00,0x06,0x0C,0x0C,0x18,0x18,0x18,0x18,0x18,0x18,0x0C,0x0C,0x06,0x00,0x00,0x00,0x00},
  {0x00,0x00,0x00,0xC0,0x60,0x60,0x30,0x30,0x30,0x30,0x30,0x30,0x60,0x60,0xC0,0x00,0x00,0x00,0x00},
  {0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x6C,0x38,0xFE,0x38,0x6C,0x00,0x00,0x00,0x00,0x00,0x00,0x00},
  {0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x18,0x18,0x7E,0x18,0x18,0x00,0x00,0x00,0x00,0x00,0x00,0x00},
  {0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x18,0x18,0x18,0x30,0x00,0x00,0x00,0x00},
  {0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x7E,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00},
  {0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x18,0x18,0x00,0x00,0x00,0x00,0x00},
  {0x00,0x00,0x00,0x06,0x06,0x0C,0x0C,0x18,0x18,0x30,0x30,0x60,0x60,0xC0,0xC0,0x00,0x00,0x00,0x00},
  {0x00,0x00,0x00,0x38,0x6C,0xC6,0xC6,0xC6,0xD6,0xD6,0xC6,0xC6,0xC6,0x6C,0x38,0x00,0x00,0x00,0x00},
  {0x00,0x00,0x00,0x18,0x38,0x78,0x18,0x18,0x18,0x18,0x18,0x18,0x18,0x18,0x7E,0x00,0x00,0x00,0x00},
  {0x00,0x00,0x00,0x7C,0xC6,0x06,0x06,0x06,0x0C,0x18,0x30,0x60,0xC0,0xC2,0xFE,0x00,0x00,0x00,0x00},
  {0x00,0x00,0x00,0x7C,0xC6,0x06,0x06,0x06,0x3C,0x06,0x06,0x06,0x06,0xC6,0x7C,0x00,0x00,0x00,0x00},
  {0x00,0x00,0x00,0x1C,0x1C,0x3C,0x3C,0x6C,0x6C,0xCC,0xFE,0x0C,0x0C,0x0C,0x1E,0x00,0x00,0x00,0x00},
  {0x00,0x00,0x00,0xFE,0xC0,0xC0,0xC0,0xC0,0xFC,0x06,0x06,0x06,0x06,0xC6,0x7C,0x00,0x00,0x00,0x00},
  {0x00,0x00,0x00,0x3C,0x60,0xC0,0xC0,0xC0,0xFC,0xC6,0xC6,0xC6,0xC6,0xC6,0x7C,0x00,0x00,0x00,0x00},
  {0x00,0x00,0x00,0xFE,0xC6,0x06,0x06,0x06,0x0C,0x18,0x18,0x18,0x18,0x18,0x18,0x00,0x00,0x00,0x00},
  {0x00,0x00,0x00,0x7C,0xC6,0xC6,0xC6,0xC6,0x7C,0xC6,0xC6,0xC6,0xC6,0xC6,0x7C,0x00,0x00,0x00,0x00},
  {0x00,0x00,0x00,0x7C,0xC6,0xC6,0xC6,0xC6,0x7E,0x06,0x06,0x06,0x06,0x0C,0x78,0x00,0x00,0x00,0x00},
  {0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x18,0x18,0x00,0x00,0x00,0x18,0x18,0x00,0x00,0x00,0x00,0x00},
  {0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x18,0x18,0x00,0x00,0x00,0x18,0x18,0x30,0x00,0x00,0x00,0x00},
  {0x00,0x00,0x00,0x00,0x06,0x0C,0x18,0x30,0x60,0xC0,0x60,0x30,0x18,0x0C,0x06,0x00,0x00,0x00,0x00},
  {0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0xFE,0x00,0x00,0xFE,0x00,0x00,0x00,0x00,0x00,0x00,0x00},
  {0x00,0x00,0x00,0x00,0xC0,0x60,0x30,0x18,0x0C,0x06,0x0C,0x18,0x30,0x60,0xC0,0x00,0x00,0x00,0x00},
  {0x00,0x00,0x00,0x7C,0xC6,0xC6,0x0C,0x0C,0x18,0x18,0x18,0x00,0x00,0x18,0x18,0x00,0x00,0x00,0x00},
  {0x00,0x00,0x00,0x00,0x7C,0xC6,0xC6,0xC6,0xDE,0xDE,0xDE,0xDC,0xC0,0xC0,0x7E,0x00,0x00,0x00,0x00},
  {0x00,0x00,0x00,0x10,0x38,0x6C,0xC6,0xC6,0xC6,0xFE,0xC6,0xC6,0xC6,0xC6,0xC6,0x00,0x00,0x00,0x00},
  {0x00,0x00,0x00,0xFC,0x66,0x66,0x66,0x66,0x7C,0x66,0x66,0x66,0x66,0x66,0xFC,0x00,0x00,0x00,0x00},
  {0x00,0x00,0x00,0x3C,0x66,0xC2,0xC0,0xC0,0xC0,0xC0,0xC0,0xC0,0xC2,0x66,0x3C,0x00,0x00,0x00,0x00},
  {0x00,0x00,0x00,0xF8,0x6C,0x66,0x66,0x66,0x66,0x66,0x66,0x66,0x66,0x6C,0xF8,0x00,0x00,0x00,0x00},
  {0x00,0x00,0x00,0xFE,0x66,0x62,0x60,0x68,0x78,0x68,0x60,0x60,0x62,0x66,0xFE,0x00,0x00,0x00,0x00},
  {0x00,0x00,0x00,0xFE,0x66,0x62,0x60,0x64,0x7C,0x64,0x60,0x60,0x60,0x60,0xF0,0x00,0x00,0x00,0x00},
  {0x00,0x00,0x00,0x3C,0x66,0xC2,0xC0,0xC0,0xC0,0xDE,0xC6,0xC6,0xC6,0x66,0x3C,0x00,0x00,0x00,0x00},
  {0x00,0x00,0x00,0xC6,0xC6,0xC6,0xC6,0xC6,0xFE,0xC6,0xC6,0xC6,0xC6,0xC6,0xC6,0x00,0x00,0x00,0x00},
  {0x00,0x00,0x00,0xFC,0x30,0x30,0x30,0x30,0x30,0x30,0x30,0x30,0x30,0x30,0xFC,0x00,0x00,0x00,0x00},
  {0x00,0x00,0x00,0x1E,0x0C,0x0C,0x0C,0x0C,0x0C,0x0C,0x0C,0x0C,0xCC,0xCC,0x78,0x00,0x00,0x00,0x00},
  {0x00,0x00,0x00,0xE6,0x66,0x6C,0x6C,0x78,0x70,0x78,0x6C,0x6C,0x66,0x66,0xE6,0x00,0x00,0x00,0x00},
  {0x00,0x00,0x00,0xF0,0x60,0x60,0x60,0x60,0x60,0x60,0x60,0x60,0x62,0x66,0xFE,0x00,0x00,0x00,0x00},
  {0x00,0x00,0x00,0xC6,0xEE,0xEE,0xFE,0xFE,0xD6,0xC6,0xC6,0xC6,0xC6,0xC6,0xC6,0x00,0x00,0x00,0x00},
  {0x00,0x00,0x00,0xC6,0xE6,0xF6,0xF6,0xF6,0xDE,0xCE,0xCE,0xC6,0xC6,0xC6,0xC6,0x00,0x00,0x00,0x00},
  {0x00,0x00,0x00,0x7C,0xC6,0xC6,0xC6,0xC6,0xC6,0xC6,0xC6,0xC6,0xC6,0xC6,0x7C,0x00,0x00,0x00,0x00},
  {0x00,0x00,0x00,0xFC,0x66,0x66,0x66,0x66,0x66,0x7C,0x60,0x60,0x60,0x60,0xF0,0x00,0x00,0x00,0x00},
  {0x00,0x00,0x00,0x7C,0xC6,0xC6,0xC6,0xC6,0xC6,0xC6,0xC6,0xC6,0xD6,0xD6,0x7C,0x1C,0x0E,0x00,0x00},
  {0x00,0x00,0x00,0xFC,0x66,0x66,0x66,0x66,0x7C,0x78,0x6C,0x6C,0x66,0x66,0xE6,0x00,0x00,0x00,0x00},
  {0x00,0x00,0x00,0x7C,0xC6,0xC6,0xC6,0x60,0x38,0x0C,0x06,0x06,0xC6,0xC6,0x7C,0x00,0x00,0x00,0x00},
  {0x00,0x00,0x00,0xFC,0xFC,0xB4,0x30,0x30,0x30,0x30,0x30,0x30,0x30,0x30,0x78,0x00,0x00,0x00,0x00},
  {0x00,0x00,0x00,0xC6,0xC6,0xC6,0xC6,0xC6,0xC6,0xC6,0xC6,0xC6,0xC6,0xC6,0x7C,0x00,0x00,0x00,0x00},
  {0x00,0x00,0x00,0xC6,0xC6,0xC6,0xC6,0xC6,0xC6,0xC6,0xC6,0xC6,0x6C,0x38,0x10,0x00,0x00,0x00,0x00},
  {0x00,0x00,0x00,0xC6,0xC6,0xC6,0xC6,0xC6,0xC6,0xD6,0xD6,0xD6,0xFE,0x6C,0x6C,0x00,0x00,0x00,0x00},
  {0x00,0x00,0x00,0xC6,0xC6,0xC6,0x6C,0x6C,0x38,0x6C,0x6C,0xC6,0xC6,0xC6,0xC6,0x00,0x00,0x00,0x00},
  {0x00,0x00,0x00,0xCC,0xCC,0xCC,0xCC,0xCC,0x78,0x30,0x30,0x30,0x30,0x30,0x78,0x00,0x00,0x00,0x00},
  {0x00,0x00,0x00,0xFE,0xC6,0x86,0x0C,0x0C,0x18,0x30,0x60,0xC0,0xC2,0xC6,0xFE,0x00,0x00,0x00,0x00},
};
/* Preboot camera output. No console mode change or raw framebuffer access. */
#define RM_PHOTO_WIDTH  1440
#define RM_PHOTO_HEIGHT 3040
#define RM_PHOTO_STRIPE_PIXELS (19U * 8U * 8U * 8U)

STATIC CONST EFI_GRAPHICS_OUTPUT_BLT_PIXEL mRmBlack = {0,0,0,0};
STATIC CONST EFI_GRAPHICS_OUTPUT_BLT_PIXEL mRmWhite = {255,255,255,0};
STATIC CONST EFI_GRAPHICS_OUTPUT_BLT_PIXEL mRmLabel = {230,210,176,0};
STATIC CONST EFI_GRAPHICS_OUTPUT_BLT_PIXEL mRmState = {136,231,255,0};

STATIC VOID RmPhotoHex (CHAR8 *Out, UINT64 Value, UINTN Digits, BOOLEAN Group)
{
  STATIC CONST CHAR8 Hex[] = "0123456789ABCDEF";
  for (UINTN I=0; I<Digits; ++I) {
    if (Group && I && I%4==0) *Out++ = ' ';
    *Out++ = Hex[(Value >> (4*(Digits-1-I))) & 15];
  }
  *Out = 0;
}

STATIC BOOLEAN RmPhotoLine (EFI_GRAPHICS_OUTPUT_PROTOCOL *Gop,
  EFI_GRAPHICS_OUTPUT_BLT_PIXEL *Stripe, CONST CHAR8 *Text, UINTN Scale,
  UINTN X, UINTN Y, EFI_GRAPHICS_OUTPUT_BLT_PIXEL Ink)
{
  UINTN Count = 0;
  while (Text[Count]) {
    if (Count >= 28 || Text[Count] < ' ' || Text[Count] > 'Z') return FALSE;
    ++Count;
  }
  if (!Scale || Scale > 8 || !Count) return FALSE;
  UINTN Width = Count * 8 * Scale;
  if (Width * Scale > RM_PHOTO_STRIPE_PIXELS || Width > RM_PHOTO_WIDTH ||
      X > RM_PHOTO_WIDTH - Width || Y > RM_PHOTO_HEIGHT - 19 * Scale) return FALSE;
  for (UINTN Row=0; Row<19; ++Row) {
    BOOLEAN Visible = FALSE;
    for (UINTN Col=0; Col<Count; ++Col) {
      UINT8 Bits = mRmPhotoGlyph[(UINTN)(Text[Col]-' ')][Row];
      if (Bits) Visible = TRUE;
      for (UINTN Bit=0; Bit<8; ++Bit) {
        EFI_GRAPHICS_OUTPUT_BLT_PIXEL Pixel = (Bits & (0x80U >> Bit)) ? Ink : mRmBlack;
        UINTN Start = (Col * 8 + Bit) * Scale;
        for (UINTN I=0; I<Scale; ++I) Stripe[Start + I] = Pixel;
      }
    }
    if (!Visible) continue;
    for (UINTN Copy=1; Copy<Scale; ++Copy)
      CopyMem(Stripe + Copy*Width, Stripe, Width*sizeof(*Stripe));
    if (EFI_ERROR(Gop->Blt(Gop, Stripe, EfiBltBufferToVideo, 0, 0, X, Y + Row*Scale,
                           Width, Scale, Width*sizeof(*Stripe)))) return FALSE;
  }
  return TRUE;
}

/* The role is compiled into the two role-specific BDS executables. */
__attribute__((noinline))
BOOLEAN EFIAPI N976nResetPhoto (EFI_GRAPHICS_OUTPUT_PROTOCOL *Gop,
  CONST RM_RESULT *Prev, UINT64 CurrentId, EFI_GRAPHICS_OUTPUT_BLT_PIXEL *Stripe)
{
  STATIC CONST CHAR8 *CONST States[] = {
    "ARM ONLY", "ENTRY ONLY", "ENTRY + PRE-PMU", "NO VALID RECORD", "TORN RECORD"
  };
  if (!Gop || !Gop->Blt || !Gop->Mode || !Gop->Mode->Info || !Stripe || !Prev ||
      Prev->State > RM_TORN || Prev->Role > 2 ||
      Gop->Mode->Info->HorizontalResolution != RM_PHOTO_WIDTH ||
      Gop->Mode->Info->VerticalResolution != RM_PHOTO_HEIGHT) return FALSE;
  EFI_GRAPHICS_OUTPUT_BLT_PIXEL Black = mRmBlack;
  if (EFI_ERROR(Gop->Blt(Gop, &Black, EfiBltVideoFill, 0, 0, 0, 0,
                         RM_PHOTO_WIDTH, RM_PHOTO_HEIGHT, 0))) return FALSE;
  CHAR8 PreviousId[20] = "--", NextId[20], First[9] = "--", Final[9] = "--";
  if (Prev->Role != 0) {
    RmPhotoHex(PreviousId, Prev->Nonce, 16, TRUE);
    if (Prev->State == RM_ENTRY || Prev->State == RM_PRE_PMU)
      RmPhotoHex(First, Prev->ResetType, 8, FALSE);
    if (Prev->State == RM_PRE_PMU) RmPhotoHex(Final, Prev->FinalType, 8, FALSE);
  }
  RmPhotoHex(NextId, CurrentId, 16, TRUE);
  CONST CHAR8 *Previous = Prev->Role == 1 ? "PREVIOUS / CONTROL" :
                          Prev->Role == 2 ? "PREVIOUS / M4" : "PREVIOUS";
  CONST CHAR8 *Current = RM_ROLE == 1 ? "CURRENT ID / CONTROL" : "CURRENT ID / M4 7C G76J";
  return RmPhotoLine(Gop, Stripe, "RESETMARK1",        5, 112, 300, mRmLabel) &&
         RmPhotoLine(Gop, Stripe, Previous,            5, 112, 565, mRmLabel) &&
         RmPhotoLine(Gop, Stripe, States[Prev->State], 8, 112, 690, mRmState) &&
         RmPhotoLine(Gop, Stripe, "PREVIOUS ID",       5, 112, 990, mRmLabel) &&
         RmPhotoLine(Gop, Stripe, PreviousId,          8, 112,1110, mRmWhite) &&
         RmPhotoLine(Gop, Stripe, "FIRST EFI TYPE",    4, 112,1460, mRmLabel) &&
         RmPhotoLine(Gop, Stripe, First,               5, 760,1450, mRmWhite) &&
         RmPhotoLine(Gop, Stripe, "FINAL EFI TYPE",    4, 112,1590, mRmLabel) &&
         RmPhotoLine(Gop, Stripe, Final,               5, 760,1580, mRmWhite) &&
         RmPhotoLine(Gop, Stripe, Current,             5, 112,1940, mRmLabel) &&
         RmPhotoLine(Gop, Stripe, NextId,              8, 112,2060, mRmWhite) &&
         RmPhotoLine(Gop, Stripe, "WINDOWS IN 20 SEC", 4, 112,2460, mRmLabel);
}
/* The display belongs to firmware here, before bootmgfw and ExitBootServices. */
STATIC BOOLEAN RmMapHasJournal (CONST UINT8 *Map, UINTN Bytes, UINTN Stride)
{
  if (!Map || Stride < sizeof(EFI_MEMORY_DESCRIPTOR) || (Stride & 7) || Bytes % Stride)
    return FALSE;
  UINT32 Count = 0;
  for (UINTN I = 0; I < Bytes; I += Stride) {
    CONST EFI_MEMORY_DESCRIPTOR *D = (CONST VOID *)(Map + I);
    if (!D->NumberOfPages || D->NumberOfPages > (MAX_UINT64-D->PhysicalStart)/4096)
      return FALSE;
    UINT64 End = D->PhysicalStart + D->NumberOfPages * 4096;
    if (End <= RM_PAGE_BASE || D->PhysicalStart >= RM_PAGE_BASE + RM_SPAN) continue;
    if (++Count != 1 || D->PhysicalStart > RM_PAGE_BASE || End < RM_PAGE_BASE + RM_SPAN ||
        D->Type != EfiRuntimeServicesData ||
        (D->Attribute & (EFI_MEMORY_RUNTIME | EFI_MEMORY_WB)) !=
          (EFI_MEMORY_RUNTIME | EFI_MEMORY_WB)) return FALSE;
  }
  return Count == 1;
}

STATIC BOOLEAN RmMapping (VOID)
{
  EFI_MEMORY_ATTRIBUTE_PROTOCOL *Attr = NULL;
  UINT64 Access = 0;
  if (EFI_ERROR(gBS->LocateProtocol(&gEfiMemoryAttributeProtocolGuid, NULL, (VOID **)&Attr)) ||
      !Attr || !Attr->GetMemoryAttributes ||
      EFI_ERROR(Attr->GetMemoryAttributes(Attr, RM_PAGE_BASE, RM_SPAN, &Access)) ||
      (Access & (EFI_MEMORY_XP | EFI_MEMORY_RO | EFI_MEMORY_RP)) != EFI_MEMORY_XP)
    return FALSE;
  UINTN Bytes = 0, Key = 0, Stride = 0; UINT32 Version = 0;
  EFI_STATUS Status = gBS->GetMemoryMap(&Bytes, NULL, &Key, &Stride, &Version);
  for (UINTN Attempt = 0; Attempt < 3 && Status == EFI_BUFFER_TOO_SMALL; ++Attempt) {
    if (!Bytes || Bytes > 0x40000 || Stride < sizeof(EFI_MEMORY_DESCRIPTOR) ||
        Stride > (0x40000-Bytes)/8) return FALSE;
    Bytes += Stride*8;
    EFI_MEMORY_DESCRIPTOR *Map = NULL;
    if (EFI_ERROR(gBS->AllocatePool(EfiBootServicesData, Bytes, (VOID **)&Map))) return FALSE;
    Status = gBS->GetMemoryMap(&Bytes, Map, &Key, &Stride, &Version);
    BOOLEAN Good = !EFI_ERROR(Status) && Version == EFI_MEMORY_DESCRIPTOR_VERSION &&
      RmMapHasJournal((CONST UINT8 *)Map, Bytes, Stride);
    if (EFI_ERROR(gBS->FreePool(Map))) return FALSE;
    if (Good) return TRUE;
  }
  return FALSE;
}

STATIC VOID RmPreboot (VOID)
{
  EFI_GUID Guid = RM_HOB_GUID;
  VOID *Hob = GetFirstGuidHob(&Guid);
  if (!Hob || GET_GUID_HOB_DATA_SIZE(Hob) != sizeof(RM_RESULT) ||
      GetNextGuidHob(&Guid, GET_NEXT_HOB(Hob)) != NULL || !RmMapping()) {
    Print(L"RESETMARK1: journal mapping / handoff failed.\r\n");
    N976nBdsStop(EFI_SECURITY_VIOLATION);
    return;
  }
  CONST RM_RESULT *Prev = GET_GUID_HOB_DATA(Hob);
  volatile RM_JOURNAL *J = (volatile RM_JOURNAL *)(UINTN)RM_PAGE_BASE;
  UINT64 Counter, Ctr;
  __asm__ volatile ("isb\n\tmrs %0, cntpct_el0" : "=r"(Counter));
  __asm__ volatile ("mrs %0, ctr_el0" : "=r"(Ctr));
  UINTN Line = 4U << ((Ctr >> 16) & 15);
  if (Line < 16 || Line > 2048 || Prev->Version != 1 || Prev->State > RM_TORN) {
    N976nBdsStop(EFI_COMPROMISED_DATA);
    return;
  }
  UINT64 Nonce = Counter ^ (Prev->Nonce * 0x9e3779b97f4a7c15ULL) ^
                 (RM_SIGNATURE | RM_ROLE);
  if (!Nonce || Nonce == Prev->Nonce) Nonce = (Prev->Nonce == 1) ? 2 : 1;
  RmArm(J, Nonce);
  for (UINTN A=RM_PAGE_BASE; A < RM_PAGE_BASE+sizeof(*J); A+=Line)
    __asm__ volatile ("dc cvac, %0" :: "r"(A) : "memory");
  __asm__ volatile ("dsb sy" ::: "memory");
  RM_RESULT Armed = RmRead(J);
  if (Armed.State != RM_ARMED || Armed.Nonce != Nonce || Armed.Role != RM_ROLE) {
    N976nBdsStop(EFI_DEVICE_ERROR);
    return;
  }
  EFI_GRAPHICS_OUTPUT_BLT_PIXEL *Stripe = NULL;
  BOOLEAN Visible = FALSE;
  if (!EFI_ERROR(gBS->AllocatePool(EfiBootServicesData,
                   RM_PHOTO_STRIPE_PIXELS*sizeof(*Stripe), (VOID **)&Stripe))) {
    Visible = N976nResetPhoto(mGop, Prev, Nonce, Stripe);
    gBS->FreePool(Stripe);
  }
  if (!Visible) {
    STATIC CONST CHAR16 *CONST Names[] = {
      L"ARM ONLY", L"ENTRY ONLY", L"ENTRY + PRE-PMU", L"NO VALID RECORD", L"TORN RECORD"
    };
    gST->ConOut->ClearScreen(gST->ConOut);
    Print(L"N976N RESETMARK1   |   %s\r\n\r\n", RM_ROLE==1 ? L"CONTROL" : L"M4");
    Print(L"Previous trial  %s\r\n", Names[Prev->State]);
    if (Prev->Role != 0) {
      Print(L"Prev role %s   ID %016Lx\r\n", Prev->Role==1 ? L"CONTROL" : L"M4", Prev->Nonce);
      if (Prev->State == RM_ENTRY || Prev->State == RM_PRE_PMU)
        Print(L"First EFI type %08x\r\n", Prev->ResetType);
      if (Prev->State == RM_PRE_PMU)
        Print(L"Final EFI type %08x\r\n", Prev->FinalType);
    }
    Print(L"Current trial 7C %s   ID %016Lx\r\n", RM_ROLE==1 ? L"CONTROL" : L"M4", Nonce);
    Print(L"Match the previous ID to the preceding recorded boot.\r\n");
    Print(L"Blank/torn: retention or route unknown. Windows in 20s.\r\n");
  }
  gBS->Stall(20000000);
  gST->ConOut->ClearScreen(gST->ConOut);
}

VOID EFIAPI PlatformBootManagerAfterConsole (VOID)
{
  if (mN976nBdsReport.Stage != 1 || mN976nBdsReport.Checks != 1) { N976nBdsStop (EFI_COMPROMISED_DATA); }
  CheckConsole ();
  if (mHandoff.Profile == N976N_PLATFORM_PROFILE_PHONE) RmPreboot();
  N976nFirmwarePhase (N976nBandA55);
  if (mHandoff.Profile==N976N_PLATFORM_PROFILE_PHONE) Boost1CheckBeforeWindows();
  mN976nBdsReport.Stage = 2;
  Screen (1, 2);
  CheckArch ();
  mN976nBdsReport.Stage = 3;
  Screen (1, 3);
  CheckTables ();
  mN976nBdsReport.Stage = 4;
  Screen (1, 4);
  CheckVariables ();
  mN976nBdsReport.Stage = 5;
  Screen (1, 5);
  CheckMemory ();
  mN976nBdsReport.Stage = 6;
  Screen (1, 6);
  CheckTimer ();
  if (mN976nBdsReport.Checks != N976N_BDS_CHECKS_ALL || mN976nBdsReport.ArchMask != 0x1FFF || mN976nBdsReport.ConsoleChecks != 7) {
    N976nBdsStop (EFI_COMPROMISED_DATA);
  }
  mN976nBdsReport.Stage = 7;
  Screen (1, 7);
  EFI_STATUS BootStatus = RunBootFiles (gImageHandle);
  if (EFI_ERROR (BootStatus)) { N976nBdsStop (BootStatus); }
  /* A55 identity and GIC readiness must precede ACPI/Windows publication. */
  mA55Diagnostic=TRUE;
  BootStatus=N976nA55Probe(mHandoff.Profile,A55Show);
  A55Show();
  if(mHandoff.Profile==N976N_PLATFORM_PROFILE_PHONE && EFI_ERROR(BootStatus)) {
    mTerminalReady=TRUE;N976nBdsStop(BootStatus);
  }
  mA55Diagnostic=FALSE;
  BootStatus = gST->ConOut->OutputString (gST->ConOut,
    L"  Boot files: READ ONLY / EFI execution: PASS\r\n"
    L"  Application returned; executable pages released.\r\n"
    L"  SEC85: low-DMA setup before high-RAM publication.\r\n"
    L"  Read-only SYSTEM; native PE and private polling touch demo.\r\n");
  if (EFI_ERROR (BootStatus)) { N976nBdsStop (BootStatus); }
  BootStatus = N976nTouchLeasePublish (mHandoff.Profile);
  if (EFI_ERROR (BootStatus)) { N976nBdsStop (BootStatus); }
  N976nResetSystemProbe ();
  N976nFirmwarePhase (N976nBandUfs);
  N976nRunUfsProbe (&mHandoff);
  if (mHandoff.Profile == N976N_PLATFORM_PROFILE_QEMU) {
    N976nRunSystemVolumeFixture (&mHandoff);
  }
  /* Rendering failure keeps its error status but must not bypass the unchanged
     storage-safe terminal shutdown gate after the probe has returned. */
  mTerminalReady = TRUE;
  BootStatus = ShowSystemResult ();
  if (EFI_ERROR (BootStatus)) { N976nBdsStop (BootStatus); }
  N976nSystemScreen ();
  mN976nBdsReport.Stage = 8;
  mN976nBdsReport.Complete = N976N_BDS_COMPLETE;
  N976nBdsStop (EFI_SUCCESS);
}

VOID EFIAPI PlatformBootManagerWaitCallback (UINT16 TimeoutRemain)
{
  (VOID)TimeoutRemain;
  /* This milestone stops in AfterConsole, before the boot-option loop. */
  N976nBdsStop (EFI_ABORTED);
}

VOID EFIAPI PlatformBootManagerUnableToBoot (VOID)
{
  N976nBdsStop (EFI_NOT_FOUND);
}
