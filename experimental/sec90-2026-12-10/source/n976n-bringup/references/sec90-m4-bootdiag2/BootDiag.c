/* SPDX-License-Identifier: MIT. SEC90 BOOT-only comparison; no OS handoff. */
#include <PiDxe.h>
#include <N976nAcpiPlatform.h>
#include <N976nA55Entry.h>
#include <N976nRamRanges.h>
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
#include "DiagAbi.h"

#define PAGE 4096U
#define ARENA_PAGES 8U
#define GICD 0x10101000U
#define GICC 0x10102000U
#define ROUNDS 64U
#define ALL_AP 0x7cU
#define ID_COUNT 11U
#define TIMEOUT_US 500000U
#define ADDRESS_MASK 0xff00ffffffULL
#define MAIL_EMPTY 0xffffffffU

extern CONST UINT8 N976nDiagExtraStart[],N976nDiagExtraArrival[],N976nDiagExtraEnd[],N976nDiagLdapr[];
STATIC EFI_MEMORY_ATTRIBUTE_PROTOCOL *mAttributes;
#include "BootDiagPages.h"

typedef struct {
  UINT64 State, Esr, Elr, Value, Done, SavedVbar, RestoredVbar, SavedDaif, RestoredDaif;
  BOOLEAN Requested, Frozen;
} ISA_OBSERVATION;
typedef struct {
  UINT64 ExpectedAck, ActualAck, ApError, Step, BeforeSctlr, Root, Tcr, Mair, Sctlr, At, Par;
  UINT32 Mismatch, Source;
} TRANSLATION_OBSERVATION;
typedef struct {
  ISA_OBSERVATION Isa;
  TRANSLATION_OBSERVATION Translation;
  UINT64 Base, Id[ID_COUNT], ParkUs, MailId, Accepted, Arrival, ArrMidr, ArrMpidr;
  N976N_A55_ENTRY_WITNESS Initial;
  BOOLEAN Prepared, Started, Parked, Published, Arrived, Configured;
} AP;
typedef struct { UINT64 Round, Direction, Want, Got, TimeUs, Reason; BOOLEAN Complete; } TRIAL;
STATIC AP mCpu[7];
STATIC TRIAL mLow[7];
STATIC REGIME mRegs;
STATIC UINT64 mLowPage,mStart,mTime,mLastCpu,mPreparing;
STATIC UINT32 mGuardMask,mMapMask,mIdMask,mDeclared;
STATIC BOOLEAN mInventoryValid;
STATIC BOOLEAN mEntered,mLowPrepared,mHighSkip;
STATIC BOOLEAN mBspParValid,mPostFailed,mIsaStage;
STATIC UINT64 mBspPar;
STATIC CONST CHAR16 *mStage=L"ADMIT";
STATIC UINTN mProdSize,mPatch,mExtraSize;
STATIC CONST UINTN mPhysical[5]={2,3,4,5,6};
STATIC CONST UINTN mMeasured[3]={0,4,6};
STATIC CONST CHAR16 *CONST mNames[ID_COUNT]={
 L"MIDR",L"MPIDR",L"ISAR0",L"ISAR1",L"PFR0",L"MMFR0",L"MMFR1",L"CTR",L"DCZID",L"PFR1",L"MMFR2"
};

#ifndef N976N_DIAG_HOST
STATIC VOID ReadIds(UINT64 *Id) {
#define READ_ID(N,R) __asm__ volatile("mrs %0," #R : "=r"(Id[N]))
  READ_ID(0,MIDR_EL1); READ_ID(1,MPIDR_EL1); READ_ID(2,ID_AA64ISAR0_EL1);
  READ_ID(3,ID_AA64ISAR1_EL1); READ_ID(4,ID_AA64PFR0_EL1);
  READ_ID(5,ID_AA64MMFR0_EL1); READ_ID(6,ID_AA64MMFR1_EL1); READ_ID(7,CTR_EL0);
  READ_ID(8,DCZID_EL0); READ_ID(9,ID_AA64PFR1_EL1); READ_ID(10,ID_AA64MMFR2_EL1);
#undef READ_ID
}
STATIC VOID Sync(VOID) { __asm__ volatile("dsb sy" ::: "memory"); }
STATIC VOID Wake(VOID) { __asm__ volatile("dsb sy\n\tsev" ::: "memory"); }
#else
STATIC VOID ReadIds(UINT64 *Id);
STATIC VOID Sync(VOID);
STATIC VOID Wake(VOID);
#endif

STATIC VOID Show(CONST CHAR16 *State,EFI_STATUS Status);
STATIC BOOLEAN LowParMatches(UINT64 Par,UINT64 Page) {
  return !(Par&1) && (Par&0x0000fffffffff000ULL)==Page &&
         (Par>>56)==0xff && ((Par>>7)&3)==3;
}
STATIC BOOLEAN Measured(UINTN P) { return P==4 || P==6; }
// Only called on a checked, owned identity-mapped page at EL1.
#ifndef N976N_DIAG_HOST
__attribute__((noinline,used)) UINT64 N976nDiagBspPar(UINT64 Va) {
  UINT64 Result,Saved,Mask;
  __asm__ volatile(
    "mrs %2,daif\n\tmsr daifset,#0xf\n\tisb\n\tmrs %1,par_el1\n\t"
    "at s1e1w,%3\n\tisb\n\tmrs %0,par_el1\n\tmsr par_el1,%1\n\tisb\n\tmsr daif,%2\n\tisb"
    : "=&r"(Result),"=&r"(Saved),"=&r"(Mask) : "r"(Va) : "memory");
  return Result;
}
#else
STATIC UINT64 N976nDiagBspPar(UINT64 Va);
#endif
STATIC UINT64 Selector(UINTN P) { return P==6 ? 0x100 : P; }
STATIC UINT64 Affinity(UINTN P) { return P==6 ? 0x100 : P*256; }
STATIC BOOLEAN Identity(UINTN P,UINT64 Midr,UINT64 Mpidr) {
  if (Midr>MAX_UINT32 || (Mpidr&ADDRESS_MASK)!=Affinity(P) ||
      ((Mpidr&BIT24)!=0)!=(P!=6)) return FALSE;
  if (P==6) return (Midr&0xfffffff0)==0x531f0030;
  return (Midr&0xff00fff0)==(P<4 ? 0x4100d050 : 0x4100d0a0);
}
STATIC UINT64 Guard(UINTN P,UINTN Page,UINTN Word) {
  return 0x4244475541524400ULL ^ ((UINT64)P<<32) ^ ((UINT64)Page<<16) ^ Word;
}
STATIC volatile UINT64 *Field(UINTN P, UINTN Off) {
  return (volatile UINT64 *)(UINTN)(mCpu[P].Base+2*PAGE+Off);
}
STATIC volatile UINT64 *Shared(UINTN Off) {
  return (volatile UINT64 *)(UINTN)(mLowPage+Off);
}
STATIC UINT64 Mail(UINTN P) { return mCpu[P].Base+4*PAGE; }

STATIC BOOLEAN ImageBounds(VOID) {
  UINTN S=(UINTN)N976nA55EntryStart,E=(UINTN)N976nA55EntryEnd,C=(UINTN)N976nA55EntryConfig;
  UINTN X=(UINTN)N976nDiagExtraStart,Y=(UINTN)N976nDiagExtraEnd,A=(UINTN)N976nDiagExtraArrival;
  if (E<=S || C<S || C>=E || E-C!=sizeof(N976N_A55_ENTRY_CONFIG) || E-S>BD_PREFIX ||
      ((C|S|X|E)&7) || Y<=X || Y-X>PAGE-BD_PREFIX || A<X || A-X!=BD_ARRIVAL-BD_PREFIX)
    return FALSE;
  mProdSize=E-S; mPatch=C-S; mExtraSize=Y-X;
  return TRUE;
}

STATIC N976N_A55_ENTRY_CONFIG Config(UINTN P) {
  N976N_A55_ENTRY_CONFIG C={N976N_A55_ENTRY_CONFIG_MAGIC,mCpu[P].Base+2*PAGE,
    Affinity(P),Selector(P),Mail(P),GICD,GICC};
  return C;
}

/* Compare every immutable byte, including the partial final word of the
 * second assembly fragment. Only the published mailbox and described
 * mutable records are exempted while an AP can still be writing. */
STATIC BOOLEAN Guarded(UINTN P) {
  CONST AP *A=&mCpu[P];
  N976N_A55_ENTRY_CONFIG C=Config(P);
  for (UINTN Pg=0;Pg<ARENA_PAGES;++Pg) {
    CONST volatile UINT64 *Words=(CONST volatile UINT64 *)(UINTN)(A->Base+Pg*PAGE);
    for (UINTN J=0;J<PAGE/8;++J) {
      UINTN O=8*J;
      UINT64 Want=Guard(P,Pg,J);
      if (Pg==1 && O<mProdSize) {
        CONST UINT8 *Src=O>=mPatch ? (CONST UINT8 *)&C+(O-mPatch) : N976nA55EntryStart+O;
        CopyMem(&Want,Src,8);
      } else if (Pg==1 && Measured(P) && O>=BD_PREFIX && O<BD_PREFIX+mExtraSize) {
        UINTN N=MIN(8,BD_PREFIX+mExtraSize-O);
        CopyMem(&Want,N976nDiagExtraStart+(O-BD_PREFIX),N);
      } else if (Pg==2 && O<sizeof(A->Initial)) {
        if (!A->Started) Want=0;
        else if (!A->Parked) continue;
        else if (O==N976N_A55_W_RESERVED1_OFF && A->Published) {
          UINT64 Val=Words[J];
          if (Val!=0x574a && (A->Arrived || Val!=0)) return FALSE;
          continue;
        } else CopyMem(&Want,(CONST UINT8 *)&A->Initial+O,8);
      } else if (Pg==2 && Measured(P) && O>=BD_IDS && O<BD_EXT_END) {
        if (O<BD_IDS_DONE && A->Parked)
          Want=A->Id[(O-BD_IDS)/8];
        else if (O==BD_IDS_DONE && A->Parked) Want=BD_ID_MARK;
        else if (O==BD_TTBR) Want=A->Configured ? mRegs.Root : 0;
        else if (O==BD_TCR) Want=A->Configured ? mRegs.Tcr : 0;
        else if (O==BD_MAIR) Want=A->Configured ? mRegs.Mair : 0;
        else if (O==BD_PAGE0) Want=A->Configured ? mLowPage : 0;
        else if (O==BD_PAGE1 || O==BD_PAGE2) Want=0;
        else if (O==BD_ROUNDS) Want=A->Configured ? ROUNDS : 0;
        else if (O==BD_ARR_DONE && A->Arrived) Want=BD_ARR_MARK;
        else if (O==BD_ARR_MIDR && A->Arrived) Want=A->ArrMidr;
        else if (O==BD_ARR_MPIDR && A->Arrived) Want=A->ArrMpidr;
        else if (O==BD_ARR_MAIL && A->Arrived) Want=Mail(P);
        else if (O>=BD_ISA_STATE && O<=BD_ISA_RESTORED_DAIF && A->Isa.Frozen)
          CopyMem(&Want,(CONST UINT8 *)&A->Isa+(O-BD_ISA_STATE),8);
        else if (O>=BD_ISA_STATE && O<=BD_ISA_RESTORED_DAIF && !A->Isa.Requested) Want=0;
        else if (A->Started) continue;
        else Want=0;
      } else if (Pg==4 && O<16) {
        if (A->Published) {
          if (!O && Words[J]!=P) return FALSE;
          if (O && Words[J]!=0 && (A->Arrived || Words[J]!=A->Base+PAGE+BD_ARRIVAL)) return FALSE;
          continue;
        }
        Want=O ? 0 : MAIL_EMPTY;
      }
      if (Words[J]!=Want) return FALSE;
    }
  }
  return TRUE;
}

STATIC BOOLEAN MapArena(UINTN P) {
  UINT64 Base=mCpu[P].Base;
  if (!InHeap(Base,ARENA_PAGES) || !Owned(Base,ARENA_PAGES)) return FALSE;
  for (UINTN J=0;J<ARENA_PAGES;++J)
    if (!PageAttributes(Base+J*PAGE,&mRegs,J==1 ? DiagCode : DiagDevice)) return FALSE;
  return TRUE;
}

STATIC BOOLEAN LowGuards(VOID) {
  for (UINTN I=0;I<PAGE/8;++I) {
    UINTN O=8*I;
    if (O==BD_REQ_DATA || O==BD_REQ_SEQ || O==BD_RSP_DATA || O==BD_RSP_SEQ) continue;
    if (*Shared(O)!=Guard(0,0,I)) return FALSE;
  }
  return TRUE;
}

STATIC BOOLEAN Postcheck(VOID) {
  mMapMask=mGuardMask=0;
  for (UINTN I=0;I<5;++I) {
    UINTN P=mPhysical[I];
    if (!mCpu[P].Prepared) continue;
    if (!MapArena(P)) return FALSE;
    mMapMask|=1U<<P;
    if (!Guarded(P)) return FALSE;
    mGuardMask|=1U<<P;
  }
  return !mLowPrepared || (InHeap(mLowPage,1) && Owned(mLowPage,1) &&
    PageAttributes(mLowPage,&mRegs,DiagWriteBack) && LowGuards());
}

STATIC EFI_STATUS Reserve(UINTN Count, UINT64 *Where) {
  EFI_PHYSICAL_ADDRESS B=N976N_BOOTSTRAP_HEAP_END-1;
  EFI_STATUS S=gBS->AllocatePages(AllocateMaxAddress,EfiReservedMemoryType,Count,&B);
  if (EFI_ERROR(S)) return S;
  if (!InHeap(B,Count) || !Owned(B,Count)) return EFI_SECURITY_VIOLATION;
  for (UINTN I=0;I<5;++I) {
    CONST UINT64 Old=mCpu[mPhysical[I]].Base;
    if (Old && B<Old+ARENA_PAGES*PAGE && Old<B+Count*PAGE) return EFI_SECURITY_VIOLATION;
  }
  *Where=B;
  return EFI_SUCCESS;
}

STATIC EFI_STATUS PrepareAp(UINTN P) {
  EFI_STATUS S=Reserve(ARENA_PAGES,&mCpu[P].Base);
  if (EFI_ERROR(S)) return S;
  UINT64 B=mCpu[P].Base;
  S=gDS->SetMemorySpaceAttributes(B,ARENA_PAGES*PAGE,EFI_MEMORY_WB|EFI_MEMORY_XP);
  if (EFI_ERROR(S)) return S;
  for (UINTN Pg=0;Pg<ARENA_PAGES;++Pg)
    for (UINTN I=0;I<PAGE/8;++I)
      ((UINT64 *)(UINTN)(B+Pg*PAGE))[I]=Guard(P,Pg,I);
  UINT8 *Code=(VOID *)(UINTN)(B+PAGE);
  N976N_A55_ENTRY_CONFIG C=Config(P);
  CopyMem(Code,N976nA55EntryStart,mProdSize);
  CopyMem(Code+mPatch,&C,sizeof(C));
  ZeroMem((VOID *)Field(P,0),sizeof(N976N_A55_ENTRY_WITNESS));
  if (Measured(P)) {
    CopyMem(Code+BD_PREFIX,N976nDiagExtraStart,mExtraSize);
    ZeroMem((VOID *)Field(P,BD_IDS),BD_EXT_END-BD_IDS);
  }
  ((UINT64 *)(UINTN)Mail(P))[0]=MAIL_EMPTY;
  ((UINT64 *)(UINTN)Mail(P))[1]=0;
  WriteBackInvalidateDataCacheRange((VOID *)(UINTN)B,ARENA_PAGES*PAGE);
  S=gDS->SetMemorySpaceAttributes(B,ARENA_PAGES*PAGE,EFI_MEMORY_UC|EFI_MEMORY_XP);
  if (EFI_ERROR(S)) return S;
  S=gDS->SetMemorySpaceAttributes(B+PAGE,PAGE,EFI_MEMORY_WB|EFI_MEMORY_RO);
  if (EFI_ERROR(S)) return S;
  InvalidateInstructionCacheRange(Code,PAGE);
  Sync();
  mCpu[P].Prepared=TRUE;
  return MapArena(P) && Guarded(P) ? EFI_SUCCESS : EFI_SECURITY_VIOLATION;
}

STATIC EFI_STATUS PrepareLow(VOID) {
  EFI_STATUS S=Reserve(1,&mLowPage);
  if (EFI_ERROR(S)) return S;
  // Force an owned page-sized permission transition even if it previously
  // belonged to a uniform WB block. Only the final verified leaf is shared.
  S=gDS->SetMemorySpaceAttributes(mLowPage,PAGE,EFI_MEMORY_WB|EFI_MEMORY_RO|EFI_MEMORY_XP);
  if (EFI_ERROR(S)) return S;
  S=gDS->SetMemorySpaceAttributes(mLowPage,PAGE,EFI_MEMORY_WB|EFI_MEMORY_XP);
  if (EFI_ERROR(S)) return S;
  if (!Owned(mLowPage,1) || !PageAttributes(mLowPage,&mRegs,DiagWriteBack)) return EFI_SECURITY_VIOLATION;
  mBspPar=N976nDiagBspPar(mLowPage); mBspParValid=TRUE;
  if (!LowParMatches(mBspPar,mLowPage)) return EFI_SECURITY_VIOLATION;
  for (UINTN I=0;I<PAGE/8;++I) *Shared(8*I)=Guard(0,0,I);
  // All firmware page/attribute changes precede sharing the BSP tables.
  WriteBackInvalidateDataCacheRange((VOID *)(UINTN)mLowPage,PAGE);
  mLowPrepared=TRUE;
  Sync();
  return EFI_SUCCESS;
}

STATIC EFI_STATUS Admit(UINT64 Profile) {
  if (Profile!=N976N_PLATFORM_PROFILE_PHONE || !ImageBounds()) return EFI_UNSUPPORTED;
  VOID *H=GetFirstGuidHob(&gN976nAcpiAdmissionGuid);
  if (!H || GET_GUID_HOB_DATA_SIZE(H)!=sizeof(N976N_ACPI_ADMISSION) ||
      GetNextGuidHob(&gN976nAcpiAdmissionGuid,GET_NEXT_HOB(H))) return EFI_NOT_FOUND;
  N976N_ACPI_ADMISSION A;
  CopyMem(&A,GET_GUID_HOB_DATA(H),sizeof(A));
  if (!N976nValidateAcpiAdmission(&A,Profile) || A.PsciUseHvc || A.CpuCount!=8 ||
      A.BspMpidr || A.BspInterfaceNumber || A.GicBase[N976N_ACPI_GICD]!=GICD ||
      A.GicBase[N976N_ACPI_GICC]!=GICC) return EFI_ACCESS_DENIED;
  for (UINTN P=0;P<8;++P)
    if (A.CpuMpidr[P]!=(P<6 ? P : 0x100+P-6)) return EFI_ACCESS_DENIED;
  UINT64 Start,End;
  if (GetPerformanceCounterProperties(&Start,&End)!=26000000 || Start || End!=MAX_UINT64 ||
      A.CounterFrequency!=26000000) return EFI_UNSUPPORTED;
  EFI_STATUS S=gBS->LocateProtocol(&gEfiMemoryAttributeProtocolGuid,NULL,(VOID **)&mAttributes);
  if (EFI_ERROR(S) || !mAttributes) return EFI_NOT_FOUND;
  ReadRegime(&mRegs);
  if (!IdentityLeaf(GICD,&mRegs,DiagDevice) || !IdentityLeaf(GICC,&mRegs,DiagDevice) ||
      (MmioRead32(GICD+0x800)&255)!=1) return EFI_SECURITY_VIOLATION;
  ReadIds(mCpu[0].Id);
  if (!Identity(0,mCpu[0].Id[0],mCpu[0].Id[1])) return EFI_ACCESS_DENIED;
  mIdMask=1;
  mStart=GetPerformanceCounter();
  return EFI_SUCCESS;
}

// D holds this wait's start, previous tick and number of equal-tick samples.
enum { BdWaiting, BdMatched, BdApError, BdClockRegress, BdClockStall, BdTimeout,
       BdConfiguration, BdApPar };
__attribute__((noinline,used))
UINT32 N976nDiagObserve(UINT64 Want,UINT64 Got,UINT64 Error,UINT64 Now,UINT64 Origin,UINT64 *D) {
  if (Error) return BdApError;
  if (Now<D[1] || Now<D[0] || Now<Origin) return BdClockRegress;
  D[2]=(Now==D[1]) ? D[2]+1 : 0;
  D[1]=Now;
  if (D[2]>=200000) return BdClockStall;
  if (Now-D[0]>=26ULL*TIMEOUT_US) return BdTimeout;
  return Got==Want ? BdMatched : BdWaiting;
}

typedef struct { UINT64 Value[3]; } DEADLINE;
STATIC DEADLINE Clock(VOID) {
  UINT64 Now=GetPerformanceCounter();
  DEADLINE D={{Now,Now,0}};
  return D;
}
STATIC UINT32 Sample(DEADLINE *D,UINT64 Want,UINT64 Got,UINT64 Error) {
  UINT64 Now=GetPerformanceCounter();
  UINT32 Result=N976nDiagObserve(Want,Got,Error,Now,mStart,D->Value);
  if (Now>=mStart && Result!=BdClockRegress) mTime=MAX(mTime,(Now-mStart)/26);
  return Result;
}
STATIC EFI_STATUS WaitStatus(UINT32 Result) {
  if (Result==BdTimeout) return EFI_TIMEOUT;
  return Result>=BdApError ? EFI_DEVICE_ERROR : EFI_SUCCESS;
}
STATIC EFI_STATUS Await(UINTN P,UINTN Off,UINT64 Want,BOOLEAN CheckError) {
  DEADLINE D=Clock();
  for (;;) {
    UINT64 Value=*Field(P,Off);
    UINT64 Error=CheckError ? *Field(P,BD_ERROR) : 0;
    UINT32 Result=Sample(&D,Want,Value,Error);
    if (Result!=BdWaiting) {
      Sync();
      if (Off==BD_ACK) {
        TRANSLATION_OBSERVATION *T=&mCpu[P].Translation;
        T->ExpectedAck=Want; T->ActualAck=Value; T->ApError=Error; T->Source=Result;
      }
      if (Off==BD_FINISHED && Result!=BdMatched) {
        mCpu[P].Translation.Source=Result;
        mCpu[P].Translation.ApError=Error;
      }
      return WaitStatus(Result);
    }
    CpuPause();
  }
}
STATIC EFI_STATUS Park(UINTN P) {
  ARM_MONITOR_ARGS Args;
  AP *A=&mCpu[P];
  ZeroMem(&Args,sizeof(Args));
  Args.Arg0=0xc4000003; Args.Arg1=Selector(P);
  Args.Arg2=A->Base+PAGE+(Measured(P)?BD_PREFIX:0);
  A->Started=TRUE;
  Sync(); ArmMonitorCall(&Args);
  if (Args.Arg0) return EFI_DEVICE_ERROR;
  EFI_STATUS S=Await(P,N976N_A55_W_PARKED_OFF,N976N_A55_ENTRY_PARKED,FALSE);
  if (EFI_ERROR(S)) return S;
  A->ParkUs=mTime;
  // Read only aligned words from the Device-nGnRnE witness.
  for (UINTN J=0;J<sizeof(A->Initial)/8;++J) {
    UINT64 Value=*Field(P,J*8);
    CopyMem((UINT8 *)&A->Initial+J*8,&Value,8);
  }
  CONST N976N_A55_ENTRY_WITNESS *W=&A->Initial;
  if (W->Magic!=N976N_A55_ENTRY_MAGIC || W->Version!=N976N_A55_ENTRY_VERSION ||
      W->Bytes!=sizeof(*W) || W->CurrentEl!=4 || (W->Sctlr&0x02001005) ||
      W->ExpectedAffinity!=Affinity(P) || W->CpuOnTarget!=Selector(P) ||
      W->Status || W->Reserved1 || W->Cntfrq!=26000000 || W->GicInterface!=P ||
      W->GicTarget!=(1ULL<<P) || !(W->GicCtlr&1) || W->GicPmr<=0x80 ||
      (W->TimerControl&1) || (W->ReadyDaif&0x3c0)!=0x3c0 ||
      !Identity(P,W->Midr,W->Mpidr)) return EFI_COMPROMISED_DATA;
  if (Measured(P)) {
    if (*Field(P,BD_IDS_DONE)!=BD_ID_MARK) return EFI_NOT_READY;
    for (UINTN N=0;N<ID_COUNT;++N) A->Id[N]=*Field(P,BD_IDS+8*N);
    if (A->Id[0]!=W->Midr || A->Id[1]!=W->Mpidr) return EFI_COMPROMISED_DATA;
    mIdMask|=1U<<P;
  }
  A->Parked=TRUE; mLastCpu=P;
  return EFI_SUCCESS;
}

STATIC EFI_STATUS Release(UINTN P) {
  AP *A=&mCpu[P];
  volatile UINT64 *M=(volatile UINT64 *)(UINTN)Mail(P);
  if (M[0]!=MAIL_EMPTY || M[1]!=0 || *Field(P,BD_ARR_DONE) || *Field(P,N976N_A55_W_RESERVED1_OFF))
    return EFI_COMPROMISED_DATA;
  A->Published=TRUE;
  M[1]=A->Base+PAGE+BD_ARRIVAL; Sync();
  volatile UINT32 *Id=(volatile UINT32 *)(UINTN)Mail(P);
  *Id=(UINT32)P; A->MailId=*Id; Sync();
  MmioWrite32(GICD+0xf00,(1U<<(16+P))|5U); Sync();
  EFI_STATUS S=Await(P,BD_ARR_DONE,BD_ARR_MARK,FALSE);
  A->Accepted=*Field(P,N976N_A55_W_RESERVED1_OFF);
  A->Arrival=*Field(P,BD_ARR_DONE);
  A->ArrMidr=*Field(P,BD_ARR_MIDR); A->ArrMpidr=*Field(P,BD_ARR_MPIDR);
  if (EFI_ERROR(S)) return S;
  if (A->MailId!=P || A->Accepted!=0x574a || A->Arrival!=BD_ARR_MARK ||
      A->ArrMidr!=A->Id[0] || A->ArrMpidr!=A->Id[1] ||
      *Field(P,BD_ARR_MAIL)!=Mail(P) || M[0]!=P || M[1]!=0) return EFI_COMPROMISED_DATA;
  A->Arrived=TRUE; mLastCpu=P;
  return EFI_SUCCESS;
}
STATIC VOID Command(UINTN P,UINT64 Cmd) {
  Sync(); *Field(P,BD_CMD)=Cmd; Wake();
}
STATIC_ASSERT(OFFSET_OF(ISA_OBSERVATION,RestoredDaif)==BD_ISA_RESTORED_DAIF-BD_ISA_STATE,
              "ISA observation layout must match witness");
STATIC EFI_STATUS ReadIsa(UINTN P) {
  ISA_OBSERVATION *I=&mCpu[P].Isa;
  DEADLINE D=Clock();
  UINT32 Wait;
  for (;;) {
    UINT64 Done=*Field(P,BD_ISA_DONE);
    UINT64 State=*Field(P,BD_ISA_STATE);
    Wait=Sample(&D,BD_ISA_MARK,Done,0);
    if (State==4 || Wait!=BdWaiting) break;
    CpuPause();
  }
  Sync();
  for (UINTN Off=BD_ISA_STATE;Off<=BD_ISA_RESTORED_DAIF;Off+=8) {
    UINT64 Word=*Field(P,Off);
    CopyMem((UINT8 *)I+(Off-BD_ISA_STATE),&Word,8);
  }
  I->Frozen=I->Done==BD_ISA_MARK || I->State==4;
  if (EFI_ERROR(WaitStatus(Wait))) return WaitStatus(Wait);
  if (I->Done!=BD_ISA_MARK || I->SavedVbar!=I->RestoredVbar || I->SavedDaif!=I->RestoredDaif ||
      I->Elr!=BD_PREFIX+((UINTN)N976nDiagLdapr-(UINTN)N976nDiagExtraStart))
    return EFI_COMPROMISED_DATA;
  if (I->State==2 && I->Value==BD_ISA_SENTINEL) return EFI_SUCCESS;
  if (P==6 && I->State==3 && (I->Esr>>25)==1) return EFI_SUCCESS;
  return EFI_COMPROMISED_DATA;
}

STATIC EFI_STATUS ProbeBoth(VOID) {
  EFI_STATUS First=EFI_SUCCESS;
  for (UINTN I=1;I<3;++I) {
    UINTN P=mMeasured[I];
    if (!mCpu[P].Arrived || *Field(P,BD_CMD) || *Field(P,BD_ISA_STATE) ||
        *Field(P,BD_ISA_DONE)) return EFI_COMPROMISED_DATA;
  }
  for (UINTN I=1;I<3;++I) {
    UINTN P=mMeasured[I];
    mCpu[P].Isa.Requested=TRUE;
    Command(P,BD_ISA_CMD);
  }
  for (UINTN I=1;I<3;++I) {
    UINTN P=mMeasured[I];
    EFI_STATUS S=ReadIsa(P);
    if (EFI_ERROR(S) && !EFI_ERROR(First)) { First=S; mPreparing=P; }
  }
  return First;
}
STATIC VOID CaptureTranslation(UINTN P) {
  TRANSLATION_OBSERVATION *T=&mCpu[P].Translation;
  T->Step=*Field(P,BD_REG_STEP); T->At=*Field(P,BD_AT_STAGE);
  Sync(); // Acquire values published before the step/AT commit.
  T->BeforeSctlr=*Field(P,BD_SCTLR_BEFORE); T->Root=*Field(P,BD_ACT_ROOT);
  T->Tcr=*Field(P,BD_ACT_TCR); T->Mair=*Field(P,BD_ACT_MAIR);
  T->Sctlr=*Field(P,BD_ACT_SCTLR); T->Par=*Field(P,BD_PAR);
  T->Mismatch=0;
  if (T->Step>=1 && (T->BeforeSctlr&0x02001005)) T->Mismatch|=16;
  if (T->Step>=2) {
    if (T->Root!=mRegs.Root) T->Mismatch|=1;
    if (T->Tcr!=mRegs.Tcr) T->Mismatch|=2;
    if (T->Mair!=mRegs.Mair) T->Mismatch|=4;
  }
  if (T->Step>=3 && (T->Sctlr&0x02001005)!=0x1005) T->Mismatch|=8;
}
STATIC EFI_STATUS EnableTranslation(UINTN P) {
  if (!mCpu[P].Arrived || !Postcheck()) return EFI_SECURITY_VIOLATION;
  REGIME Now;
  ReadRegime(&Now);
  if (CompareMem(&Now,&mRegs,sizeof(Now))) return EFI_SECURITY_VIOLATION;
  *Field(P,BD_TTBR)=mRegs.Root; *Field(P,BD_TCR)=mRegs.Tcr; *Field(P,BD_MAIR)=mRegs.Mair;
  *Field(P,BD_PAGE0)=mLowPage;
  // No high page is offered without effective high-map attestation.
  *Field(P,BD_PAGE1)=0; *Field(P,BD_PAGE2)=0; *Field(P,BD_ROUNDS)=ROUNDS;
  mCpu[P].Configured=TRUE;
  mCpu[P].Translation.ExpectedAck=1;
  mCpu[P].Translation.ActualAck=*Field(P,BD_ACK);
  Show(L"NEXT",0);
  Command(P,1);
  EFI_STATUS S=Await(P,BD_ACK,1,TRUE);
  CaptureTranslation(P);
  if (EFI_ERROR(S)) return S;
  if (mCpu[P].Translation.Step!=3 || mCpu[P].Translation.Mismatch) {
    mCpu[P].Translation.Source=BdConfiguration;
    return EFI_SECURITY_VIOLATION;
  }
  return EFI_SUCCESS;
}
STATIC EFI_STATUS RunLow(UINTN P) {
  TRIAL *R=&mLow[P];
  // Each direction separates data and publication slots by half a page.
  UINTN Dc=(mCpu[P].Id[7]>>16)&15, BspDc=(mCpu[0].Id[7]>>16)&15;
  if ((4U<<Dc)>BD_REQ_SEQ || (4U<<BspDc)>BD_REQ_SEQ) return EFI_UNSUPPORTED;
  EFI_STATUS S=EnableTranslation(P);
  if (EFI_ERROR(S)) return S;
  *Shared(BD_REQ_DATA)=0; *Shared(BD_REQ_SEQ)=0; *Shared(BD_RSP_DATA)=0; *Shared(BD_RSP_SEQ)=0;
  mCpu[P].Translation.ExpectedAck=2;
  mCpu[P].Translation.ActualAck=*Field(P,BD_ACK);
  mCpu[P].Translation.Source=BdWaiting;
  Show(L"NEXT",0);
  Command(P,2);
  S=Await(P,BD_ACK,2,TRUE);
  CaptureTranslation(P);
  if (EFI_ERROR(S)) return S;
  UINT64 Par=mCpu[P].Translation.Par;
  if (mCpu[P].Translation.At!=2 || !LowParMatches(Par,mLowPage)) {
    mCpu[P].Translation.Source=BdApPar;
    return EFI_SECURITY_VIOLATION;
  }
  DEADLINE D=Clock();
  for (UINTN N=1;N<=ROUNDS;++N) {
    R->Round=N; R->Direction=1; R->Want=N^BD_REQ_XOR; R->Got=0;
    *Shared(BD_REQ_DATA)=R->Want;
    __atomic_store_n(Shared(BD_REQ_SEQ),N,__ATOMIC_RELEASE);
    for (;;) {
      UINT64 Seq=__atomic_load_n(Shared(BD_RSP_SEQ),__ATOMIC_ACQUIRE);
      UINT64 Error=*Field(P,BD_ERROR);
      UINT32 Result=Sample(&D,N,Seq,Error);
      S=WaitStatus(Result); R->TimeUs=mTime;
      if (EFI_ERROR(S)) {
        mCpu[P].Translation.Source=Result;
        mCpu[P].Translation.ApError=Error;
      }
      if (Error) {
        Sync();
        R->Round=*Field(P,BD_BAD_ROUND); R->Got=*Field(P,BD_BAD_VALUE);
        R->Reason=Error;
        R->Want=R->Reason==4 ? (R->Round^BD_REQ_XOR) : R->Round;
        return EFI_DEVICE_ERROR;
      }
      if (EFI_ERROR(S)) { R->Direction=0; R->Want=N; R->Got=Seq; return S; }
      if (Seq==N) break;
      if (Seq!=N-1) { R->Direction=2; R->Got=Seq; R->Want=N; return EFI_COMPROMISED_DATA; }
      CpuPause();
    }
    R->Direction=2; R->Want=N^BD_RSP_XOR; R->Got=*Shared(BD_RSP_DATA);
    if (R->Got!=R->Want) return EFI_COMPROMISED_DATA;
  }
  S=Await(P,BD_FINISHED,2,TRUE);
  if (!EFI_ERROR(S)) { R->Complete=TRUE; R->TimeUs=mTime; mLastCpu=P; }
  return S;
}

// Metadata only. These two physical addresses are never dereferenced,
 // allocated, or sent to APs. Membership confers no effective-map proof.
STATIC VOID HighInventory(VOID) {
  VOID *H=GetFirstGuidHob(&gN976nHighRamAdmissionGuid);
  if (!H || GET_GUID_HOB_DATA_SIZE(H)!=sizeof(N976N_HIGH_RAM_ADMISSION) ||
      GetNextGuidHob(&gN976nHighRamAdmissionGuid,GET_NEXT_HOB(H))) return;
  CONST N976N_HIGH_RAM_ADMISSION *A=GET_GUID_HOB_DATA(H);
  if (A->Magic!=N976N_HIGH_RAM_MAGIC || A->Version!=N976N_RAM_ADMISSION_VERSION ||
      A->Size!=sizeof(*A) || A->Admitted!=1 || A->Reason || A->Reserved ||
      A->Checks!=N976N_HIGH_RAM_ADMISSION_ALL || A->DynamicMask!=7 || !N976nRamRangesValid(A)) return;
  mInventoryValid=TRUE;
  if (N976nRamRangesContain(A,N976N_HIGH_RAM_BASE-PAGE,PAGE)) mDeclared|=1;
  if (N976nRamRangesContain(A,N976N_HIGH_RAM_BASE,PAGE)) mDeclared|=2;
}

STATIC CONST CHAR16 *IsaState(UINT64 State) {
  STATIC CONST CHAR16 *CONST Names[]={L"--",L"ARM",L"LOAD",L"UNDEF",L"EXC",L"VALUE"};
  return State<ARRAY_SIZE(Names) ? Names[State] : L"BAD";
}
STATIC CONST CHAR16 *WaitLabel(UINT32 Cause) {
  STATIC CONST CHAR16 *CONST Names[]={L"--",L"ACK",L"APERR",L"T-REV",L"T-STALL",L"TIME",L"CFG",L"PAR"};
  return Cause<ARRAY_SIZE(Names) ? Names[Cause] : L"BAD";
}
STATIC VOID Show(CONST CHAR16 *State,EFI_STATUS Status) {
  gST->ConOut->ClearScreen(gST->ConOut);
  Print(L"N976N BD2 %s %s %016Lx t=%Lu last=%u\r\n",State,mStage,(UINT64)Status,mTime,(UINT32)mLastCpu);
  if (!mIsaStage) {
    Print(L"ID        CPU0 A55          CPU4 A75          CPU6 M4\r\n");
    for (UINTN N=0;N<ID_COUNT;++N) {
      Print(L"%s",mNames[N]);
      for (UINTN J=0;J<3;++J) {
        UINTN P=mMeasured[J];
        if (mIdMask&(1U<<P)) Print(L" %016Lx",mCpu[P].Id[N]);
        else Print(L" ----------------");
      }
      Print(L"\r\n");
    }
  }
  for (UINTN J=1;J<3;++J) {
    UINTN P=mMeasured[J]; CONST AP *A=&mCpu[P];
    Print(L"C%u M=%04Lx/%04Lx ID=%08Lx/%016Lx\r\n",
          (UINT32)P,A->Accepted,A->Arrival,A->ArrMidr,A->ArrMpidr);
  }
  if (mIsaStage) {
    for (UINTN J=1;J<3;++J) {
      UINTN P=mMeasured[J]; CONST ISA_OBSERVATION *I=&mCpu[P].Isa;
      Print(L"C%u LDAPR %s done=%04Lx pc=%Lx val=%08Lx\r\n",
            (UINT32)P,IsaState(I->State),I->Done,I->Elr,I->Value);
      Print(L"   ESR=%016Lx VBAR/DAIF restored=%u/%u\r\n",I->Esr,
            (UINT32)(I->Done==BD_ISA_MARK && I->SavedVbar==I->RestoredVbar),
            (UINT32)(I->Done==BD_ISA_MARK && I->SavedDaif==I->RestoredDaif));
    }
    Print(L"3a low=%016Lx BSP AT valid=%u PAR=%016Lx\r\n",mLowPage,(UINT32)mBspParValid,mBspPar);
    Print(L"cfg mask 01=root 02=TCR 04=MAIR 08=SCTLR 10=initial SCTLR\r\n");
    for (UINTN J=1;J<3;++J) {
      UINTN P=mMeasured[J]; CONST TRANSLATION_OBSERVATION *T=&mCpu[P].Translation;
      CONST TRIAL *R=&mLow[P];
      Print(L"C%u ACK=%Lx/%Lx src=%s APerr=%Lx\r\n",
         (UINT32)P,T->ExpectedAck,T->ActualAck,WaitLabel(T->Source),T->ApError);
      Print(L"   cfg step=%Lx diff=%02x AT=%Lx PAR=%016Lx\r\n",T->Step,T->Mismatch,T->At,T->Par);
      if (R->Round || R->Reason) Print(L"   n=%Lx d=%Lu e=%Lx\r\n",R->Round,R->Direction,R->Reason);
      if (T->Mismatch) {
        UINT64 Want,Got;
        if (T->Mismatch&1) { Want=mRegs.Root; Got=T->Root; }
        else if (T->Mismatch&2) { Want=mRegs.Tcr; Got=T->Tcr; }
        else if (T->Mismatch&4) { Want=mRegs.Mair; Got=T->Mair; }
        else if (T->Mismatch&8) { Want=0x1005; Got=T->Sctlr&0x02001005; }
        else { Want=0; Got=T->BeforeSctlr&0x02001005; }
        Print(L"   first cfg want=%016Lx got=%016Lx\r\n",Want,Got);
      } else if (R->Round) Print(L"   data want=%016Lx got=%016Lx\r\n",R->Want,R->Got);
    }
    Print(L"AT 0=not reached 1=before AT 2=PAR valid; 3b %s\r\n",mHighSkip?L"SKIP":L"--");
  }
  Print(L"map/guard=%02x/%02x IDs=%02x active=%u postFail=%u\r\n",mMapMask,mGuardMask,
    mIdMask,(UINT32)mPreparing,(UINT32)mPostFailed);
  Sync();
}

STATIC EFI_STATUS Run(UINT64 Profile) {
  if (mEntered) return EFI_ALREADY_STARTED;
  mEntered=TRUE;
  mStage=L"1 IDs"; Show(L"START",0);
  EFI_STATUS S=Admit(Profile);
  if (EFI_ERROR(S)) return S;
  for (UINTN I=0;I<5;++I) {
    mPreparing=mPhysical[I];
    S=PrepareAp(mPreparing);
    if (EFI_ERROR(S)) return S;
  }
  for (UINTN I=0;I<5;++I) {
    mPreparing=mPhysical[I];
    Show(L"START",0);
    S=Park(mPreparing);
    if (EFI_ERROR(S)) return S;
  }
  if (!Postcheck() || mMapMask!=ALL_AP || mGuardMask!=ALL_AP || mIdMask!=0x51)
    return EFI_SECURITY_VIOLATION;
  mStage=L"2 MAIL";
  for (UINTN J=1;J<3;++J) {
    mPreparing=mMeasured[J]; Show(L"START",0);
    S=Release(mPreparing);
    if (EFI_ERROR(S)) return S;
  }
  if (!Postcheck()) return EFI_SECURITY_VIOLATION;
  mIsaStage=TRUE; mStage=L"2 ISA"; mPreparing=0; Show(L"START",0);
  S=ProbeBoth();
  if (EFI_ERROR(S)) return S;
  if (!Postcheck()) return EFI_SECURITY_VIOLATION;
  mStage=L"3a LOW"; mPreparing=0; Show(L"START",0);
  S=PrepareLow();
  if (EFI_ERROR(S)) return S;
  if (!Postcheck()) return EFI_SECURITY_VIOLATION;
  for (UINTN J=1;J<3;++J) {
    mPreparing=mMeasured[J]; Show(L"START",0);
    S=RunLow(mPreparing);
    if (EFI_ERROR(S)) return S;
  }
  if (!Postcheck()) return EFI_SECURITY_VIOLATION;
  mPreparing=0; mStage=L"3b HIGH"; Show(L"START",0);
  // The preserved N976N platform supplies system-RAM and stage-1 information,
  // but no per-core attestation of the effective high mapping. EL1 AT S1E1W
  // does not authenticate a monitor-owned stage-2 table. Leave both page
  // inputs zero and never publish command 3/4, even if a high page is free.
  HighInventory(); mHighSkip=TRUE;
  mStage=L"DONE";
  return EFI_SUCCESS;
}

VOID N976nRunBootDiag(UINT64 Profile) {
  EFI_STATUS S=Run(Profile);
  if (mAttributes && !Postcheck()) {
    mPostFailed=TRUE;
    if (!EFI_ERROR(S)) { mStage=L"POSTCHECK"; S=EFI_SECURITY_VIOLATION; }
  }
  Show(EFI_ERROR(S) ? L"STOP" : (mHighSkip ? L"PARTIAL" : L"PASS"),S);
  for (;;) {
#ifndef N976N_DIAG_HOST
    __asm__ volatile("wfe" ::: "memory");
#else
    CpuPause();
#endif
  }
}
