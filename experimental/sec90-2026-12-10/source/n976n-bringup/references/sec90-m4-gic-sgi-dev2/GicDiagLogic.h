/* SPDX-License-Identifier: MIT. Included after the AP wire ABI. */
#define DIAG_CPUS 7U
#define DIAG_AP_MASK 0x7eU
#define DIAG_AFFINITY 0xff00ffffffULL
#define DIAG_DUP 0x100U
#define DIAG_RECORD 0x200U
#define DIAG_BSP_ID 0x400U

STATIC CONST UINT64 mSelector[DIAG_CPUS] = {0,1,2,3,4,5,0x100};

typedef struct {
  UINT64 Ctlr, Pmr, En0, Prio1, Timer, Detail;
} ARM_SAMPLE;

/* Recompute the AP's reported setup bits independently from its banked reads.
 * Accept other CTLR fields, but require enable and combined EOIR/deactivation. */
STATIC UINT32 ArmDetail(CONST ARM_SAMPLE *A, UINT64 BspInterface)
{
  UINT32 Fence=(UINT8)(A->Prio1>>24);
  UINT32 Detail=0;
  if ((A->Ctlr & 0x201)!=1) Detail|=GIC_DIAG_DETAIL_CTLR;
  if (A->Pmr<=Fence) Detail|=GIC_DIAG_DETAIL_PMR;
  if (Fence<=(UINT8)(A->Prio1>>8)) Detail|=GIC_DIAG_DETAIL_PRIO5;
  if (Fence<=(UINT8)(A->Prio1>>16)) Detail|=GIC_DIAG_DETAIL_PRIO6;
  if ((A->En0 & GIC_DIAG_SGI_MASK)!=GIC_DIAG_SGI_MASK) Detail|=GIC_DIAG_DETAIL_ENABLE;
  if (A->Timer & BIT0) Detail|=GIC_DIAG_DETAIL_CNTP;
  if (A->Timer & BIT1) Detail|=GIC_DIAG_DETAIL_CNTV;
  if (BspInterface>=8) Detail|=GIC_DIAG_DETAIL_BSP_IF;
  return Detail;
}

STATIC BOOLEAN IdentityMatches(UINTN Cpu, UINT64 Midr, UINT64 Mpidr)
{
  if (Cpu >= DIAG_CPUS) return FALSE;
  if (Cpu == 6) {
    return (Midr & ~0xfULL) == 0x531f0030 &&
           (Mpidr & (DIAG_AFFINITY | BIT24)) == 0x100;
  }
  UINT64 Part = Cpu < 4 ? 0xd05 : 0xd0a;
  return (Midr >> 24) == 0x41 && ((Midr >> 4) & 0xfff) == Part &&
         (Mpidr & (DIAG_AFFINITY | BIT24)) == (BIT24 | (Cpu << 8));
}

STATIC UINT32 TargetFault(UINT8 Target)
{
  if (!Target) return GIC_DIAG_ZERO;
  return (Target & (Target-1)) ? GIC_DIAG_MULTI : 0;
}

/* Return both sides of every collision. A zero/multibit value has its own fault. */
STATIC UINT32 DuplicateMask(CONST UINT8 Targets[DIAG_CPUS], UINT32 Observed)
{
  UINT32 Mask=0;
  for (UINTN I=0; I<DIAG_CPUS; ++I) {
    if (!(Observed & (1U<<I)) || TargetFault(Targets[I])) continue;
    for (UINTN J=0; J<I; ++J) {
      if ((Observed & (1U<<J)) && Targets[I]==Targets[J]) Mask |= (1U<<I)|(1U<<J);
    }
  }
  return Mask;
}

STATIC UINT32 InterfaceIndex(UINT8 OneHot)
{
  UINT32 Index=0;
  while ((OneHot >>= 1) != 0) ++Index;
  return Index;
}

STATIC BOOLEAN TokenMatches(UINT64 Token, UINT32 Sender, UINT32 IntId)
{
  return Token <= MAX_UINT32 && (Token & 0x1fff) == ((Sender<<10) | IntId);
}

/* Counters and tokens are frozen on the receiver before its round ACK. */
STATIC BOOLEAN RoundMatches(CONST GIC_DIAG_ROUND *R, CONST GIC_DIAG_ROUND *Prev,
                            UINTN Round, UINTN Cpu, UINT32 Sender)
{
  if (Round<1 || Round>2 || Cpu<1 || Cpu>=DIAG_CPUS) return FALSE;
  UINT64 Want1=Round==1 && Cpu==1, Want6=Round==2 && Cpu==6;
  if (R->Other!=Prev->Other || R->Count1<Prev->Count1 || R->Count1-Prev->Count1!=Want1 ||
      R->Count6<Prev->Count6 || R->Count6-Prev->Count6!=Want6 ||
      R->Total<Prev->Total || R->Total-Prev->Total!=Want1+Want6) return FALSE;
  if (Want1 ? !TokenMatches(R->Iar1,Sender,GIC_DIAG_SGI1) : R->Iar1!=Prev->Iar1) return FALSE;
  if (Want6 ? !TokenMatches(R->Iar6,Sender,GIC_DIAG_SGI6) : R->Iar6!=Prev->Iar6) return FALSE;
  if (Want1 || Want6) return R->LastIar==(Want1 ? R->Iar1 : R->Iar6);
  return R->LastIar==Prev->LastIar;
}
