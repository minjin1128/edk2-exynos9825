/* SPDX-License-Identifier: MIT. N976N BOOT-only, retained until reset. */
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
#include <Library/IoLib.h>
#include <Library/MemoryAllocationLib.h>
#include <Library/TimerLib.h>
#include <Library/UefiBootServicesTableLib.h>
#include <Library/UefiLib.h>
#include <Protocol/MemoryAttribute.h>
#include "GicDiagEntryAbi.h"
#include "GicDiagEntryImage.h"
#include "GicDiagLogic.h"

#define PAGE 4096U
#define N976N_A55_PROBE_ARENA_BYTES (4U*PAGE)
#define GICD 0x10101000U
#define GICC 0x10102000U
#define TIMEOUT_US 500000U
#define RAW_WAIT_US 10000U
STATIC EFI_MEMORY_ATTRIBUTE_PROTOCOL *mAttributes;
#include "GicDiagPages.h"

_Static_assert(GIC_DIAG_PATCH_OFFSET % 8 == 0 &&
               GIC_DIAG_PATCH_OFFSET+sizeof(GIC_DIAG_CONFIG)==sizeof(mGicDiagImage) &&
               sizeof(mGicDiagImage)<=PAGE, "private AP image");
_Static_assert(sizeof(GIC_DIAG_WITNESS)%8==0 && sizeof(GIC_DIAG_WITNESS)<=PAGE, "witness extent");

#ifdef N976N_A55_HOST_TEST
STATIC VOID DiagSync(VOID);
STATIC VOID DiagWake(VOID);
#else
STATIC VOID DiagSync(VOID) { __asm__ volatile("dsb sy" ::: "memory"); }
STATIC VOID DiagWake(VOID) { __asm__ volatile("dsb sy\n\tsev" ::: "memory"); }
#endif

typedef struct {
  UINT64 Arena, Cookie, WaitUs;
  GIC_DIAG_WITNESS Raw;
  ARM_SAMPLE Arm;
  GIC_DIAG_ROUND Round[2];
  UINT32 Fault;
} CORE;
STATIC CORE mCore[DIAG_CPUS];
STATIC UINT8 mTargets[DIAG_CPUS], mApTargets;
STATIC UINT32 mSender, mAllocated, mPrepared, mAttempted, mObserved, mMapMask, mGuardMask;
STATIC UINT32 mArmed, mAck[2], mPass[2], mBadFence[2];
STATIC UINTN mActiveCpu;
STATIC UINT64 mFrequency, mLastSmc;
STATIC BOOLEAN mEntered, mArmIssued, mSmcReturned;
STATIC CONST CHAR16 *mStage=L"ADMIT";

/* Access Device-nGnRnE data only in naturally aligned words. */
STATIC VOID ReadWords(VOID *Dest, CONST volatile VOID *Src, UINTN Size)
{
  UINT8 *Out=Dest;
  CONST volatile UINT64 *In=Src;
  for (UINTN I=0; I<Size/8; ++I) {
    UINT64 Word=In[I];
    CopyMem(Out+8*I,&Word,sizeof(Word));
  }
}

STATIC volatile GIC_DIAG_WITNESS *Witness(UINTN Cpu)
{
  return (volatile GIC_DIAG_WITNESS *)(UINTN)(mCore[Cpu].Arena+2*PAGE);
}

STATIC ARM_SAMPLE ReadArm(CONST volatile GIC_DIAG_WITNESS *W)
{
  ARM_SAMPLE A;
  A.Ctlr=W->ReadyCtlr;
  A.Pmr=W->ReadyPmr;
  A.En0=W->ReadyEn0;
  A.Prio1=W->ReadyPrio1;
  A.Timer=W->ReadyTimer;
  A.Detail=W->SetupDetail;
  return A;
}

STATIC GIC_DIAG_CONFIG Config(UINTN Cpu)
{
  GIC_DIAG_CONFIG C={GIC_DIAG_CONFIG_MAGIC,mCore[Cpu].Arena+2*PAGE,mSelector[Cpu],mCore[Cpu].Cookie};
  return C;
}

STATIC UINT64 Guard(UINTN Cpu, UINTN PageNo, UINTN Word)
{
  return 0x4732534741524400ULL ^ (Cpu<<24) ^ (PageNo<<16) ^ Word;
}

STATIC BOOLEAN Contents(UINTN Cpu)
{
  CONST CORE *Core=&mCore[Cpu];
  UINT32 Bit=1U<<Cpu;
  CONST GIC_DIAG_CONFIG C=Config(Cpu);
  for (UINTN P=0; P<4; ++P) {
    CONST volatile UINT64 *Words=(CONST volatile UINT64 *)(UINTN)(Core->Arena+P*PAGE);
    for (UINTN I=0; I<PAGE/8; ++I) {
      UINTN Off=I*8;
      UINT64 Want=Guard(Cpu,P,I);
      if (P==1 && Off<sizeof(mGicDiagImage)) {
        CONST UINT8 *Src=Off<GIC_DIAG_PATCH_OFFSET ? mGicDiagImage+Off :
                         (CONST UINT8 *)&C+(Off-GIC_DIAG_PATCH_OFFSET);
        CopyMem(&Want,Src,sizeof(Want));
      } else if (P==2 && Off<sizeof(GIC_DIAG_WITNESS)) {
        if (!(mAttempted&Bit)) Want=0;
        else if (!(mObserved&Bit)) continue; /* Late AP may be recording. */
        else if (!mArmIssued || Off<OFFSET_OF(GIC_DIAG_WITNESS,Status) ||
                 (Off>=OFFSET_OF(GIC_DIAG_WITNESS,Target) && Off<=OFFSET_OF(GIC_DIAG_WITNESS,Commit))) {
          CopyMem(&Want,(CONST UINT8 *)&Core->Raw+Off,sizeof(Want));
        } else continue; /* Accounted by the per-command ACK and frozen round records. */
      }
      if (Words[I]!=Want) return FALSE;
    }
  }
  if (mArmed&Bit) {
    ARM_SAMPLE Actual=ReadArm(Witness(Cpu));
    if (CompareMem(&Actual,&Core->Arm,sizeof(Actual))!=0) return FALSE;
  }
  for (UINTN R=0; R<2; ++R) {
    if (!(mAck[R]&Bit)) continue;
    GIC_DIAG_ROUND Actual;
    ReadWords(&Actual,&Witness(Cpu)->Round[R],sizeof(Actual));
    if (CompareMem(&Actual,&Core->Round[R],sizeof(Actual))!=0) return FALSE;
  }
  return TRUE;
}

STATIC BOOLEAN CheckPages(VOID)
{
  mMapMask=mGuardMask=0;
  for (UINTN Cpu=1; Cpu<DIAG_CPUS; ++Cpu) {
    UINT32 Bit=1U<<Cpu;
    if (!(mPrepared&Bit) || !A55Maps(mCore[Cpu].Arena)) continue;
    mMapMask|=Bit;
    if (Contents(Cpu)) mGuardMask|=Bit;
  }
  return mAllocated==mPrepared && mMapMask==mPrepared && mGuardMask==mPrepared;
}

STATIC EFI_STATUS Prepare(UINTN Cpu)
{
  EFI_PHYSICAL_ADDRESS Base=N976N_BOOTSTRAP_HEAP_END-1;
  EFI_STATUS S=gBS->AllocatePages(AllocateMaxAddress,EfiReservedMemoryType,4,&Base);
  if (EFI_ERROR(S)) return S;
  mCore[Cpu].Arena=Base;
  mAllocated|=1U<<Cpu;
  if (!A55ArenaBounds(Base) || !A55Owned(Base)) return EFI_SECURITY_VIOLATION;
  for (UINTN J=1; J<Cpu; ++J) {
    UINT64 Prev=mCore[J].Arena;
    if (Base<Prev+4*PAGE && Prev<Base+4*PAGE) return EFI_SECURITY_VIOLATION;
  }
  mCore[Cpu].Cookie=mCore[0].Cookie ^ (Cpu<<16) ^ Base;
  if (!mCore[Cpu].Cookie) return EFI_NOT_READY;
  S=gDS->SetMemorySpaceAttributes(Base,4*PAGE,EFI_MEMORY_WB|EFI_MEMORY_XP);
  if (EFI_ERROR(S)) return S;
  for (UINTN P=0; P<4; ++P) {
    UINT64 *Words=(VOID *)(UINTN)(Base+P*PAGE);
    for (UINTN I=0; I<PAGE/8; ++I) Words[I]=Guard(Cpu,P,I);
  }
  GIC_DIAG_CONFIG C=Config(Cpu);
  UINT8 *Img=(VOID *)(UINTN)(Base+PAGE);
  CopyMem(Img,mGicDiagImage,sizeof(mGicDiagImage));
  CopyMem(Img+GIC_DIAG_PATCH_OFFSET,&C,sizeof(C));
  ZeroMem((VOID *)(UINTN)(Base+2*PAGE),sizeof(GIC_DIAG_WITNESS));
  WriteBackInvalidateDataCacheRange((VOID *)(UINTN)Base,4*PAGE);
  S=gDS->SetMemorySpaceAttributes(Base,4*PAGE,EFI_MEMORY_UC|EFI_MEMORY_XP);
  if (EFI_ERROR(S)) return S;
  S=gDS->SetMemorySpaceAttributes(Base+PAGE,PAGE,EFI_MEMORY_WB|EFI_MEMORY_RO);
  if (EFI_ERROR(S)) return S;
  InvalidateInstructionCacheRange(Img,PAGE);
  DiagSync();
  mPrepared|=1U<<Cpu;
  return CheckPages() ? EFI_SUCCESS : EFI_SECURITY_VIOLATION;
}

typedef struct { UINT64 Start, Prev; UINTN Stalled; } DEADLINE;

STATIC DEADLINE StartClock(VOID)
{
  UINT64 Now=GetPerformanceCounter();
  DEADLINE D={Now,Now,0};
  return D;
}

STATIC EFI_STATUS Tick(DEADLINE *D, UINT64 *Elapsed)
{
  UINT64 Now=GetPerformanceCounter();
  if (Now<D->Prev) return EFI_DEVICE_ERROR;
  D->Stalled=Now==D->Prev ? D->Stalled+1 : 0;
  D->Prev=Now;
  *Elapsed=(Now-D->Start)/(mFrequency/1000000U);
  if (D->Stalled>=200000) return EFI_DEVICE_ERROR;
  return *Elapsed>=TIMEOUT_US ? EFI_TIMEOUT : EFI_SUCCESS;
}

STATIC EFI_STATUS Observe(UINTN Cpu)
{
  CORE *C=&mCore[Cpu];
  volatile GIC_DIAG_WITNESS *W=Witness(Cpu);
  DEADLINE D=StartClock();
  for (;;) {
    BOOLEAN Done=W->Commit==GIC_DIAG_COMMIT;
    EFI_STATUS S=Tick(&D,&C->WaitUs);
    if (EFI_ERROR(S)) return S;
    if (Done) break;
    CpuPause();
  }
  DiagSync();
  ReadWords(&C->Raw,W,sizeof(C->Raw));
  CONST GIC_DIAG_WITNESS *R=&C->Raw;
  mObserved|=1U<<Cpu;
  mTargets[Cpu]=(UINT8)R->RawTarget;
  C->Fault=TargetFault(mTargets[Cpu]);
  if (!IdentityMatches(Cpu,R->Midr,R->Mpidr)) C->Fault|=GIC_DIAG_IDENTITY;
  if (R->RawTarget>MAX_UINT32 || R->RawPmr>MAX_UINT32 || R->RawCtlr>MAX_UINT32 ||
      R->Magic!=GIC_DIAG_MAGIC || R->Cookie!=C->Cookie || R->Selector!=mSelector[Cpu] ||
      R->Target!=mTargets[Cpu] || R->Commit!=GIC_DIAG_COMMIT || R->Status!=C->Fault ||
      R->CurrentEl!=4 || (R->Sctlr&0x2001005U) || R->Cntfrq!=mFrequency) C->Fault|=DIAG_RECORD;
  /* All mutable fields must still have their prepared values at raw publication. */
  if (R->ReadyPmr || R->ReadyCtlr) C->Fault|=DIAG_RECORD;
  CONST UINT8 *Tail=(CONST UINT8 *)R+OFFSET_OF(GIC_DIAG_WITNESS,Total);
  for (UINTN I=0; I<sizeof(*R)-OFFSET_OF(GIC_DIAG_WITNESS,Total); ++I)
    if (Tail[I]) { C->Fault|=DIAG_RECORD; break; }
  return EFI_SUCCESS;
}

STATIC EFI_STATUS StartAp(UINTN Cpu)
{
  ARM_MONITOR_ARGS Args;
  ZeroMem(&Args,sizeof(Args));
  Args.Arg0=0xc4000003;
  Args.Arg1=mSelector[Cpu];
  Args.Arg2=mCore[Cpu].Arena+PAGE;
  mAttempted|=1U<<Cpu;
  mStage=L"CPU_ON"; mActiveCpu=Cpu; mSmcReturned=FALSE; mLastSmc=0;
  Print(L"CPU%u CPU_ON sel=%x\r\n",(UINT32)Cpu,(UINT32)mSelector[Cpu]);
  DiagSync();
  ArmMonitorCall(&Args);
  mLastSmc=Args.Arg0; mSmcReturned=TRUE;
  if (mLastSmc!=0) return EFI_DEVICE_ERROR;
  mStage=L"RAW";
  return Observe(Cpu);
}

STATIC EFI_STATUS Admit(UINT64 Profile)
{
  if (Profile!=N976N_PLATFORM_PROFILE_PHONE) return EFI_UNSUPPORTED;
  VOID *H=GetFirstGuidHob(&gN976nAcpiAdmissionGuid);
  if (!H || GET_GUID_HOB_DATA_SIZE(H)!=sizeof(N976N_ACPI_ADMISSION) ||
      GetNextGuidHob(&gN976nAcpiAdmissionGuid,GET_NEXT_HOB(H))) return EFI_NOT_FOUND;
  N976N_ACPI_ADMISSION A;
  CopyMem(&A,GET_GUID_HOB_DATA(H),sizeof(A));
  A55_CPU Bsp;
  A55ReadCpu(&Bsp);
  if (!N976nValidateAcpiAdmission(&A,Profile) || A.PsciUseHvc || A.CpuCount!=8 ||
      A.BspMpidr || A.BspInterfaceNumber>=8 || A.GicBase[N976N_ACPI_GICD]!=GICD ||
      A.GicBase[N976N_ACPI_GICC]!=GICC || A.CpuMpidr[7]!=0x101 ||
      Bsp.El!=4 || !IdentityMatches(0,Bsp.Midr,Bsp.Mpidr)) return EFI_ACCESS_DENIED;
  for (UINTN I=0; I<DIAG_CPUS; ++I)
    if (A.CpuMpidr[I]!=mSelector[I]) return EFI_ACCESS_DENIED;
  UINT64 Start,End;
  mFrequency=GetPerformanceCounterProperties(&Start,&End);
  if (mFrequency!=26000000 || A.CounterFrequency!=mFrequency || Start || End!=MAX_UINT64)
    return EFI_UNSUPPORTED;
  EFI_STATUS S=gBS->LocateProtocol(&gEfiMemoryAttributeProtocolGuid,NULL,(VOID **)&mAttributes);
  if (EFI_ERROR(S) || !mAttributes) return EFI_NOT_FOUND;
  if (!A55Page(GICD,&Bsp,FALSE) || !A55Page(GICC,&Bsp,FALSE)) return EFI_SECURITY_VIOLATION;
  CORE *C=&mCore[0];
  C->Cookie=GetPerformanceCounter() ^ 0x4e39373647494332ULL;
  if (!C->Cookie) return EFI_NOT_READY;
  C->Raw.Magic=GIC_DIAG_MAGIC; C->Raw.Cookie=C->Cookie;
  C->Raw.Midr=Bsp.Midr; C->Raw.Mpidr=Bsp.Mpidr;
  C->Raw.CurrentEl=Bsp.El; C->Raw.Sctlr=Bsp.Sctlr; C->Raw.Cntfrq=mFrequency;
  C->Raw.RawTarget=MmioRead32(GICD+0x800);
  C->Raw.RawCtlr=MmioRead32(GICC);
  C->Raw.RawPmr=MmioRead32(GICC+4);
  mTargets[0]=(UINT8)C->Raw.RawTarget;
  C->Fault=TargetFault(mTargets[0]);
  mSender=InterfaceIndex(mTargets[0]);
  if (!C->Fault && mSender!=A.BspInterfaceNumber) C->Fault|=DIAG_BSP_ID;
  C->Raw.Target=mTargets[0]; C->Raw.Status=C->Fault;
  DiagSync();
  C->Raw.Commit=GIC_DIAG_COMMIT;
  mObserved=1;
  return EFI_SUCCESS;
}

STATIC VOID SendSgi(UINT32 Id, UINT8 Targets)
{
  DiagSync();
  MmioWrite32(GICD+0xf00,((UINT32)Targets<<16)|Id);
  DiagSync();
}

STATIC VOID SetCommand(UINT32 Command)
{
  for (UINTN Cpu=1; Cpu<DIAG_CPUS; ++Cpu) Witness(Cpu)->Command=Command;
  DiagWake();
}

/* Only a receiver's ACK seals a snapshot. A missing ACK stays unknown. */
STATIC EFI_STATUS AwaitAck(UINTN Command)
{
  UINT32 *Mask=Command==GIC_DIAG_ARM ? &mArmed : &mAck[Command-1];
  UINT64 Elapsed=0;
  DEADLINE D=StartClock();
  for (;;) {
    for (UINTN Cpu=1; Cpu<DIAG_CPUS; ++Cpu) {
      UINT32 Bit=1U<<Cpu;
      if (*Mask&Bit) continue;
      volatile GIC_DIAG_WITNESS *W=Witness(Cpu);
      if (W->Ack!=Command) continue;
      DiagSync();
      *Mask|=Bit;
      if (W->Status) mCore[Cpu].Fault|=(UINT32)W->Status;
      if (Command==GIC_DIAG_ARM) {
        ARM_SAMPLE *A=&mCore[Cpu].Arm;
        *A=ReadArm(W);
        UINT32 Detail=ArmDetail(A,W->BspInterface);
        if (Detail) mCore[Cpu].Fault|=GIC_DIAG_SETUP;
        if (A->Ctlr>MAX_UINT32 || A->Pmr>255 || A->En0>MAX_UINT32 || A->Prio1>MAX_UINT32 ||
            A->Timer>3 || A->Detail!=Detail || W->Status!=(Detail ? GIC_DIAG_SETUP : 0) ||
            W->Command!=Command || W->BspInterface!=mSender)
          mCore[Cpu].Fault|=DIAG_RECORD|GIC_DIAG_SETUP;
      } else {
        UINTN R=Command-1;
        GIC_DIAG_ROUND *Snapshot=&mCore[Cpu].Round[R];
        ReadWords(Snapshot,&W->Round[R],sizeof(*Snapshot));
        if (W->FenceCount[R]!=1 || W->FrozenTotal!=Snapshot->Total ||
            !TokenMatches(W->FenceIar[R],mSender,GIC_DIAG_FENCE) ||
            W->Status || W->Command!=Command || W->BspInterface!=mSender)
          mBadFence[R]|=Bit;
        STATIC CONST GIC_DIAG_ROUND Empty={0};
        CONST GIC_DIAG_ROUND *Prev=R ? &mCore[Cpu].Round[0] : &Empty;
        if (!(mBadFence[R]&Bit) && RoundMatches(Snapshot,Prev,Command,Cpu,mSender)) mPass[R]|=Bit;
      }
    }
    EFI_STATUS S=Tick(&D,&Elapsed);
    if (EFI_ERROR(S)) return S;
    if (*Mask==DIAG_AP_MASK) return EFI_SUCCESS;
    CpuPause();
  }
}

STATIC EFI_STATUS Trial(UINTN Round)
{
  UINTN Cpu=Round==1 ? 1 : 6;
  UINT32 Id=Round==1 ? GIC_DIAG_SGI1 : GIC_DIAG_SGI6;
  SetCommand((UINT32)Round);
  SendSgi(Id,mTargets[Cpu]);
  DEADLINE D=StartClock();
  UINT64 Us=0;
  while (Us<RAW_WAIT_US) {
    EFI_STATUS S=Tick(&D,&Us);
    if (EFI_ERROR(S)) return S;
    CpuPause();
  }
  SendSgi(GIC_DIAG_FENCE,mApTargets);
  return AwaitAck(Round);
}

STATIC EFI_STATUS Run(UINT64 Profile)
{
  if (mEntered) return EFI_ALREADY_STARTED;
  mEntered=TRUE;
  EFI_STATUS S=Admit(Profile);
  if (EFI_ERROR(S)) return S;
  mStage=L"PREPARE";
  for (UINTN Cpu=1; Cpu<DIAG_CPUS; ++Cpu) {
    mActiveCpu=Cpu;
    S=Prepare(Cpu);
    if (EFI_ERROR(S)) return S;
  }
  for (UINTN Cpu=1; Cpu<DIAG_CPUS; ++Cpu) {
    S=StartAp(Cpu);
    if (!CheckPages()) { mStage=L"POSTCHECK"; return EFI_SECURITY_VIOLATION; }
    if (EFI_ERROR(S)) return S;
  }
  mStage=L"TARGETS"; mActiveCpu=0;
  UINT32 Duplicates=DuplicateMask(mTargets,mObserved);
  UINT32 Faults=0;
  for (UINTN Cpu=0; Cpu<DIAG_CPUS; ++Cpu) {
    if (Duplicates&(1U<<Cpu)) mCore[Cpu].Fault|=DIAG_DUP;
    Faults|=mCore[Cpu].Fault;
    if (Cpu) mApTargets|=mTargets[Cpu];
  }
  if (mObserved!=0x7f || Faults) return EFI_COMPROMISED_DATA;
  mStage=L"ARM"; mArmIssued=TRUE;
  for (UINTN Cpu=1; Cpu<DIAG_CPUS; ++Cpu) Witness(Cpu)->BspInterface=mSender;
  SetCommand(GIC_DIAG_ARM);
  S=AwaitAck(GIC_DIAG_ARM);
  if (EFI_ERROR(S)) return S;
  for (UINTN Cpu=1; Cpu<DIAG_CPUS; ++Cpu) if (mCore[Cpu].Fault) return EFI_DEVICE_ERROR;
  for (UINTN R=1; R<=2; ++R) {
    mStage=R==1 ? L"SGI1" : L"SGI6";
    if (!CheckPages()) { mStage=L"POSTCHECK"; return EFI_SECURITY_VIOLATION; }
    S=Trial(R);
    if (EFI_ERROR(S)) return S;
    if (mBadFence[R-1]) return EFI_COMPROMISED_DATA;
  }
  mStage=L"RESULT";
  if (mPass[0]!=DIAG_AP_MASK || mPass[1]!=DIAG_AP_MASK) return EFI_COMPROMISED_DATA;
  mStage=L"DONE";
  return EFI_SUCCESS;
}

STATIC EFI_STATUS Finish(EFI_STATUS S)
{
  if (mPrepared && !CheckPages()) {
    mStage=L"POSTCHECK";
    return EFI_SECURITY_VIOLATION;
  }
  return S;
}

STATIC VOID ShowArmCpu(UINTN Cpu)
{
  if (!(mArmed & (1U<<Cpu))) {
    Print(L"%u:--",(UINT32)Cpu);
    return;
  }
  CONST ARM_SAMPLE *A=&mCore[Cpu].Arm;
  Print(L"%u:%08x/%02x/%08x/%08x/%x/%02x",(UINT32)Cpu,(UINT32)A->Ctlr,
        (UINT32)(A->Pmr & 255),(UINT32)A->En0,(UINT32)A->Prio1,
        (UINT32)(A->Timer & 3),(UINT32)(A->Detail & 255));
}

STATIC VOID ShowArm(VOID)
{
  Print(L"ARM ");
  if (!mArmIssued) {
    Print(L"--\r\n");
    return;
  }
  UINTN Failed=0, Missing=0;
  for (UINTN I=1; I<DIAG_CPUS; ++I) {
    if (!(mArmed & (1U<<I))) {
      if (!Missing) Missing=I;
    } else if (mCore[I].Fault && !Failed) Failed=I;
  }
  if (Failed || Missing) {
    if (Failed) ShowArmCpu(Failed);
    if (Failed && Missing) Print(L" ");
    if (Missing) ShowArmCpu(Missing);
  } else {
    ShowArmCpu(1); Print(L" "); ShowArmCpu(6);
  }
  Print(L"\r\n");
}

STATIC VOID ShowRound(UINT64 Total, UINT64 Data, UINT64 Iar, UINT64 Last)
{
  /* Keep a corrupt or storm-sized counter from wrapping the photograph. */
  if (Total>MAX_UINT32 || Data>MAX_UINT32 || Iar>MAX_UINT32 || Last>MAX_UINT32)
    Print(L"OVF");
  else Print(L"%x/%x %08x %08x",(UINT32)Total,(UINT32)Data,(UINT32)Iar,(UINT32)Last);
}

STATIC VOID Show(EFI_STATUS S)
{
  gST->ConOut->ClearScreen(gST->ConOut);
  Print(L"N976N SEC90 GIC/SGI  %s %s  %016Lx\r\n",
        EFI_ERROR(S)?L"STOP":L"PASS",mStage,(UINT64)S);
  Print(L"CPU MIDR     MPIDR     rawIT0   tg f    K us\r\n");
  for (UINTN I=0; I<DIAG_CPUS; ++I) {
    CORE *C=&mCore[I];
    if (!(mObserved&(1U<<I))) { Print(L"%u   --\r\n",(UINT32)I); continue; }
    Print(L"%u %08Lx %08Lx %08Lx %02x %03x %u %Lu\r\n",(UINT32)I,C->Raw.Midr,
          C->Raw.Mpidr,C->Raw.RawTarget,(UINT32)mTargets[I],C->Fault,
          (UINT32)(C->Raw.Commit==GIC_DIAG_COMMIT && C->Raw.Cookie==C->Cookie),C->WaitUs);
  }
  CONST CHAR16 *Pair=L"UNKNOWN";
  if ((mObserved&0x42)==0x42)
    Pair=((mCore[1].Raw.Mpidr^mCore[6].Raw.Mpidr)&DIAG_AFFINITY) ? L"DIFF" : L"DUP";
  Print(L"aff1/6 %Lx/%Lx %s  observed=%02x arm=%02x\r\n",
        mCore[1].Raw.Mpidr&DIAG_AFFINITY,mCore[6].Raw.Mpidr&DIAG_AFFINITY,Pair,mObserved,mArmed);
  ShowArm();
  Print(L"CPU R1 all/5 iar5 last          R2 all/6 iar6 last (hex)\r\n");
  for (UINTN I=1; I<DIAG_CPUS; ++I) {
    UINT32 B=1U<<I;
    CONST GIC_DIAG_ROUND *A=&mCore[I].Round[0], *Z=&mCore[I].Round[1];
    Print(L"%u   ",(UINT32)I);
    if (mAck[0]&B) ShowRound(A->Total,A->Count1,A->Iar1,A->LastIar);
    else Print(L"--/-- -------- --------");
    Print(L"  ");
    if ((mAck[1]&B) && Z->Total>=A->Total && Z->Count6>=A->Count6) {
      UINT64 N=Z->Total-A->Total, N6=Z->Count6-A->Count6;
      ShowRound(N,N6,N6 ? Z->Iar6 : 0ULL,N ? Z->LastIar : 0ULL);
    } else Print(L"--/-- -------- --------");
    Print(L"\r\n");
  }
  Print(L"ack %02x/%02x pass %02x/%02x badFence %02x/%02x\r\n",
        mAck[0],mAck[1],mPass[0],mPass[1],mBadFence[0],mBadFence[1]);
  Print(L"map %02x guard %02x try %02x cpu %u smc %u/%Lx\r\n",
        mMapMask,mGuardMask,mAttempted,(UINT32)mActiveCpu,(UINT32)mSmcReturned,mLastSmc);
}

VOID N976nGicSgiPhoto(UINT64 Profile)
{
  EFI_STATUS S=Finish(Run(Profile));
  Show(S);
  for (;;) {
#ifdef N976N_A55_HOST_TEST
    CpuPause();
#else
    __asm__ volatile("wfe" ::: "memory");
#endif
  }
}
