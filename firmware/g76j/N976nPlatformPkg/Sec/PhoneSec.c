/* SPDX-License-Identifier: MIT
 * N976N adapter into the NTDEV-style standard DXE/BDS platform. The retained
 * runtime-DT ownership gate is N976N-specific; SEC42's Core and image admission
 * are reused. No Windows call-sequence diagnostics or storage are introduced.
 */
#include <PiPei.h>
#include <IndustryStandard/PeImage.h>
#include <Library/ArmLib.h>
#include <Library/ArmMmuLib.h>
#include <Library/BaseLib.h>
#include <Library/BaseMemoryLib.h>
#include <Library/IoLib.h>
#include <Library/DebugLib.h>
#include <Library/HobLib.h>
#include <Library/PrePiLib.h>
#include <Library/PrePiHobListPointerLib.h>
#include <Library/N976nBootstrapPolicy.h>
#include <Library/SerialPortLib.h>
#include <Library/PcdLib.h>
#include <N976nPlatform.h>
#include <N976nPhone.h>
#include <N976nFramebuffer.h>
#include <N976nUfsAdmission.h>
#include <N976nHighRamAdmission.h>
#include <N976nPowerOff.h>
#include <N976nAcpiAdmission.h>
#include <N976nTouchProbe.h>
#include <N976nTouchHandoff.h>
#include <N976nTouchLease.h>
#include <N976nTouchOffline.h>
#include <TouchOmitPolicy.h>
#include <TouchWarmRails.h>
#include <TouchOfflineUart.h>
#include <N976nAcpm.h>
#include <N976nGet1.h>
STATIC EFI_GUID mGet1Guid=GET1_PHOTO_GUID;
STATIC N976N_GET1_PHOTO mPhoto;
#include <N976nBootAdmission.h>
#include <N976nBootTiming.h>
#include <N976nBatteryAdmission.h>
#include <N976nChargeObservation.h>
#include <N976nAdcPreflight.h>
#include <N976nThermalAdmission.h>
#include <LegacyMemory/MemoryPlan.h>

#include <ResetMarkJournal.h>
#define PAGE 4096ULL
#define WINDOW_BASE 0x92000000ULL
#define WINDOW_END  0x96000000ULL
#define HEAP_BASE   N976N_BOOTSTRAP_HEAP_BASE
#define HEAP_END    N976N_BOOTSTRAP_HEAP_END
extern VOID EFIAPI ProcessLibraryConstructorList (VOID);
STATIC N976N_PHONE_INPUT mInput;
STATIC MEMORY_PLAN mPlan;
STATIC SEC_PROBE_HANDOFF mLegacy;
STATIC N976N_PLATFORM_FB_REPORT mDisplay;
STATIC N976N_UFS_ADMISSION mUfsAdmission;
STATIC N976N_HIGH_RAM_ADMISSION mHighRamAdmission;
#include <ButtonObservation.h>
STATIC N976N_BUTTON_OBSERVATION mButtonObservation;
STATIC N976N_POWER_ADMISSION mPowerAdmission;
STATIC N976N_ACPI_ADMISSION mAcpiAdmission;
STATIC N976N_TOUCH_ADMISSION mTouchAdmission;
STATIC N976N_TOUCH_SNAPSHOT mTouchSnapshot;
STATIC N976N_TOUCH_SNAPSHOT mTouchBeforeSnapshot;
STATIC N976N_ACPM_ADMISSION mAcpmAdmission;
STATIC N976N_ACPM_SNAPSHOT mAcpmSnapshot;
STATIC N976N_TOUCH_HANDOFF mTouchLease;
STATIC N976N_TOUCH_OFFLINE mTouchOffline;
STATIC EFI_GUID mTouchOfflineGuid = N976N_TOUCH_OFFLINE_GUID;
STATIC N976N_UART_ADMISSION mUartAdmission;
STATIC N976N_ADC_ADMISSION mAdcAdmission;
STATIC N976N_THERMAL_ADMISSION mThermalAdmission;
STATIC N976N_BATTERY_ADMISSION mBatteryAdmission;
STATIC N976N_CHARGE_ADMISSION mChargeAdmission;

/* One synchronous powered observation. The original unpowered observation
 * stays separate; no controller callback or live IPC object survives SEC. */
STATIC BOOLEAN EFIAPI ProbePoweredTouch (VOID *Context)
{
  (VOID)Context;
  if (mAcpmSnapshot.PowerMode != 2 || mAcpmSnapshot.PowerPhase != 6 ||
      mAcpmSnapshot.PowerCallbackCount != 1 || mAcpmSnapshot.PowerValid != 3 ||
      !(mAcpmSnapshot.LdoValues == N976N_TOUCH_WARM_LDOS ?
        (mAcpmSnapshot.PowerEnabled == mAcpmSnapshot.LdoValues &&
         !mAcpmSnapshot.PowerChanged && !mAcpmSnapshot.PowerAttempted &&
         mAcpmSnapshot.RequestCount == 4 && mAcpmSnapshot.ResponseCount == 4 &&
         mAcpmSnapshot.ValidValues == 3 && mAcpmSnapshot.RetireCheck == ACPM_RETIRE_ALL &&
         !mAcpmSnapshot.TransportFailure) :
        (!(mAcpmSnapshot.LdoValues & 0xC0C0) && mAcpmSnapshot.PowerChanged == 3 &&
         mAcpmSnapshot.PowerAttempted == 3)) ||
      (mAcpmSnapshot.PowerEnabled & 0xC0C0) != 0xC0C0 ||
      mAcpmSnapshot.PowerReason || mAcpmSnapshot.Quarantined) return FALSE;
  if (!N976nPrepareTouchWindows (&mTouchAdmission, &mTouchSnapshot, &mTouchLease))
    return FALSE;
  return mTouchSnapshot.Phase == 9 && mTouchSnapshot.Status == EFI_SUCCESS &&
    mTouchSnapshot.PrepChecks == TOUCH_PREP_ALL && !mTouchSnapshot.RestoreChecks &&
    !mTouchSnapshot.Quarantined && mTouchLease.ProducerChecks == 1;
}
#include "WifiLease.h"
STATIC N976N_WIFI_LEASE mWifiLease;
VOID N976nWifiObserve (CONST VOID *, UINTN, N976N_WIFI_LEASE *);
BOOLEAN N976nWifiUnwind (N976N_WIFI_LEASE *);
STATIC ARM_MEMORY_REGION_DESCRIPTOR mRegions[45];
STATIC UINTN mRegionCount;
STATIC volatile UINT64 *mReport;
STATIC N976N_PHONE_SCREEN mScreen;
STATIC EFI_IMAGE_NT_HEADERS64 *mPe;
STATIC EFI_IMAGE_SECTION_HEADER *mSections;
STATIC BOOLEAN mSerialReady;

STATIC BOOLEAN Inside (UINT64 A, UINT64 N, UINT64 B, UINT64 E)
{ return N && B <= E && A >= B && A < E && N <= E - A; }
STATIC BOOLEAN Overlap (UINT64 A, UINT64 N, UINT64 B, UINT64 M)
{ return N && M && A < B + M && B < A + N; }
STATIC VOID Event (UINT64 E, UINT64 V) { if (mScreen) mScreen (E, V); }


// Event 71 belongs to this diagnostic wrapper. The input callback is admitted
// before the first event. No additional UART, MMIO or framebuffer is mapped.
STATIC UINT8 mDiagBank, mDiagOperation;
VOID WifiDiagBank (UINT8 Bank) { mDiagBank = Bank; }
VOID WifiDiag (UINT8 Op, UINT16 Aux, UINT32 Value) {
  mDiagOperation = Op;
  Event (71, ((UINT64)mDiagBank << 56) | ((UINT64)Op << 48) | ((UINT64)Aux << 32) | Value);
}
STATIC VOID SecDiag (UINT8 Op, UINT32 Value) {
  WifiDiagBank (0);
  WifiDiag (Op, 0, Value);
}
#include "TouchGateDiagnostic.inc"

__attribute__((noinline, noreturn)) VOID EFIAPI N976nPhoneSecStop (UINT64 Error)
{
  if (mReport) mReport[1] = Error;
  if (mScreen && mDiagOperation) {
    UINT16 Previous = ((UINT16)mDiagBank << 8) | mDiagOperation;
    WifiDiagBank (0);
    WifiDiag (0x7f, Previous, (UINT32)Error);
  }
  Event (2, Error);
  if (mSerialReady) DEBUG ((DEBUG_ERROR, "SEC49 PHONE SEC STOP error=%Lx\n", Error));
  ArmDisableInterrupts ();
  for (;;) CpuPause ();
}
STATIC VOID Need (BOOLEAN Good, UINT64 Error)
{ if (!Good) N976nPhoneSecStop (Error); }
STATIC VOID Stage (UINT64 Value)
{ mReport[2] = Value; Event (1, Value); }

/* Event drawing is deliberately absent in the OS handoff candidate. The
 * retained preparation API never starts sensing. Diagnostic event entry points
 * still fail closed if called accidentally. */
BOOLEAN EFIAPI N976nTouchEventProgress (CONST N976N_TOUCH_SNAPSHOT *T)
{ (VOID)T; return FALSE; }
BOOLEAN EFIAPI N976nTouchEventContact (CONST N976N_TOUCH_SNAPSHOT *T)
{ (VOID)T; return FALSE; }

STATIC VOID Region (UINT64 Base, UINT64 Size, ARM_MEMORY_REGION_ATTRIBUTES Attributes)
{
  Need (mRegionCount + 1 < ARRAY_SIZE (mRegions) && Size &&
        !((Base | Size) & (PAGE - 1)) && Base <= MAX_UINT64 - Size, 0x4301);
  mRegions[mRegionCount].PhysicalBase = Base;
  mRegions[mRegionCount].VirtualBase = Base;
  mRegions[mRegionCount].Length = Size;
  mRegions[mRegionCount++].Attributes = Attributes;
}

STATIC VOID AdmitAcpi (VOID)
{
  UINT64 Mpidr, Frequency;
  UINT32 TargetMask=0, Typer;
  __asm__ volatile ("mrs %0, mpidr_el1" : "=r" (Mpidr));
  __asm__ volatile ("mrs %0, cntfrq_el0" : "=r" (Frequency));
  if (!N976nAdmitAcpi ((CONST VOID *)(UINTN)mInput.Dtb, mPlan.Info.DtbSize,
        FixedPcdGet32 (PcdN976nPlatformProfile), Mpidr, Frequency, &mAcpiAdmission)) return;
  /* MMU/caches remain off at this SEC phase. The exact profile controller
   * range was admitted above. These are read-only identity registers, not
   * interrupt acknowledge/EOI, reset, routing or CPU-start operations. */
  Typer = MmioRead32 ((UINTN)mAcpiAdmission.GicBase[0] + 4);
  for (UINTN Index=0; Index<8; Index++)
    TargetMask |= MmioRead32 ((UINTN)mAcpiAdmission.GicBase[0] + 0x800 + Index*4);
  TargetMask |= TargetMask >> 16;
  TargetMask |= TargetMask >> 8;
  N976nCompleteAcpiAdmission (&mAcpiAdmission, Typer, TargetMask & 255U);
}

STATIC VOID ValidateInput (CONST N976N_PHONE_INPUT *Input)
{
  UINT64 El, Sctlr, Daif, Stack;
  __asm__ volatile ("mrs %0, CurrentEL" : "=r" (El));
  __asm__ volatile ("mrs %0, sctlr_el1" : "=r" (Sctlr));
  __asm__ volatile ("mrs %0, daif" : "=r" (Daif));
  __asm__ volatile ("mov %0, sp" : "=r" (Stack));
  Need (El == 4 && !(Sctlr & (BIT0 | BIT2 | BIT12 | BIT25)) &&
        (Daif & 0x3C0) == 0x3C0 && !((UINTN)Input & 7) &&
        Inside ((UINTN)Input, sizeof (*Input), 0x80002000, 0x87000000), 0x4310);
  CopyMem (&mInput, Input, sizeof (mInput));
  Need (mInput.Magic == N976N_PHONE_INPUT_MAGIC && mInput.Size == sizeof (mInput) &&
        mInput.ImageBase >= 0x80002000 && mInput.ImageEnd <= 0x87000000 &&
        mInput.ImageBase < mInput.WrapperCodeEnd &&
        mInput.WrapperCodeEnd == mInput.WritableBase &&
        mInput.WritableBase < mInput.WritableEnd && mInput.WritableEnd <= mInput.SecBase &&
        mInput.SecSize && mInput.SecSize <= 0x100000 &&
        Inside (mInput.SecBase, mInput.SecSize, mInput.WritableEnd, mInput.FvBase) &&
        mInput.FvSize == N976N_BOOTSTRAP_FV_BYTES &&
        Inside (mInput.FvBase, mInput.FvSize, mInput.SecBase + mInput.SecSize, mInput.ImageEnd) &&
        mInput.FvBase + mInput.FvSize == mInput.ImageEnd &&
        !((mInput.ImageBase | mInput.ImageEnd | mInput.WrapperCodeEnd | mInput.WritableBase |
           mInput.WritableEnd | mInput.SecBase | mInput.SecSize | mInput.FvBase |
           mInput.StackBase | mInput.StackSize) & (PAGE - 1)) &&
        mInput.StackSize == 0x10000 &&
        Inside (mInput.StackBase, mInput.StackSize, mInput.WritableBase, mInput.WritableEnd) &&
        Inside (Stack, 16, mInput.StackBase, mInput.StackBase + mInput.StackSize) &&
        Inside ((UINTN)Input, sizeof (*Input), mInput.WritableBase, mInput.WritableEnd) &&
        Inside (mInput.ReportAddress, N976N_PHONE_REPORT_BYTES, mInput.WritableBase, mInput.WritableEnd) &&
        !(mInput.ReportAddress & 7) && !(mInput.Screen & 3) &&
        Inside (mInput.Screen, 4, mInput.ImageBase, mInput.WrapperCodeEnd) &&
        !Overlap (mInput.ReportAddress, N976N_PHONE_REPORT_BYTES, (UINTN)Input, sizeof (*Input)) &&
        !Overlap (mInput.ReportAddress, N976N_PHONE_REPORT_BYTES, mInput.StackBase, mInput.StackSize) &&
        Inside ((UINTN)&ValidateInput, 4, mInput.SecBase, mInput.SecBase + mInput.SecSize), 0x4311);
  mReport = (VOID *)(UINTN)mInput.ReportAddress;
  mScreen = (N976N_PHONE_SCREEN)(UINTN)mInput.Screen;
  mReport[0] = N976N_PHONE_REPORT_MAGIC; mReport[1] = 0;
  Stage (1);
}

STATIC BOOLEAN SecData (UINT64 Rva, UINT64 Size, BOOLEAN Writable)
{
  for (UINTN I=0; I<mPe->FileHeader.NumberOfSections; I++) {
    EFI_IMAGE_SECTION_HEADER *S = &mSections[I];
    if (!(S->Characteristics & EFI_IMAGE_SCN_MEM_EXECUTE) &&
        (!Writable || (S->Characteristics & EFI_IMAGE_SCN_MEM_WRITE)) &&
        Inside (Rva, Size, S->VirtualAddress, S->VirtualAddress + S->Misc.VirtualSize)) return TRUE;
  }
  return FALSE;
}

STATIC VOID ValidateSec (VOID)
{
  EFI_IMAGE_DOS_HEADER *Dos = (VOID *)(UINTN)mInput.SecBase;
  Need (Dos->e_magic == EFI_IMAGE_DOS_SIGNATURE && Dos->e_lfanew >= sizeof (*Dos) &&
        Dos->e_lfanew <= PAGE-sizeof (*mPe), 0x4312);
  mPe = (VOID *)(UINTN)(mInput.SecBase + Dos->e_lfanew);
  Need (mPe->Signature == EFI_IMAGE_NT_SIGNATURE && mPe->FileHeader.Machine == IMAGE_FILE_MACHINE_ARM64 &&
        mPe->OptionalHeader.Magic == EFI_IMAGE_NT_OPTIONAL_HDR64_MAGIC &&
        mPe->OptionalHeader.ImageBase == mInput.SecBase &&
        mPe->OptionalHeader.SizeOfImage == mInput.SecSize &&
        mPe->OptionalHeader.SectionAlignment == PAGE && mPe->OptionalHeader.FileAlignment == PAGE &&
        mPe->OptionalHeader.SizeOfHeaders == PAGE &&
        mPe->FileHeader.SizeOfOptionalHeader == sizeof (mPe->OptionalHeader) &&
        mPe->FileHeader.NumberOfSections > 0 && mPe->FileHeader.NumberOfSections <= 12 &&
        mPe->OptionalHeader.NumberOfRvaAndSizes > EFI_IMAGE_DIRECTORY_ENTRY_BASERELOC &&
        mPe->OptionalHeader.NumberOfRvaAndSizes <= EFI_IMAGE_NUMBER_OF_DIRECTORY_ENTRIES, 0x4313);
  mSections = (VOID *)((UINT8 *)&mPe->OptionalHeader + sizeof (mPe->OptionalHeader));
  Need ((UINTN)(mSections + mPe->FileHeader.NumberOfSections) <= mInput.SecBase + PAGE, 0x4314);
  UINT64 Last = PAGE; BOOLEAN Entry = FALSE;
  for (UINTN I=0; I<mPe->FileHeader.NumberOfSections; I++) {
    EFI_IMAGE_SECTION_HEADER *S = &mSections[I];
    UINT64 Size = ALIGN_VALUE (MAX (S->Misc.VirtualSize, S->SizeOfRawData), PAGE);
    Need (Size && S->Misc.VirtualSize && !(S->VirtualAddress & (PAGE-1)) &&
          Inside (S->VirtualAddress, Size, Last, mInput.SecSize) &&
          (S->Characteristics & EFI_IMAGE_SCN_MEM_READ) &&
          !((S->Characteristics & EFI_IMAGE_SCN_MEM_EXECUTE) && (S->Characteristics & EFI_IMAGE_SCN_MEM_WRITE)), 0x4315);
    Last = S->VirtualAddress + Size;
    if ((S->Characteristics & EFI_IMAGE_SCN_MEM_EXECUTE) &&
        Inside (mPe->OptionalHeader.AddressOfEntryPoint, 4, S->VirtualAddress,
                S->VirtualAddress + S->Misc.VirtualSize)) Entry = TRUE;
  }
  Need (Entry, 0x4316);
  EFI_IMAGE_DATA_DIRECTORY *Rel = &mPe->OptionalHeader.DataDirectory[EFI_IMAGE_DIRECTORY_ENTRY_BASERELOC];
  Need (Rel->Size && SecData (Rel->VirtualAddress, Rel->Size, FALSE), 0x4317);
  UINT64 Offset = 0, Previous = 0; BOOLEAN Seen = FALSE;
  while (Offset < Rel->Size) {
    Need (Rel->Size - Offset >= 8, 0x4317);
    EFI_IMAGE_BASE_RELOCATION *Block = (VOID *)(UINTN)(mInput.SecBase + Rel->VirtualAddress + Offset);
    Need (!(Block->VirtualAddress & (PAGE-1)) && Block->SizeOfBlock >= 8 &&
          !(Block->SizeOfBlock & 3) && Block->SizeOfBlock <= Rel->Size - Offset, 0x4317);
    UINT16 *Fixups = (VOID *)(Block + 1);
    for (UINTN I=0; I<(Block->SizeOfBlock-8)/2; I++) {
      UINT64 Kind = Fixups[I] >> 12, Rva = (UINT64)Block->VirtualAddress + (Fixups[I] & 0xFFF);
      if (!Kind) continue;
      Need (Kind == EFI_IMAGE_REL_BASED_DIR64 && !(Rva & 7) &&
            (!Seen || Rva >= Previous+8) && SecData (Rva, 8, FALSE) &&
            !Overlap (Rva, 8, Rel->VirtualAddress, Rel->Size), 0x4318);
      UINT64 Value = *(CONST UINT64 *)(UINTN)(mInput.SecBase + Rva);
      Need (Inside (Value, 1, mInput.SecBase, mInput.SecBase + mInput.SecSize), 0x4318);
      Previous = Rva; Seen = TRUE;
    }
    Offset += Block->SizeOfBlock;
  }
  Need (Seen && Offset == Rel->Size, 0x4318);
  mReport[8] = mInput.SecSize;
}

/* Same owned-range IVAC contract as SEC29 FIX1/FIX5, before any cached access
 * or initialization in the admitted external window. Never global set/way. */
STATIC VOID InvalidateExternal (VOID)
{
  UINT64 Sctlr, Ctr;
  __asm__ volatile ("mrs %0, sctlr_el1" : "=r" (Sctlr));
  __asm__ volatile ("mrs %0, ctr_el0" : "=r" (Ctr));
  UINT64 Line = 4ULL << ((Ctr >> 16) & 15);
  Need (!(Sctlr & (BIT0 | BIT2 | BIT12)) && Line >= 16 && Line <= 2048, 0x431C);
  __asm__ volatile ("dsb sy" ::: "memory");
  for (UINT64 P=WINDOW_BASE; P<WINDOW_END; P+=Line) __asm__ volatile ("dc ivac, %0" :: "r" (P) : "memory");
  __asm__ volatile ("dsb sy\n\tisb" ::: "memory");
}
STATIC VOID Guard (UINT64 Base)
{
  volatile UINT64 *P = (VOID *)(UINTN)Base;
  for (UINTN I=0; I<PAGE/8; I++) P[I] = N976N_PHONE_GUARD ^ Base;
}
STATIC VOID Resource (EFI_RESOURCE_TYPE Type, UINT64 Base, UINT64 Size)
{
  BuildResourceDescriptorHob (Type, EFI_RESOURCE_ATTRIBUTE_PRESENT |
    EFI_RESOURCE_ATTRIBUTE_INITIALIZED | EFI_RESOURCE_ATTRIBUTE_TESTED |
    EFI_RESOURCE_ATTRIBUTE_UNCACHEABLE | EFI_RESOURCE_ATTRIBUTE_WRITE_COMBINEABLE |
    EFI_RESOURCE_ATTRIBUTE_WRITE_THROUGH_CACHEABLE | EFI_RESOURCE_ATTRIBUTE_WRITE_BACK_CACHEABLE,
    Base, Size);
}
STATIC VOID Allocation (UINT64 Base, UINT64 End, EFI_MEMORY_TYPE Type)
{ if (End > Base) BuildMemoryAllocationHob (Base, End-Base, Type); }

/* Read-only observation boundary for the actual phone profile. Stopping here
 * proves admission and MMU construction, not physical GIC/DXE execution. */
__attribute__((noinline)) VOID EFIAPI N976nPhoneEnterCore (VOID *Hob, UINT64 Entry)
{ ((VOID (EFIAPI *)(VOID *))(UINTN)Entry)(Hob); }

VOID EFIAPI _ModuleEntryPoint (CONST N976N_PHONE_INPUT *Input)
{
  EFI_HOB_HANDOFF_INFO_TABLE *Hob; N976N_PLATFORM_HANDOFF Handoff;
  VOID *Tables, *Pe; UINTN TableBytes; EFI_PEI_FV_HANDLE Volume; EFI_PEI_FILE_HANDLE File;
  EFI_FV_FILE_INFO FileInfo; EFI_PHYSICAL_ADDRESS CoreBase; UINT64 CoreSize, CoreEntry;
  ValidateInput (Input); SecDiag (1, 0); ValidateSec ();
  SecDiag (2, 0);
  ZeroMem (&mLegacy, sizeof (mLegacy));
  mLegacy.ImageBase = mInput.ImageBase; mLegacy.ImageEnd = mInput.ImageEnd; mLegacy.Dtb = mInput.Dtb;
  mLegacy.BootInfo.ExternalBase = WINDOW_BASE; mLegacy.BootInfo.ExternalSize = WINDOW_END-WINDOW_BASE;
  mReport[11] = ParseRuntimeDtb (&mLegacy, &mPlan);
  Need (mReport[11] == 0, 0x4319);
  mReport[12] = BuildMemoryPlan (&mLegacy, &mPlan);
  Need (mReport[12] == 0, 0x4319);
  UINT64 PolicyChecks = 0;
  Need (ValidateExternalMemoryPolicy (&mLegacy, &mPlan, &PolicyChecks) && PolicyChecks == 0xFF, 0x431A);
  NbpMark(mReport,55);
  mReport[9] = PolicyChecks; Event (5, PolicyChecks); Stage (2);
  /* The existing DT parser has admitted this entire source span. A missing or
     different UFS node disables only the probe; no controller address is used. */
  SecDiag (3, 0);
  N976nAdmitUfs ((CONST VOID *)(UINTN)mInput.Dtb, mPlan.Info.DtbSize, &mUfsAdmission);
  /* A separate software candidate gate, never a SystemMemory grant. The
     bounded BDS consumer independently checks CPU/PTE state before access. */
  N976nAdmitHighRam (&mLegacy, &mPlan, &mHighRamAdmission);
  N976nAdmitPower ((CONST VOID *)(UINTN)mInput.Dtb, mPlan.Info.DtbSize, &mPowerAdmission);
  N976nAdmitTouch ((CONST VOID *)(UINTN)mInput.Dtb, mPlan.Info.DtbSize,
    FixedPcdGet32 (PcdN976nPlatformProfile), &mTouchAdmission);
  NbpMark(mReport,56);
  N976N_BOOT_ADMISSION BootAdmission;
  Need (N976nAdmitBootDevices ((CONST VOID *)(UINTN)mInput.Dtb, mPlan.Info.DtbSize,
    FixedPcdGet32 (PcdN976nPlatformProfile), &BootAdmission), 0x4319);
  CopyMem (&mUartAdmission, &BootAdmission.Uart, sizeof (mUartAdmission));
  CopyMem (&mBatteryAdmission, &BootAdmission.Battery, sizeof (mBatteryAdmission));
  CopyMem (&mChargeAdmission, &BootAdmission.Charge, sizeof (mChargeAdmission));
  CopyMem (&mAdcAdmission, &BootAdmission.Adc, sizeof (mAdcAdmission));
  CopyMem (&mThermalAdmission, &BootAdmission.Thermal, sizeof (mThermalAdmission));
  NbpMark(mReport,57);
  /* SEC76 is a boot-lifetime handoff, not the SEC72 temporary observation.
   * Admit the exact GIC before masking only the two owned interrupt sources. */
  AdmitAcpi ();
  Stage (0x76);
  SecDiag (4, 0);
  N976nSnapshotTouch (&mTouchAdmission, &mTouchSnapshot);
  CopyMem (&mTouchBeforeSnapshot, &mTouchSnapshot, sizeof (mTouchSnapshot));
  N976nAdmitAcpm ((CONST VOID *)(UINTN)mInput.Dtb, mPlan.Info.DtbSize,
    FixedPcdGet32 (PcdN976nPlatformProfile), &mAcpmAdmission);
  BOOLEAN PanelDeclined =
    FixedPcdGet32 (PcdN976nPlatformProfile) == N976N_PLATFORM_PROFILE_PHONE &&
    TouchOmitDt (&mTouchAdmission, &mTouchBeforeSnapshot);
  /* Unknown panel: neither its controller nor its PMIC channel is acquired. */
  if (!PanelDeclined) {
    N976nRetainTouchPowerAcpm (&mAcpmAdmission,
      mTouchBeforeSnapshot.Phase == 8 && (mTouchBeforeSnapshot.Checks & BIT7) != 0 &&
      mTouchBeforeSnapshot.Quarantined == 0 &&
      (!mTouchBeforeSnapshot.WriteCount || mTouchBeforeSnapshot.RestoreChecks == TOUCH_RESTORE_ALL),
      ProbePoweredTouch, NULL, &mAcpmSnapshot);
  }
  if (FixedPcdGet32 (PcdN976nPlatformProfile) == N976N_PLATFORM_PROFILE_PHONE) {
    UINT64 TouchFailureMask = TouchLeaseFailureMask ();
    if (TouchFailureMask != 0) {
      if (mPowerAdmission.Admitted != 1 || mAcpiAdmission.Admitted != 1 ||
          mAcpiAdmission.GicBase[0] != 0x10101000 ||
          !TouchOmitSafe (&mTouchAdmission,
             mAcpmSnapshot.PowerCallbackCount ? &mTouchSnapshot : &mTouchBeforeSnapshot,
                          PanelDeclined ? NULL : &mAcpmSnapshot, &mTouchLease)) {
        ReportTouchLeaseFailure (TouchFailureMask);
        N976nPhoneSecStop (0x4376);
      }
      mTouchOffline.Magic = N976N_TOUCH_OFFLINE_MAGIC;
      mTouchOffline.Bytes = sizeof (mTouchOffline);
      mTouchOffline.Reason = PanelDeclined ? N976N_TOUCH_OFFLINE_PANEL : N976N_TOUCH_OFFLINE_RAILS;
      if (!PanelDeclined) mTouchOffline.LdoBefore = (UINT32)mAcpmSnapshot.LdoValues;
    }
    /* The touch PMIC path was never acquired or is fully retired before the
     * separate clock-controller request. No secondary APs are running here. */
  SecDiag (5, 0);
    BOOLEAN Board=N976nGet1Board((CONST VOID *)(UINTN)mInput.Dtb,mPlan.Info.DtbSize,&mPhoto.Gate);
    N976nGet1Run(&mAcpmAdmission,Board,TRUE,&mPhoto.Get,&mPhoto.Gate);
    if (mPhoto.Get.Outcome==Get1Quarantined) {
      Event(33,0x9003); Event(47,mPhoto.Gate.Stage); Event(37,mPhoto.Get.Outcome); Event(38,mPhoto.Get.Reason);
      Event(39,mPhoto.Get.Predicate); Event(49,mPhoto.Get.Requests); Event(50,mPhoto.Get.Responses);
      Event(51,mPhoto.Get.Retire); Event(52,1); Event(64,mPhoto.Get.Sequence);
      N976nPhoneSecStop(0x9003);
    }
    if (mTouchOffline.Reason == 0) {
      mTouchLease.LdoBefore = (UINT32)mAcpmSnapshot.LdoValues;
      mTouchLease.LdoEnabled = (UINT32)mAcpmSnapshot.PowerEnabled;
      mTouchLease.PowerRequests = (UINT32)mAcpmSnapshot.RequestCount;
      mTouchLease.PowerResponses = (UINT32)mAcpmSnapshot.ResponseCount;
      mTouchLease.PowerRetired = (UINT32)mAcpmSnapshot.RetireCheck;
      Need (TouchRailLeaseValid(mTouchLease.LdoBefore, mTouchLease.LdoEnabled,
        mTouchLease.PowerRequests, mTouchLease.PowerResponses), 0x4376);
      mTouchLease.ProducerChecks |= 2;
      /* EINT8 is GPA1-0: preserve all other mask bits. GIC writes are W1C
       * disable operations, never RMW or acknowledgement of another source. */
      UINT32 Mask = MmioRead32 (N976N_TOUCH_GPIO_ALIVE + 0x904);
      Need (Mask != MAX_UINT32 &&
        ((Mask ^ mTouchLease.Gpa1EintMask) & BIT0) == 0, 0x4377);
      MmioWrite32 (N976N_TOUCH_GPIO_ALIVE + 0x904, Mask | BIT0);
      MmioWrite32 (0x10101000 + 0x180 + (420/32)*4, 1U << (420%32));
      MmioWrite32 (0x10101000 + 0x180 + (45/32)*4, 1U << (45%32));
      MemoryFence ();
      UINT32 Masked = MmioRead32 (N976N_TOUCH_GPIO_ALIVE + 0x904);
      UINT32 GpaCon = MmioRead32 (N976N_TOUCH_GPIO_ALIVE + 0x20);
      UINT32 GpaPull = MmioRead32 (N976N_TOUCH_GPIO_ALIVE + 0x28);
      Need (Mask != MAX_UINT32 && Masked == (Mask | BIT0) &&
        GpaPull != MAX_UINT32 &&
        ((GpaCon ^ mTouchLease.Gpa1Con) & 15) == 0 &&
        ((GpaPull ^ mTouchLease.Gpa1Pull) & 15) == 0 &&
        !(MmioRead32 (0x10101000 + 0x100 + (420/32)*4) & (1U << (420%32))) &&
        !(MmioRead32 (0x10101000 + 0x100 + (45/32)*4) & (1U << (45%32))), 0x4377);
      /* The existing mask operation is unchanged. Snapshot its actual readback;
       * subsequent read-only consumers validate only the owned EINT8 bit. */
      mTouchLease.Gpa1EintMask = Masked;
      mTouchLease.Gic420Disabled = 1; mTouchLease.Gic45Disabled = 1;
      mTouchLease.Eint8Masked = 1; mTouchLease.ProducerChecks |= 4;
    }
  }
  NbpMark(mReport,58);
  Stage (2);
  AdmitAcpi ();
  SecDiag (6, 0);
  EFI_STATUS DisplayStatus = N976nValidateDisplay (&mDisplay);
  mReport[13] = mDisplay.Raw[2];
  Need (!EFI_ERROR (DisplayStatus) && mDisplay.Raw[0] == 0xFF &&
        mDisplay.Raw[1] == 0 && mDisplay.Raw[2] == 0 && N976nFbInfoValid (&mDisplay.Info), 0x431B);
  mReport[10] = mDisplay.Raw[0]; Event (6, mDisplay.Raw[0]);
  NbpMark(mReport,59);
  if (FixedPcdGet32 (PcdN976nPlatformProfile) == N976N_PLATFORM_PROFILE_PHONE)
  {
    SecDiag (7, 0);
    N976nWifiObserve ((CONST VOID *)(UINTN)mInput.Dtb, mPlan.Info.DtbSize, &mWifiLease);
    SecDiag (8, mWifiLease.Data.Flags);
  }
  SecDiag (9, 0);
  if (FixedPcdGet32 (PcdN976nPlatformProfile) == N976N_PLATFORM_PROFILE_PHONE) {
    N976nMeasureButtons ((CONST VOID *)(UINTN)mInput.Dtb, mPlan.Info.DtbSize,
      mPowerAdmission.Admitted == 1 && mPowerAdmission.GpioBase == 0x15850000U &&
      mAcpiAdmission.Admitted == 1 && mAcpiAdmission.GicBase[0] == 0x10101000U, &mButtonObservation);
  }
  InvalidateExternal ();
  /* The DT/DTB overlap and ownership admission is complete. Capture before any
     PEI/DXE allocator can touch the interval, even if later DXE zeroes it. */
  BOOLEAN RmPhone = FixedPcdGet32(PcdN976nPlatformProfile) == N976N_PLATFORM_PROFILE_PHONE;
  RM_RESULT RmPrevious = {0, 0, RM_LOST, RM_NO_TYPE, 1, RM_NO_TYPE, 0};
  if (RmPhone) {
    Need ((RM_PAGE_BASE & (RM_SPAN-1)) == 0 && RM_PAGE_BASE > HEAP_BASE &&
          RM_PAGE_BASE+RM_SPAN < HEAP_END && sizeof(RM_JOURNAL) == 256, 0x4370);
    RmPrevious = RmRead((CONST volatile RM_JOURNAL *)(UINTN)RM_PAGE_BASE);
  }
  NbpMark(mReport,60);
  Guard (WINDOW_BASE); Guard (HEAP_END);
  SecDiag (10, 0);
  Hob = HobConstructor ((VOID *)(UINTN)HEAP_BASE, HEAP_END-HEAP_BASE,
                        (VOID *)(UINTN)HEAP_BASE, (VOID *)(UINTN)(RmPhone ? RM_PAGE_BASE : HEAP_END));
  Need (Hob == (VOID *)(UINTN)HEAP_BASE && !EFI_ERROR (PrePeiSetHobList (Hob)), 0x431D);
  Resource (EFI_RESOURCE_SYSTEM_MEMORY, HEAP_BASE, HEAP_END-HEAP_BASE);
  if (RmPhone) {
    /* PrePi allocates below EfiFreeMemoryTop. DXE honors allocation HOBs when
       selecting its own heap and when constructing its final EFI memory map. */
    BuildMemoryAllocationHob(RM_PAGE_BASE, RM_SPAN, EfiRuntimeServicesData);
    EFI_GUID MarkGuid = RM_HOB_GUID;
    Need (BuildGuidDataHob(&MarkGuid, &RmPrevious, sizeof(RmPrevious)) != NULL, 0x4371);
  }
  Resource (EFI_RESOURCE_MEMORY_RESERVED, WINDOW_BASE, PAGE);
  Resource (EFI_RESOURCE_MEMORY_RESERVED, HEAP_END, WINDOW_END-HEAP_END);
  Resource (EFI_RESOURCE_SYSTEM_MEMORY, mInput.ImageBase, mInput.ImageEnd-mInput.ImageBase);
  Resource (EFI_RESOURCE_MEMORY_RESERVED, FRAMEBUFFER_BASE, FRAMEBUFFER_SIZE);
  Allocation (mInput.ImageBase, mInput.WrapperCodeEnd, EfiBootServicesCode);
  Allocation (mInput.WritableBase, mInput.StackBase, EfiBootServicesData);
  BuildStackHob (mInput.StackBase, mInput.StackSize);
  Allocation (mInput.StackBase+mInput.StackSize, mInput.WritableEnd, EfiBootServicesData);
  Allocation (mInput.WritableEnd, mInput.ImageEnd, EfiReservedMemoryType);
  BuildCpuHob (ArmGetPhysicalAddressBits (), 16); BuildFvHob (mInput.FvBase, mInput.FvSize);
  SetBootMode (BOOT_WITH_FULL_CONFIGURATION);
  ZeroMem (&Handoff, sizeof (Handoff));
  Handoff.Magic = N976N_PLATFORM_HANDOFF_MAGIC; Handoff.Version = N976N_PLATFORM_ABI_VERSION;
  Handoff.Size = sizeof (Handoff); Handoff.Profile = FixedPcdGet32 (PcdN976nPlatformProfile);
  Handoff.FirmwareBase = mInput.FvBase; Handoff.FirmwareSize = mInput.FvSize;
  Handoff.HeapBase = HEAP_BASE; Handoff.HeapSize = HEAP_END-HEAP_BASE;
  Handoff.StackBase = mInput.StackBase; Handoff.StackSize = mInput.StackSize;
  Handoff.ImageBase = mInput.ImageBase; Handoff.ImageSize = mInput.ImageEnd-mInput.ImageBase;
  Handoff.Screen = mInput.Screen; Handoff.ReportAddress = mInput.ReportAddress;
  if (Handoff.Profile==N976N_PLATFORM_PROFILE_PHONE)
    Need(BuildGuidDataHob(&mGet1Guid,&mPhoto,sizeof(mPhoto))!=NULL,0x9002);
  SecDiag (11, 0);
  if (Handoff.Profile == N976N_PLATFORM_PROFILE_PHONE) {
    if (!BuildGuidDataHob (&mWifiLeaseGuid, &mWifiLease, sizeof(mWifiLease))) {
      if (mWifiLease.Data.Flags && !N976nWifiUnwind (&mWifiLease)) N976nPhoneSecStop (0x90F5);
      N976nPhoneSecStop (0x90F6);
    }
  }
  if (Handoff.Profile == N976N_PLATFORM_PROFILE_PHONE)
    (VOID)BuildGuidDataHob (&mN976nButtonObservationGuid, &mButtonObservation, sizeof (mButtonObservation));
  Need (BuildGuidDataHob (&gN976nPlatformHandoffGuid, &Handoff, sizeof (Handoff)) != NULL &&
        BuildGuidDataHob (&gN976nFramebufferHobGuid, &mDisplay, sizeof (mDisplay)) != NULL &&
        BuildGuidDataHob (&gN976nUfsAdmissionGuid, &mUfsAdmission, sizeof (mUfsAdmission)) != NULL &&
        BuildGuidDataHob (&gN976nHighRamAdmissionGuid, &mHighRamAdmission, sizeof (mHighRamAdmission)) != NULL &&
        BuildGuidDataHob (&gN976nPowerAdmissionGuid, &mPowerAdmission, sizeof (mPowerAdmission)) != NULL &&
        BuildGuidDataHob (&gN976nTouchSnapshotGuid, &mTouchSnapshot, sizeof (mTouchSnapshot)) != NULL &&
        (mTouchOffline.Reason == N976N_TOUCH_OFFLINE_PANEL ||
         BuildGuidDataHob (&gN976nAcpmSnapshotGuid, &mAcpmSnapshot, sizeof (mAcpmSnapshot)) != NULL) &&
        BuildGuidDataHob (&gN976nAcpiAdmissionGuid, &mAcpiAdmission, sizeof (mAcpiAdmission)) != NULL &&
        (mTouchOffline.Reason
           ? BuildGuidDataHob (&mTouchOfflineGuid, &mTouchOffline, sizeof (mTouchOffline))
           : BuildGuidDataHob (&gN976nTouchLeaseGuid, &mTouchLease, sizeof (mTouchLease))) != NULL, 0x431E);
  Need (BuildGuidDataHob (&gN976nUartAdmissionGuid, &mUartAdmission, sizeof (mUartAdmission)) != NULL, 0x431E);
  Need (BuildGuidDataHob (&gN976nBatteryAdmissionGuid, &mBatteryAdmission, sizeof (mBatteryAdmission)) != NULL, 0x431E);
  Need (BuildGuidDataHob (&gN976nChargeObservationGuid, &mChargeAdmission, sizeof (mChargeAdmission)) != NULL, 0x431E);
  Need (BuildGuidDataHob (&gN976nAdcPreflightGuid, &mAdcAdmission, sizeof (mAdcAdmission)) != NULL, 0x431E);
  Need (BuildGuidDataHob (&gN976nThermalAdmissionGuid, &mThermalAdmission, sizeof (mThermalAdmission)) != NULL, 0x431E);
  ProcessLibraryConstructorList ();
  Region (mInput.ImageBase, mInput.ImageEnd-mInput.ImageBase, ARM_MEMORY_REGION_ATTRIBUTE_WRITE_BACK_XP);
  Region (mInput.ImageBase, mInput.WrapperCodeEnd-mInput.ImageBase, ARM_MEMORY_REGION_ATTRIBUTE_WRITE_BACK_RO);
  for (UINTN I=0; I<mPe->FileHeader.NumberOfSections; I++) {
    EFI_IMAGE_SECTION_HEADER *S = &mSections[I];
    if (S->Characteristics & EFI_IMAGE_SCN_MEM_EXECUTE)
      Region (mInput.SecBase+S->VirtualAddress, ALIGN_VALUE (MAX (S->Misc.VirtualSize, S->SizeOfRawData), PAGE), ARM_MEMORY_REGION_ATTRIBUTE_WRITE_BACK_RO);
  }
  Region (HEAP_BASE, HEAP_END-HEAP_BASE, ARM_MEMORY_REGION_ATTRIBUTE_WRITE_BACK_XP);
  Region (FRAMEBUFFER_BASE, FRAMEBUFFER_SIZE, ARM_MEMORY_REGION_ATTRIBUTE_DEVICE);
  Region (0x19030000, PAGE, ARM_MEMORY_REGION_ATTRIBUTE_DEVICE);
  if (mUfsAdmission.Admitted) {
    /* Exact DT-owned controller pages only, never a peripheral-wide mapping.
       QEMU may map these addresses for the page audit but never accesses them. */
    Region (mUfsAdmission.Hci, PAGE, ARM_MEMORY_REGION_ATTRIBUTE_DEVICE);
    Region (mUfsAdmission.Vendor & ~(PAGE-1), PAGE, ARM_MEMORY_REGION_ATTRIBUTE_DEVICE);
    Region (mUfsAdmission.Coherency & ~(PAGE-1), PAGE, ARM_MEMORY_REGION_ATTRIBUTE_DEVICE);
  }
  if (mTouchLease.ProducerChecks == 7 && Handoff.Profile == N976N_PLATFORM_PROFILE_PHONE) {
    Region (N976N_TOUCH_HSI2C, PAGE, ARM_MEMORY_REGION_ATTRIBUTE_DEVICE);
    Region (N976N_TOUCH_CMU_PERIC0, 0x8000, ARM_MEMORY_REGION_ATTRIBUTE_DEVICE);
    Region (N976N_TOUCH_SYSREG_USI & ~(PAGE-1), PAGE, ARM_MEMORY_REGION_ATTRIBUTE_DEVICE);
    Region (N976N_TOUCH_GPIO_PERIC0, PAGE, ARM_MEMORY_REGION_ATTRIBUTE_DEVICE);
    Region (0x1A240000, 0x3000, ARM_MEMORY_REGION_ATTRIBUTE_DEVICE);
  }
  if (mPowerAdmission.Admitted && Handoff.Profile == N976N_PLATFORM_PROFILE_PHONE) {
    /* Exact DT-admitted Device-XN pages, including Samsung SWRESET. */
    Region (N976N_POWER_PMU, PAGE, ARM_MEMORY_REGION_ATTRIBUTE_DEVICE);
    Region (N976N_POWER_PMU + 0x8000, PAGE, ARM_MEMORY_REGION_ATTRIBUTE_DEVICE);
    Region (N976N_POWER_PMU + 0x3000, PAGE, ARM_MEMORY_REGION_ATTRIBUTE_DEVICE);
    Region (N976N_POWER_GPIO, PAGE, ARM_MEMORY_REGION_ATTRIBUTE_DEVICE);
  }
  if (mUartAdmission.Admitted && Handoff.Profile == N976N_PLATFORM_PROFILE_PHONE) {
    /* The admitted UART independently owns these three shared MMIO ranges.
     * A withheld touch lease never maps the touch controller or its USI. */
    if (mTouchOffline.Reason) {
      Need (UartSharedRangesAdmitted (&mUartAdmission), 0x4385);
      Region (mUartAdmission.CmuPeric0, 0x8000, ARM_MEMORY_REGION_ATTRIBUTE_DEVICE);
      Region (mUartAdmission.GpioPeric0, PAGE, ARM_MEMORY_REGION_ATTRIBUTE_DEVICE);
      Region (mUartAdmission.CmuTop, 0x3000, ARM_MEMORY_REGION_ATTRIBUTE_DEVICE);
    } else {
      Need (mTouchLease.ProducerChecks == 7, 0x4385);
    }
    Region (mUartAdmission.Uart, PAGE, ARM_MEMORY_REGION_ATTRIBUTE_DEVICE);
    Region (mUartAdmission.Hsi2c, PAGE, ARM_MEMORY_REGION_ATTRIBUTE_DEVICE);
    Region (mUartAdmission.GpioCmgp, PAGE, ARM_MEMORY_REGION_ATTRIBUTE_DEVICE);
    Region (mUartAdmission.SysregCmgp & ~(PAGE-1), PAGE, ARM_MEMORY_REGION_ATTRIBUTE_DEVICE);
    Region (mUartAdmission.CmuCmgp, 0x4000, ARM_MEMORY_REGION_ATTRIBUTE_DEVICE);
    Region (mUartAdmission.CmuAlive, 0x3000, ARM_MEMORY_REGION_ATTRIBUTE_DEVICE);
  }
  if (mAdcAdmission.Admitted == 1 && Handoff.Profile == N976N_PLATFORM_PROFILE_PHONE) {
    /* ADC2: one Device/XN page; logical register span remains 0x100.
     * Identity/mapping is not exclusive peripheral or IRQ ownership. */
    Need (mAdcAdmission.Adc == 0x15C40000 && mAdcAdmission.AdcBytes == 0x100 &&
          mAcpiAdmission.Admitted == 1 && mUartAdmission.Admitted == 1, 0x438A);
    Region (0x15C40000, PAGE, ARM_MEMORY_REGION_ATTRIBUTE_DEVICE);
  }
  if (Handoff.Profile == N976N_PLATFORM_PROFILE_QEMU) {
    Region (0x08000000, 0x20000, ARM_MEMORY_REGION_ATTRIBUTE_DEVICE);
    Region (0x09000000, PAGE, ARM_MEMORY_REGION_ATTRIBUTE_DEVICE);
  } else {
    Need (Handoff.Profile == N976N_PLATFORM_PROFILE_PHONE, 0x431F);
    Region (0x10101000, 0x2000, ARM_MEMORY_REGION_ATTRIBUTE_DEVICE);
    /* SMP1 passive CPUCL0 sample: Samsung N976N CAL's exact CON0/mux pages.
     * No PLL/divider/ACPM writes, and no peripheral-wide CMU mapping. */
    if (mAcpiAdmission.Admitted == 1 && mAcpiAdmission.BspMpidr == 0)
      Region (0x1D020000, 0x2000, ARM_MEMORY_REGION_ATTRIBUTE_DEVICE);
  }
  Stage (3);
  SecDiag (12, mRegionCount);
  if (mWifiLease.Data.Flags == WIFI_RETAINED) {
    for (UINTN I=0; I<ARRAY_SIZE(mWifiPages); ++I) {
      UINT64 A=mWifiPages[I];
      WifiDiag (12, (UINT16)mRegionCount, (UINT32)A);
      BOOLEAN Mapped=FALSE;
      for (UINTN J=0; J<mRegionCount; ++J) {
        ARM_MEMORY_REGION_DESCRIPTOR *R=&mRegions[J];
        if (A < R->PhysicalBase || A-R->PhysicalBase >= R->Length) continue;
        Need (R->PhysicalBase==R->VirtualBase && R->Attributes==ARM_MEMORY_REGION_ATTRIBUTE_DEVICE &&
              R->Length-(A-R->PhysicalBase)>=PAGE,0x90F7);
        Mapped=TRUE;
      }
      if (!Mapped) Region(A,PAGE,ARM_MEMORY_REGION_ATTRIBUTE_DEVICE);
      if (A!=N976N_POWER_PMU)
        BuildResourceDescriptorHob (EFI_RESOURCE_MEMORY_RESERVED, EFI_RESOURCE_ATTRIBUTE_PRESENT |
          EFI_RESOURCE_ATTRIBUTE_INITIALIZED | EFI_RESOURCE_ATTRIBUTE_TESTED | EFI_RESOURCE_ATTRIBUTE_UNCACHEABLE |
          EFI_RESOURCE_ATTRIBUTE_EXECUTION_PROTECTABLE, A, PAGE);
    }
  }
  SecDiag (13, mRegionCount);
  Need (!EFI_ERROR (ArmConfigureMmu (mRegions, &Tables, &TableBytes)), 0x4320);
  mReport[3] = (UINTN)Tables; mReport[4] = TableBytes;
  SecDiag (14, 0);
  Need (!EFI_ERROR (ArmSetMemoryAttributes (mInput.SecBase, PAGE, EFI_MEMORY_RO | EFI_MEMORY_XP, EFI_MEMORY_RO | EFI_MEMORY_XP)), 0x4321);
  for (UINTN I=0; I<mPe->FileHeader.NumberOfSections; I++) {
    EFI_IMAGE_SECTION_HEADER *S = &mSections[I];
    if (!(S->Characteristics & (EFI_IMAGE_SCN_MEM_WRITE | EFI_IMAGE_SCN_MEM_EXECUTE)))
      Need (!EFI_ERROR (ArmSetMemoryAttributes (mInput.SecBase+S->VirtualAddress,
        ALIGN_VALUE (MAX (S->Misc.VirtualSize, S->SizeOfRawData), PAGE), EFI_MEMORY_RO | EFI_MEMORY_XP,
        EFI_MEMORY_RO | EFI_MEMORY_XP)), 0x4321);
  }
  UINT64 LastEnd = PAGE;
  for (UINTN I=0; I<mPe->FileHeader.NumberOfSections; I++) {
    EFI_IMAGE_SECTION_HEADER *S = &mSections[I];
    if (S->VirtualAddress > LastEnd)
      Need (!EFI_ERROR (ArmSetMemoryAttributes (mInput.SecBase+LastEnd, S->VirtualAddress-LastEnd,
        EFI_MEMORY_RO | EFI_MEMORY_XP, EFI_MEMORY_RO | EFI_MEMORY_XP)), 0x4321);
    LastEnd = S->VirtualAddress + ALIGN_VALUE (MAX (S->Misc.VirtualSize, S->SizeOfRawData), PAGE);
  }
  if (mInput.FvBase > mInput.SecBase+LastEnd)
    Need (!EFI_ERROR (ArmSetMemoryAttributes (mInput.SecBase+LastEnd, mInput.FvBase-mInput.SecBase-LastEnd,
      EFI_MEMORY_RO | EFI_MEMORY_XP, EFI_MEMORY_RO | EFI_MEMORY_XP)), 0x4321);
  if (mInput.SecBase > mInput.WritableEnd)
    Need (!EFI_ERROR (ArmSetMemoryAttributes (mInput.WritableEnd, mInput.SecBase-mInput.WritableEnd,
      EFI_MEMORY_RO | EFI_MEMORY_XP, EFI_MEMORY_RO | EFI_MEMORY_XP)), 0x4321);
  Need (!EFI_ERROR (ArmSetMemoryAttributes (mInput.FvBase, mInput.FvSize,
    EFI_MEMORY_RO | EFI_MEMORY_XP, EFI_MEMORY_RO | EFI_MEMORY_XP)), 0x4321);
  NbpMark(mReport,61);
  UINT64 Sctlr; __asm__ volatile ("mrs %0, sctlr_el1" : "=r" (Sctlr)); Event (7, Sctlr);
  SerialPortInitialize ();
  mSerialReady = TRUE;
  DEBUG ((DEBUG_ERROR, "SEC49 PHONE SEC: standard DXE dispatch profile=%u\n", Handoff.Profile));
  if (!mTouchOffline.Reason && mTouchLease.LdoBefore == N976N_TOUCH_WARM_LDOS) {
    DEBUG ((DEBUG_INFO, "SEC90 TOUCH WARM adopted LDO=0x%x reads=%u\n",
            mTouchLease.LdoBefore, mTouchLease.PowerRequests));
  } else if (mTouchOffline.Reason == N976N_TOUCH_OFFLINE_PANEL) {
    DEBUG ((DEBUG_WARN, "SEC90 TOUCH OFFLINE unknown panel; PMIC unused\n"));
  } else if (mTouchOffline.Reason == N976N_TOUCH_OFFLINE_RAILS) {
    DEBUG ((DEBUG_WARN, "SEC90 TOUCH OFFLINE reason=%u ldo=0x%x\n",
      mTouchOffline.Reason, mTouchOffline.LdoBefore));
  }
  SecDiag (15, 0);
  Need (!EFI_ERROR (N976nBootstrapPolicyInitialize ()), 0x4322);
  Need (!EFI_ERROR (FfsFindNextVolume (0, &Volume)), 0x4323); File = NULL;
  Need (!EFI_ERROR (FfsFindNextFile (EFI_FV_FILETYPE_DXE_CORE, Volume, &File)), 0x4324);
  Need (!EFI_ERROR (FfsFindSectionDataWithHook (EFI_SECTION_PE32, NULL, File, &Pe, NULL)), 0x4325);
  Need (!EFI_ERROR (FfsGetFileInfo (File, &FileInfo)), 0x4326);
  Need (!EFI_ERROR (LoadPeCoffImage (Pe, &CoreBase, &CoreSize, &CoreEntry)), 0x4327);
  BuildModuleHob (&FileInfo.FileName, CoreBase, ALIGN_VALUE (CoreSize, PAGE), CoreEntry);
  BuildMemoryAllocationHob (HEAP_BASE,
    ALIGN_VALUE (Hob->EfiFreeMemoryBottom-HEAP_BASE+sizeof (EFI_HOB_MEMORY_ALLOCATION), PAGE), EfiBootServicesData);
  SecDiag (16, 0);
  mReport[5] = CoreBase; mReport[6] = CoreSize; mReport[7] = CoreEntry; Stage (4);
  N976nPhoneEnterCore (Hob, CoreEntry);
  N976nPhoneSecStop (0x4328);
}
