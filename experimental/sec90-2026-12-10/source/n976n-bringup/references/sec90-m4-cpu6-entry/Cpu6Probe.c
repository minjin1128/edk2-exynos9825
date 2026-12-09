/* SPDX-License-Identifier: MIT
 * Isolated, one-shot diagnostic. All pages remain reserved until reset.
 */
#include <PiDxe.h>
#include <N976nAcpiPlatform.h>
#include <AArch64/AArch64Mmu.h>
#include <Library/N976nBootstrapPolicy.h>
#include <Library/ArmMonitorLib.h>
#include <Library/BaseLib.h>
#include <Library/BaseMemoryLib.h>
#include <Library/CacheMaintenanceLib.h>
#include <Library/DxeServicesTableLib.h>
#include <Library/HobLib.h>
#include <Library/MemoryAllocationLib.h>
#include <Library/TimerLib.h>
#include <Library/UefiBootServicesTableLib.h>
#include <Library/UefiLib.h>
#include <Protocol/MemoryAttribute.h>
#include "M4EntryAbi.h"
#include "M4EntryImage.h"

#define PAGE 4096U
#define N976N_A55_PROBE_ARENA_BYTES (4*PAGE)
#define AFFINITY_MASK 0xff00ffffffULL

STATIC EFI_MEMORY_ATTRIBUTE_PROTOCOL *mAttributes;
/* Shared, source-bound SEC88 page walk and owned allocation validation. */
#include "Cpu6ProtectedPages.h"

STATIC CONST CHAR16 *mStage = L"ADMISSION";
STATIC EFI_PHYSICAL_ADDRESS mArena;
STATIC UINT64 mCookie, mFrequency, mWaitUs, mSmc;
STATIC BOOLEAN mAttempted, mReturned, mMapOk, mGuardOk, mCommitted;
STATIC N976N_M4_RECORD mSeen;

_Static_assert(M4_SELECTOR == 0x100, "N976N CPU6 DT selector");
STATIC CONST UINT64 mDtSelectors[] = {0, 1, 2, 3, 4, 5, M4_SELECTOR, 0x101};
/* Architectural affinities from the verified .4.16 six-core parking path.
 * The CPU_ON selector for CPU6 is in a separate namespace. */
STATIC BOOLEAN ExistingAffinity(UINT64 Mpidr)
{
  CONST UINT64 Known[] = {0, 0x100, 0x200, 0x300, 0x400, 0x500};
  for (UINTN I = 0; I < ARRAY_SIZE(Known); ++I) {
    if ((Mpidr & AFFINITY_MASK) == Known[I]) return TRUE;
  }
  return FALSE;
}

_Static_assert(CPU6_PATCH_OFFSET % 8 == 0 &&
               CPU6_PATCH_OFFSET + sizeof(N976N_M4_CONFIG) == sizeof(mM4Image) &&
               sizeof(mM4Image) <= PAGE, "M4 entry must fit the private code page");

STATIC UINT64 Guard(UINTN Page, UINTN Slot)
{
  return 0x4147505541524400ULL ^ (Page << 16) ^ Slot;
}

STATIC N976N_M4_CONFIG Config(VOID)
{
  N976N_M4_CONFIG Values = {M4_CONFIG_MAGIC, mArena+2*PAGE, M4_SELECTOR, mCookie};
  return Values;
}

STATIC BOOLEAN Contents(BOOLEAN Started)
{
  CONST N976N_M4_CONFIG Expected = Config();
  for (UINTN P=0; P<4; ++P) {
    CONST volatile UINT64 *Words = (VOID *)(UINTN)(mArena + P*PAGE);
    for (UINTN I=0; I<PAGE/8; ++I) {
      CONST UINTN Off=I*8;
      if (P==1 && Off<sizeof(mM4Image)) {
        UINT64 Word;
        CONST UINT8 *Source = Off<CPU6_PATCH_OFFSET ? mM4Image+Off :
            (CONST UINT8 *)&Expected + (Off - CPU6_PATCH_OFFSET);
        CopyMem(&Word, Source, sizeof(Word));
        if (Words[I]!=Word) return FALSE;
      } else if (P==2 && Off<sizeof(mSeen)) {
        if (!Started && Words[I]!=0) return FALSE;
        if (mCommitted) {
          UINT64 Saved;
          CopyMem(&Saved, (CONST UINT8 *)&mSeen + Off, sizeof(Saved));
          if (Words[I] != Saved) return FALSE;
        }
      } else if (Words[I]!=Guard(P,I)) return FALSE;
    }
  }
  return TRUE;
}

STATIC EFI_STATUS Prepare (VOID)
{
  EFI_PHYSICAL_ADDRESS Address = N976N_BOOTSTRAP_HEAP_END-1;
  EFI_STATUS Status=gBS->AllocatePages(AllocateMaxAddress,EfiReservedMemoryType,4,&Address);
  if (EFI_ERROR(Status)) return Status;
  mArena=Address;
  if (!A55ArenaBounds(mArena) || !A55Owned(mArena)) return EFI_SECURITY_VIOLATION;
  mCookie=GetPerformanceCounter() ^ mArena ^ 0x4e39373643505536ULL;
  if (mCookie==0) return EFI_NOT_READY;
  Status=gDS->SetMemorySpaceAttributes(mArena,4*PAGE,EFI_MEMORY_WB|EFI_MEMORY_XP);
  if (EFI_ERROR(Status)) return Status;
  for (UINTN P=0; P<4; ++P) {
    UINT64 *Words=(VOID *)(UINTN)(mArena+P*PAGE);
    for (UINTN I=0; I<PAGE/8; ++I) Words[I]=Guard(P,I);
  }
  N976N_M4_CONFIG C=Config();
  UINT8 *Image=(VOID *)(UINTN)(mArena+PAGE);
  CopyMem(Image,mM4Image,sizeof(mM4Image));
  CopyMem(Image+CPU6_PATCH_OFFSET,&C,sizeof(C));
  ZeroMem((VOID *)(UINTN)(mArena+2*PAGE),sizeof(mSeen));
  WriteBackInvalidateDataCacheRange((VOID *)(UINTN)mArena,4*PAGE);
  Status=gDS->SetMemorySpaceAttributes(mArena,4*PAGE,EFI_MEMORY_UC|EFI_MEMORY_XP);
  if (EFI_ERROR(Status)) return Status;
  Status=gDS->SetMemorySpaceAttributes(mArena+PAGE,PAGE,EFI_MEMORY_WB|EFI_MEMORY_RO);
  if (EFI_ERROR(Status)) return Status;
  InvalidateInstructionCacheRange(Image,PAGE);
  MemoryFence();
  mMapOk=A55Maps(mArena);
  mGuardOk=mMapOk && Contents(FALSE);
  return mGuardOk ? EFI_SUCCESS : EFI_SECURITY_VIOLATION;
}

STATIC BOOLEAN ValidRecord(CONST N976N_M4_RECORD *R, UINT64 Cookie)
{
  return Cookie && R->magic==M4_ENTRY_MAGIC && R->version==1 && R->bytes==sizeof(*R) &&
    R->cookie==Cookie && R->selector==M4_SELECTOR && R->commit==M4_COMMIT &&
    R->status==0 && R->reserved==0 && R->current_el==4 && !(R->sctlr&0x2001005) &&
    (R->midr & ~0xfULL) == 0x531f0030ULL && !ExistingAffinity(R->mpidr) &&
    R->cntfrq==mFrequency && R->cntvct==MAX_UINT64;
}

STATIC EFI_STATUS Wait(VOID)
{
  CONST volatile N976N_M4_RECORD *W=(VOID *)(UINTN)(mArena+2*PAGE);
  UINT64 Start=GetPerformanceCounter(), Prev=Start;
  UINTN Stalled=0;
  for (;;) {
    if (W->commit==M4_COMMIT) {
      MemoryFence();
      for (UINTN I = 0; I < sizeof(mSeen)/8; ++I) {
        UINT64 Word = ((CONST volatile UINT64 *)W)[I];
        CopyMem((UINT8 *)&mSeen + I*8, &Word, sizeof(Word));
      }
      MemoryFence();
      mCommitted=TRUE;
      return ValidRecord(&mSeen,mCookie) ? EFI_SUCCESS : EFI_COMPROMISED_DATA;
    }
    UINT64 Now=GetPerformanceCounter();
    if (Now<Prev) return EFI_DEVICE_ERROR;
    Stalled=Now==Prev ? Stalled+1 : 0;
    Prev=Now;
    mWaitUs=(Now-Start)/(mFrequency/1000000);
    if (Now-Start>=mFrequency/2) return EFI_TIMEOUT;
    if (Stalled>=200000) return EFI_DEVICE_ERROR;
    CpuPause();
  }
}

STATIC VOID Show(CONST CHAR16 *Result, EFI_STATUS Status)
{
  gST->ConOut->ClearScreen(gST->ConOut);
  Print(L"N976N SEC90  M4 CPU6 ENTRY\r\n\r\n");
  Print(L"%s  %s  EFI %016Lx\r\n",Result,mStage,(UINT64)Status);
  Print(L"selector 0x100  CPU_ON attempted %u  returned %u\r\n",mAttempted,mReturned);
  if (mReturned) Print(L"SMC %016Lx  wait %Lu us\r\n",mSmc,mWaitUs);
  Print(L"mapping %u  guards %u  committed %u\r\n",mMapOk,mGuardOk,mCommitted);
  if (mCommitted) {
    Print(L"MIDR %016Lx  MPIDR %016Lx\r\n",mSeen.midr,mSeen.mpidr);
    Print(L"Affinity %Lx  MT %u  matches CPU0-5 %u\r\n", mSeen.mpidr & AFFINITY_MASK,
          (UINT32)((mSeen.mpidr >> 24) & 1), (UINT32)ExistingAffinity(mSeen.mpidr));
    Print(L"EL %Lu  SCTLR %Lx  CNTFRQ %Lu\r\n",mSeen.current_el/4,mSeen.sctlr,mSeen.cntfrq);
    Print(L"AP status %Lx  cookie match %u\r\n",mSeen.status,(UINT32)(mCookie==mSeen.cookie));
  }
  Print(L"Photograph this screen. BOOT-only CPU diagnostic.\r\n");
}

STATIC EFI_STATUS Run(UINT64 Profile)
{
  if (mArena || mAttempted) return EFI_ALREADY_STARTED;
  if (Profile!=N976N_PLATFORM_PROFILE_PHONE) return EFI_UNSUPPORTED;
  VOID *H=GetFirstGuidHob(&gN976nAcpiAdmissionGuid);
  if (!H || GET_GUID_HOB_DATA_SIZE(H)!=sizeof(N976N_ACPI_ADMISSION) ||
      GetNextGuidHob(&gN976nAcpiAdmissionGuid,GET_NEXT_HOB(H))!=NULL) return EFI_NOT_FOUND;
  N976N_ACPI_ADMISSION A;
  CopyMem(&A,GET_GUID_HOB_DATA(H),sizeof(A));
  A55_CPU Cpu; A55ReadCpu(&Cpu);
  if (!N976nValidateAcpiAdmission(&A,Profile) || A.PsciUseHvc || A.CpuCount!=ARRAY_SIZE(mDtSelectors) ||
      A.BspMpidr!=0 || Cpu.El!=4 ||
      (Cpu.Mpidr&AFFINITY_MASK)!=0 || !(Cpu.Mpidr&BIT24) ||
      (Cpu.Midr>>24)!=0x41 || ((Cpu.Midr>>4)&0xfff)!=0xd05) return EFI_ACCESS_DENIED;
  for (UINTN I = 0; I < ARRAY_SIZE(mDtSelectors); ++I) {
    if (A.CpuMpidr[I] != mDtSelectors[I]) return EFI_ACCESS_DENIED;
  }
  UINT64 Start,End;
  mFrequency=GetPerformanceCounterProperties(&Start,&End);
  if (mFrequency!=26000000 || A.CounterFrequency!=mFrequency || Start || End!=MAX_UINT64)
    return EFI_UNSUPPORTED;
  EFI_STATUS S=gBS->LocateProtocol(&gEfiMemoryAttributeProtocolGuid,NULL,(VOID **)&mAttributes);
  if (EFI_ERROR(S) || !mAttributes) return EFI_NOT_FOUND;
  mStage=L"PREPARE";
  S=Prepare();
  if (EFI_ERROR(S)) return S;
  mStage=L"CPU_ON";
  mAttempted=TRUE;
  Show(L"ENTERING",EFI_SUCCESS);
  ARM_MONITOR_ARGS Args;
  ZeroMem(&Args,sizeof(Args));
  Args.Arg0=0xc4000003;
  Args.Arg1=M4_SELECTOR;
  Args.Arg2=mArena+PAGE;
  MemoryFence();
  ArmMonitorCall(&Args);
  mReturned=TRUE;
  mSmc=Args.Arg0;
  if (mSmc!=0) S=EFI_DEVICE_ERROR;
  else { mStage=L"ENTRY"; S=Wait(); }
  mMapOk=A55Maps(mArena);
  mGuardOk=mMapOk && Contents(TRUE);
  if (!mGuardOk) { mStage=L"POSTCHECK"; return EFI_SECURITY_VIOLATION; }
  return S;
}

VOID N976nCpu6Photo(UINT64 Profile)
{
  /* One unconditional terminal path; never publish or start Windows with this AP. */
  EFI_STATUS Status=Run(Profile);
  Show(EFI_ERROR(Status) ? L"STOP" : L"PASS",Status);
  for (;;) { __asm__ volatile ("wfe" ::: "memory"); }
}
