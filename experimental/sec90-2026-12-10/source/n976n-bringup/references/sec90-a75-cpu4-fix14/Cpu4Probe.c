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
#include "A75EntryAbi.h"
#include "A75EntryImage.h"

#define PAGE 4096U
#define N976N_A55_PROBE_ARENA_BYTES (4*PAGE)
#define AFFINITY_MASK 0xff00ffffffULL

STATIC EFI_MEMORY_ATTRIBUTE_PROTOCOL *mAttributes;
/* Shared, source-bound SEC88 page walk and owned allocation validation. */
#include "Cpu4ProtectedPages.h"

STATIC CONST CHAR16 *mStage = L"ADMISSION";
STATIC EFI_PHYSICAL_ADDRESS mArena;
STATIC UINT64 mCookie, mFrequency, mWaitUs, mSmc;
STATIC BOOLEAN mAttempted, mReturned, mMapOk, mGuardOk, mCommitted;
STATIC N976N_A75_RECORD mSeen;

STATIC UINT64 Guard(UINTN Page, UINTN Slot)
{
  return 0x4147505541524400ULL ^ (Page << 16) ^ Slot;
}

STATIC N976N_A75_CONFIG Config(VOID)
{
  N976N_A75_CONFIG Values = {A75_CONFIG_MAGIC, mArena+2*PAGE, A75_SELECTOR, mCookie};
  return Values;
}

STATIC BOOLEAN Contents(BOOLEAN Started)
{
  CONST N976N_A75_CONFIG Expected = Config();
  for (UINTN P=0; P<4; ++P) {
    CONST volatile UINT64 *Words = (VOID *)(UINTN)(mArena + P*PAGE);
    for (UINTN I=0; I<PAGE/8; ++I) {
      CONST UINTN Off=I*8;
      if (P==1 && Off<sizeof(mA75Image)) {
        UINT64 Word;
        CONST UINT8 *Source = Off<CPU4_PATCH_OFFSET ? mA75Image+Off :
            (CONST UINT8 *)&Expected + Off-CPU4_PATCH_OFFSET;
        CopyMem(&Word, Source, sizeof(Word));
        if (Words[I]!=Word) return FALSE;
      } else if (P==2 && Off<sizeof(mSeen)) {
        if (!Started && Words[I]!=0) return FALSE;
        if (mCommitted && Words[I]!=((CONST UINT64 *)&mSeen)[I]) return FALSE;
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
  mCookie=GetPerformanceCounter() ^ mArena ^ 0x4e39373643505534ULL;
  if (mCookie==0) return EFI_NOT_READY;
  Status=gDS->SetMemorySpaceAttributes(mArena,4*PAGE,EFI_MEMORY_WB|EFI_MEMORY_XP);
  if (EFI_ERROR(Status)) return Status;
  for (UINTN P=0; P<4; ++P) {
    UINT64 *Words=(VOID *)(UINTN)(mArena+P*PAGE);
    for (UINTN I=0; I<PAGE/8; ++I) Words[I]=Guard(P,I);
  }
  N976N_A75_CONFIG C=Config();
  UINT8 *Image=(VOID *)(UINTN)(mArena+PAGE);
  CopyMem(Image,mA75Image,sizeof(mA75Image));
  CopyMem(Image+CPU4_PATCH_OFFSET,&C,sizeof(C));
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

STATIC BOOLEAN ValidRecord(CONST N976N_A75_RECORD *R, UINT64 Cookie)
{
  UINT64 A=R->mpidr & AFFINITY_MASK;
  return Cookie && R->magic==A75_ENTRY_MAGIC && R->version==1 && R->bytes==sizeof(*R) &&
    R->cookie==Cookie && R->selector==A75_SELECTOR && R->commit==A75_COMMIT &&
    R->status==0 && R->reserved==0 && R->current_el==4 && !(R->sctlr&0x2001005) &&
    (R->midr>>24)==0x41 && ((R->midr>>4)&0xfff)==0xd0a &&
    A!=0 && A!=0x100 && A!=0x200 && A!=0x300 &&
    R->cntfrq==mFrequency && R->cntvct==MAX_UINT64;
}

STATIC EFI_STATUS Wait(VOID)
{
  CONST volatile N976N_A75_RECORD *W=(VOID *)(UINTN)(mArena+2*PAGE);
  UINT64 Start=GetPerformanceCounter(), Prev=Start;
  UINTN Stalled=0;
  for (;;) {
    if (W->commit==A75_COMMIT) {
      MemoryFence();
      for (UINTN I=0; I<sizeof(mSeen)/8; ++I)
        ((UINT64 *)&mSeen)[I]=((CONST volatile UINT64 *)W)[I];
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
  Print(L"N976N .4.15  A75 CPU4 ENTRY\r\n\r\n");
  Print(L"%s  %s  EFI %016Lx\r\n",Result,mStage,(UINT64)Status);
  Print(L"selector 4  CPU_ON attempted %u  returned %u\r\n",mAttempted,mReturned);
  if (mReturned) Print(L"SMC %016Lx  wait %Lu us\r\n",mSmc,mWaitUs);
  Print(L"mapping %u  guards %u  committed %u\r\n",mMapOk,mGuardOk,mCommitted);
  if (mCommitted) {
    Print(L"MIDR %016Lx  MPIDR %016Lx\r\n",mSeen.midr,mSeen.mpidr);
    Print(L"EL %Lu  SCTLR %Lx  CNTFRQ %Lu\r\n",mSeen.current_el/4,mSeen.sctlr,mSeen.cntfrq);
    Print(L"AP status %Lx  cookie match %u\r\n",mSeen.status,(UINT32)(mCookie==mSeen.cookie));
  }
  Print(L"Photograph this screen. BOOT-only CPU diagnostic.\r\n");
}

STATIC EFI_STATUS Run(UINT64 Profile)
{
  if (Profile!=N976N_PLATFORM_PROFILE_PHONE) return EFI_UNSUPPORTED;
  VOID *H=GetFirstGuidHob(&gN976nAcpiAdmissionGuid);
  if (!H || GET_GUID_HOB_DATA_SIZE(H)!=sizeof(N976N_ACPI_ADMISSION) ||
      GetNextGuidHob(&gN976nAcpiAdmissionGuid,GET_NEXT_HOB(H))!=NULL) return EFI_NOT_FOUND;
  N976N_ACPI_ADMISSION A;
  CopyMem(&A,GET_GUID_HOB_DATA(H),sizeof(A));
  A55_CPU Cpu; A55ReadCpu(&Cpu);
  if (!N976nValidateAcpiAdmission(&A,Profile) || A.PsciUseHvc || A.CpuCount!=8 ||
      A.CpuMpidr[4]!=A75_SELECTOR || A.BspMpidr!=0 || Cpu.El!=4 ||
      (Cpu.Mpidr&AFFINITY_MASK)!=0 || !(Cpu.Mpidr&BIT24) ||
      (Cpu.Midr>>24)!=0x41 || ((Cpu.Midr>>4)&0xfff)!=0xd05) return EFI_ACCESS_DENIED;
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
  Args.Arg1=A75_SELECTOR;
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

VOID N976nCpu4Photo(UINT64 Profile)
{
  /* One unconditional terminal path; never publish or start Windows with this AP. */
  EFI_STATUS Status=Run(Profile);
  Show(EFI_ERROR(Status) ? L"STOP" : L"PASS",Status);
  for (;;) { __asm__ volatile ("wfe" ::: "memory"); }
}
