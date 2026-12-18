/* SPDX-License-Identifier: MIT
 * Bounded SEC observation of the Samsung ACPM mailbox/shared SRAM ABI.
 * No guessed physical queue addresses: firmware offsets are admitted before
 * dereference. The queue transport is distinct from a PMIC-register write.
 */
#include <N976nAcpm.h>
#include <TouchWarmRails.h>
#include <N976nGet1.h>
#include "Dvfs.h"
#include <Library/BaseLib.h>
#include <Library/BaseMemoryLib.h>
#include <Library/IoLib.h>

#define FW_WORDS 24U
#define CHANNEL_WORDS 18U
#define MAX_CHANNELS 32U
#define MAX_AP_CHANNELS 16U
#define MAX_QUEUE_LENGTH 64U
#define FW_BYTES 188U
#define INTGR0 0x08U
#define INTSR0 0x14U
#define INTCR1 0x20U
#define INTGR1 0x1CU
#define INTMR1 0x24U
#define INTSR1 0x28U


typedef struct {
  UINT32 Framework[FW_WORDS];
  UINT32 Channel[MAX_CHANNELS][CHANNEL_WORDS];
  UINT32 Plugin[32][4];
  UINT32 Count, Selected, ChannelId;
  UINT32 TxRear, TxFront, TxBase, RxRear, RxFront, RxBase, Length;
  UINT32 SelectedMask;
  BOOLEAN MaskAcquired;
  UINT64 ExcludedSequences;
} ACPM_LAYOUT;

STATIC UINT64 AcpmCounter (VOID);

STATIC UINT32 ChannelBit (CONST ACPM_LAYOUT *L) { return 1U << L->ChannelId; }
STATIC UINT32 TxPending (CONST ACPM_LAYOUT *L) { return ChannelBit(L) << 16; }

STATIC BOOLEAN Range (UINT64 Offset, UINT64 Bytes)
{
  return !(Offset & 3) && Offset < N976N_ACPM_SRAM_BYTES &&
    Bytes && !(Bytes & 3) && Bytes <= N976N_ACPM_SRAM_BYTES - Offset;
}

STATIC BOOLEAN Overlap (UINT64 A, UINT64 N, UINT64 B, UINT64 M)
{ return A < B + M && B < A + N; }

STATIC UINT32 Read (N976N_ACPM_SNAPSHOT *R, UINTN Address)
{
  R->ReadCount++;
  UINT32 V = MmioRead32 (Address);
  MemoryFence ();
  return V;
}

STATIC UINT32 SramRead (N976N_ACPM_SNAPSHOT *R, UINT32 Offset)
{ return Read (R, N976N_ACPM_SRAM + Offset); }

STATIC VOID Write (N976N_ACPM_SNAPSHOT *R, UINTN Address, UINT32 Value)
{
  R->WriteCount++;
  MmioWrite32(Address,Value);
  MemoryFence();
}

STATIC VOID Fail (N976N_ACPM_SNAPSHOT *R, UINT64 Reason, EFI_STATUS Status,
  UINT64 Offset)
{
  if (R->PowerMode && R->PowerPhase==7 && !R->PowerRestoreReason) {
    R->PowerRestoreReason=Reason;R->PowerRestoreStatus=Status;
  }
  if (!R->Reason) {
    R->Reason = Reason; R->Status = Status; R->FailureOffset = Offset;
  }
}

STATIC BOOLEAN Admission (CONST N976N_ACPM_ADMISSION *A)
{
  return A && A->Magic == N976N_ACPM_ADMISSION_MAGIC && A->Version == 1 &&
    A->Size == sizeof (*A) && A->Profile <= N976N_PLATFORM_PROFILE_QEMU &&
    A->Admitted == 1 && A->Checks == N976N_ACPM_ADMISSION_CHECKS && !A->Reason &&
    A->Mailbox == N976N_ACPM_MAILBOX && A->MailboxBytes == N976N_ACPM_MAILBOX_BYTES &&
    A->Sram == N976N_ACPM_SRAM && A->SramBytes == N976N_ACPM_SRAM_BYTES &&
    A->InitOffset == N976N_ACPM_INIT && A->Channel == 2 && A->PmicType == 1 &&
    !A->SpeedyChannel && A->ReadRegisters == 0x6058;
}

STATIC VOID PluginDiagnostic (N976N_ACPM_SNAPSHOT *R, UINTN Index,
  CONST UINT32 *P)
{
  R->PluginEntry=Index+1;
  R->PluginBaseSize=((UINT64)P[0]<<32)|P[1];
  R->PluginAttach=((UINT64)P[3]<<32)|P[2];
}

STATIC BOOLEAN Metadata (ACPM_LAYOUT *L, N976N_ACPM_SNAPSHOT *R)
{
  UINT32 *F = L->Framework;
  for (UINTN I = 0; I < FW_WORDS; I++)
    F[I] = SramRead (R, N976N_ACPM_INIT + 4 * I);
  R->FrameworkChannels = F[2];
  R->FrameworkCounts = ((UINT64)F[3] << 32) | F[6];
  R->PluginTableCount = ((UINT64)F[1]<<32)|F[0];
  if (!F[3] || F[3] > MAX_CHANNELS || !F[6] ||
      F[6] > MAX_AP_CHANNELS || F[6] > F[3] ||
      !Range (F[2], (UINT64)F[3] * CHANNEL_WORDS * 4) ||
      Overlap (F[2], (UINT64)F[3] * CHANNEL_WORDS * 4,
        N976N_ACPM_INIT, FW_BYTES)) {
    Fail (R, 0x723, EFI_UNSUPPORTED, F[2]); return FALSE;
  }
  L->Count = F[3]; L->Selected = MAX_UINT32;
  for (UINTN I = 0; I < L->Count; I++) {
    for (UINTN J = 0; J < CHANNEL_WORDS; J++)
      L->Channel[I][J] = SramRead (R, F[2] + I * CHANNEL_WORDS * 4 + J * 4);
    if (I < F[6]) {
      UINT32 Id = L->Channel[I][0];
      if (Id >= 16) {
        Fail (R, 0x724, EFI_UNSUPPORTED, F[2] + I * 72); return FALSE;
      }
      for (UINTN J = 0; J < I; J++)
        if (Id == L->Channel[J][0]) {
          Fail (R, 0x724, EFI_UNSUPPORTED, F[2] + I * 72); return FALSE;
        }
      if (Id == L->ChannelId) L->Selected = I;
    }
  }
  if (L->Selected == MAX_UINT32) {
    Fail (R, 0x724, EFI_NOT_FOUND, F[2]); return FALSE;
  }
  if (F[1]>32 || (F[1] && !Range(F[0],(UINT64)F[1]*48))) {
    Fail(R,0x723,EFI_UNSUPPORTED,F[0]);return FALSE;
  }
  for (UINTN I=0;I<F[1];I++) {
    L->Plugin[I][0]=SramRead(R,F[0]+I*48+4);
    L->Plugin[I][1]=SramRead(R,F[0]+I*48+36);
    L->Plugin[I][2]=SramRead(R,F[0]+I*48+32);
    L->Plugin[I][3]=SramRead(R,F[0]+I*48+40);
    PluginDiagnostic(R,I,L->Plugin[I]);
    /* Plugin loader policy does not admit IPC storage. Size0 declares no
     * image extent, regardless of raw base/attachment bytes; do not follow
     * that base or invent a length. Protect every declared nonempty span. */
    UINT32 Base=L->Plugin[I][0]&~1U, Bytes=L->Plugin[I][1];
    if (Bytes && (Base>=N976N_ACPM_SRAM_BYTES ||
        Bytes>N976N_ACPM_SRAM_BYTES-Base)) {
      Fail(R,0x723,EFI_UNSUPPORTED,F[0]+I*48);return FALSE;
    }
  }
  UINT32 *C = L->Channel[L->Selected];
  R->ChannelOffset = F[2] + L->Selected * 72;
  R->ChannelInfo = ((UINT64)C[1] << 32) | ((UINT64)(C[17]!=0) << 16) |
    ((UINT64)C[3] << 8) | C[0];
  R->QueueInfo = ((UINT64)C[13] << 32) | C[14];
  R->QueueBases = ((UINT64)C[6] << 32) | C[12];
  R->IndexOffsets[0] = ((UINT64)C[4] << 32) | C[5];
  R->IndexOffsets[1] = ((UINT64)C[10] << 32) | C[11];
  if (((L->ChannelId==0 || L->ChannelId==9) &&
       (C[1]!=ChannelBit(L) || C[2]!=(L->ChannelId==0 ? 4U : 0x40U) ||
        C[13]!=(L->ChannelId==0 ? 15U : 7U) || C[16]!=N976N_ACPM_FW_MAILBOX || C[17]!=1)) ||
      C[3] != 1 || !C[17] || C[14] != 16 ||
      C[13] < 2 || C[13] > MAX_QUEUE_LENGTH) {
    Fail (R, 0x724, EFI_UNSUPPORTED, R->ChannelOffset); return FALSE;
  }
  L->TxRear=C[4]; L->TxFront=C[5]; L->TxBase=C[6];
  L->RxRear=C[10]; L->RxFront=C[11]; L->RxBase=C[12]; L->Length=C[13];
  R->Checks |= ACPM_CHECK_METADATA;
  return TRUE;
}

/* Capture only metadata already read through admitted descriptor ranges.
 * The rejected pointer is never followed to obtain diagnostic context. */
STATIC BOOLEAN LayoutFail (CONST ACPM_LAYOUT *L, N976N_ACPM_SNAPSHOT *R,
  UINT64 Check, UINT64 Source, UINTN Owner, UINTN Word, UINT64 Span,
  UINT64 Other, UINT64 OtherBytes, UINTN Selected)
{
  if (R->Reason) return FALSE;
  UINTN Channel=L->Selected;
  R->LayoutCheck=Check; R->LayoutSource=Source; R->LayoutOwner=Owner;
  R->LayoutSpan=Span; R->LayoutOther=Other; R->LayoutOtherBytes=OtherBytes;
  R->LayoutSelected=Selected+1;
  if (Source==ACPM_SOURCE_FRAMEWORK) {
    R->LayoutField=N976N_ACPM_INIT+Word*4;
    R->LayoutRaw=L->Framework[Word];
  } else if (Source==ACPM_SOURCE_CHANNEL) {
    Channel=Owner-1;
    R->LayoutField=L->Framework[2]+Channel*72+Word*4;
    R->LayoutRaw=L->Channel[Channel][Word];
  } else {
    /* Only a nonempty plugin image overlap reaches Layout; bounds were
     * checked in Metadata. Preserve its raw Thumb pointer separately. */
    PluginDiagnostic(R,Owner-1,L->Plugin[Owner-1]);
    R->LayoutField=L->Framework[0]+(Owner-1)*48+4;
    R->LayoutRaw=L->Plugin[Owner-1][0];
  }
  R->LayoutChannelEntry=Channel+1;
  for (UINTN I=0;I<FW_WORDS;I++) R->LayoutFramework[I]=L->Framework[I];
  for (UINTN I=0;I<CHANNEL_WORDS;I++) R->LayoutChannel[I]=L->Channel[Channel][I];
  Fail(R,0x724,EFI_UNSUPPORTED,Source==ACPM_SOURCE_PLUGIN?
    R->LayoutRaw&~1ULL:R->LayoutRaw);
  return FALSE;
}

/* SRAM storage bounds/exclusion. Register BUFFER spans are classified
 * separately and never passed to SramRead or interpreted as queue indices. */
STATIC BOOLEAN Exclude (CONST ACPM_LAYOUT *L, N976N_ACPM_SNAPSHOT *R,
  UINTN Selected, UINT64 Source, UINTN Owner, UINTN Word,
  UINT64 Base, UINT64 Bytes, UINT64 Target, UINT64 TargetBytes)
{
  if (!Range(Base,Bytes))
    return LayoutFail(L,R,ACPM_LAYOUT_RANGE,Source,Owner,Word,Bytes,0,0,Selected);
  if (Overlap(Target,TargetBytes,Base,Bytes))
    return LayoutFail(L,R,ACPM_LAYOUT_OVERLAP,Source,Owner,Word,Bytes,
      Target,TargetBytes,Selected);
  return TRUE;
}

/* No unvalidated firmware offset is followed. Selected rings and indices must
 * not alias one another, framework/descriptor metadata, or another channel.
 * A nonselected register BUFFER must be wholly in a known mailbox storage
 * envelope, disjoint from SRAM and our mailbox interrupt controls. The exact
 * AP resource and inferred observed-peer envelope have different bounds.
 * AP-prefix transfer selection does not remove non-AP storage from this scan.
 * This is an
 * exclusion decision only; no translated pointer is formed or followed. */
STATIC BOOLEAN Layout (CONST ACPM_LAYOUT *L, N976N_ACPM_SNAPSHOT *R)
{
  CONST UINTN Words[6]={4,5,6,10,11,12};
  CONST UINT32 Off[6]={L->TxRear,L->TxFront,L->TxBase,L->RxRear,L->RxFront,L->RxBase};
  CONST UINT32 Bytes[6]={4,4,L->Length*16,4,4,L->Length*16};
  CONST UINT32 *F=L->Framework;
  for (UINTN I=0;I<6;I++) {
    if (!Range(Off[I],Bytes[I]))
      return LayoutFail(L,R,ACPM_LAYOUT_RANGE,ACPM_SOURCE_CHANNEL,
        L->Selected+1,Words[I],Bytes[I],0,0,I);
    if (Overlap(Off[I],Bytes[I],N976N_ACPM_INIT,FW_BYTES))
      return LayoutFail(L,R,ACPM_LAYOUT_OVERLAP,ACPM_SOURCE_CHANNEL,
        L->Selected+1,Words[I],Bytes[I],N976N_ACPM_INIT,FW_BYTES,I);
    if (Overlap(Off[I],Bytes[I],F[2],L->Count*72))
      return LayoutFail(L,R,ACPM_LAYOUT_OVERLAP,ACPM_SOURCE_CHANNEL,
        L->Selected+1,Words[I],Bytes[I],F[2],L->Count*72,I);
    for (UINTN J=0;J<I;J++) if (Overlap(Off[I],Bytes[I],Off[J],Bytes[J]))
      return LayoutFail(L,R,ACPM_LAYOUT_OVERLAP,ACPM_SOURCE_CHANNEL,
        L->Selected+1,Words[I],Bytes[I],Off[J],Bytes[J],I);
    if (!Exclude(L,R,I,ACPM_SOURCE_FRAMEWORK,0,12,F[12],4,Off[I],Bytes[I]))
      return FALSE;
    if (F[1]) {
      /* Framework and descriptor-array geometry was admitted by Metadata. */
      if (!Exclude(L,R,I,ACPM_SOURCE_FRAMEWORK,0,0,F[0],(UINT64)F[1]*48,
          Off[I],Bytes[I])) return FALSE;
      for (UINTN J=0;J<F[1];J++)
        if (L->Plugin[J][1] &&
            Overlap(Off[I],Bytes[I],L->Plugin[J][0]&~1U,L->Plugin[J][1]))
          return LayoutFail(L,R,ACPM_LAYOUT_OVERLAP,ACPM_SOURCE_PLUGIN,
            J+1,1,L->Plugin[J][1],Off[I],Bytes[I],I);
    }
    if (F[13] || F[14] || F[15] || F[16] || F[17]) {
      if (!Exclude(L,R,I,ACPM_SOURCE_FRAMEWORK,0,13,F[13],4,Off[I],Bytes[I]) ||
          !Exclude(L,R,I,ACPM_SOURCE_FRAMEWORK,0,14,F[14],4,Off[I],Bytes[I]) ||
          !Exclude(L,R,I,ACPM_SOURCE_FRAMEWORK,0,15,F[15],(UINT64)F[16]*F[17],
            Off[I],Bytes[I])) return FALSE;
    }
    for (UINTN J=0;J<L->Count;J++) {
      CONST UINT32 *C=L->Channel[J];
      if (C[3]!=1 && C[3]!=2)
        return LayoutFail(L,R,ACPM_LAYOUT_TYPE,ACPM_SOURCE_CHANNEL,J+1,3,0,0,0,I);
      if (C[9] && !Exclude(L,R,I,ACPM_SOURCE_CHANNEL,J+1,7,C[7],C[9],
          Off[I],Bytes[I])) return FALSE;
      if (J==L->Selected) continue;
      if (C[3]==2) {
        UINTN BadWord, Domain=N976nAcpmBufferDomain(C,&BadWord);
        if (!Domain)
          return LayoutFail(L,R,ACPM_LAYOUT_DOMAIN,ACPM_SOURCE_CHANNEL,J+1,
            BadWord,BadWord==16?0:BadWord==12?C[14]:(UINT64)C[13]*C[14],0,0,I);
        /* BUFFER receive is one declared BYTE element, not an RX ring.
         * Domain already bounded each full SRAM span; round its exclusion
         * outward to whole words without granting a transfer. This reserves
         * at least the declared footprint even for a non-word-sized endpoint
         * that the generic AP copy helper cannot operate. Never infer size*4.
         * Mailbox payloads cannot alias SRAM; TX indices/indirection remain. */
        UINT64 RxExcluded=N976nAcpmBufferProtectedBytes(C[14]);
        UINT64 TxExcluded=N976nAcpmBufferProtectedBytes((UINT64)C[13]*C[14]);
        if (Domain==ACPM_BUFFER_SRAM &&
            !Exclude(L,R,I,ACPM_SOURCE_CHANNEL,J+1,12,C[12],RxExcluded,
              Off[I],Bytes[I])) return FALSE;
        if (C[13]) {
          CONST UINTN TxWords[3]={4,5,6};
          for (UINTN K=0;K<(Domain==ACPM_BUFFER_SRAM?3U:2U);K++)
            if (!Exclude(L,R,I,ACPM_SOURCE_CHANNEL,J+1,TxWords[K],C[TxWords[K]],
                K==2?TxExcluded:4,Off[I],Bytes[I])) return FALSE;
        }
        continue;
      }
      UINT64 RingBytes=(UINT64)C[13]*C[14];
      if (!C[13] || !C[14] || RingBytes>N976N_ACPM_SRAM_BYTES)
        return LayoutFail(L,R,ACPM_LAYOUT_GEOMETRY,ACPM_SOURCE_CHANNEL,
          J+1,!C[13]?13:!C[14]?14:13,RingBytes,0,0,I);
      for (UINTN K=0;K<6;K++)
        if (!Exclude(L,R,I,ACPM_SOURCE_CHANNEL,J+1,Words[K],C[Words[K]],
            (K==2 || K==5)?RingBytes:4,Off[I],Bytes[I])) return FALSE;
    }
  }
  R->Checks|=ACPM_CHECK_LAYOUT;
  return TRUE;
}

STATIC BOOLEAN Stable (CONST ACPM_LAYOUT *L, N976N_ACPM_SNAPSHOT *R)
{
  /* Compare only metadata used to admit accesses, not unrelated live framework
   * fields or firmware-managed channel credit. */
  CONST UINTN Fi[]={0,1,2,3,6,12,13,14,15,16,17};
  for (UINTN I=0; I<sizeof(Fi)/sizeof(Fi[0]); I++)
    if (SramRead(R,N976N_ACPM_INIT+Fi[I]*4)!=L->Framework[Fi[I]]) return FALSE;
  CONST UINTN Qi[]={3,9,12,13,14};
  for (UINTN I=0; I<L->Count; I++) {
    CONST UINT32 *C=L->Channel[I];
    UINT32 At=L->Framework[2]+I*72;
    for (UINTN J=0; J<sizeof(Qi)/sizeof(Qi[0]); J++)
      if (SramRead(R,At+Qi[J]*4)!=C[Qi[J]]) return FALSE;
    if (I<L->Framework[6] && SramRead(R,At)!=C[0]) return FALSE;
    /* Freeze the footprint actually admitted for this type. Geometry still
     * freezes absent resources: length/size0 becoming nonzero must refuse. */
    if (C[3]==1 || C[13])
      for (UINTN J=4;J<=6;J++)
        if (SramRead(R,At+J*4)!=C[J]) return FALSE;
    if (C[3]==1)
      for (UINTN J=10;J<=11;J++)
        if (SramRead(R,At+J*4)!=C[J]) return FALSE;
    if (C[9] && SramRead(R,At+28)!=C[7]) return FALSE;
    if (C[3]==2) {
      UINTN BadWord;
      if (N976nAcpmBufferDomain(C,&BadWord)==ACPM_BUFFER_MAILBOX &&
          SramRead(R,At+64)!=C[16]) return FALSE;
    }
    if (I==L->Selected) {
      UINT32 Poll=SramRead(R,At+68);
      if (!Poll || ((L->ChannelId==0 || L->ChannelId==9) && (Poll!=1 || SramRead(R,At+4)!=ChannelBit(L) ||
          SramRead(R,At+8)!=C[2] || SramRead(R,At+64)!=C[16]))) return FALSE;
    }
  }
  for (UINTN I=0;I<L->Framework[1];I++) {
    UINT32 P[4];
    P[0]=SramRead(R,L->Framework[0]+I*48+4);
    P[1]=SramRead(R,L->Framework[0]+I*48+36);
    P[2]=SramRead(R,L->Framework[0]+I*48+32);
    P[3]=SramRead(R,L->Framework[0]+I*48+40);
    PluginDiagnostic(R,I,P);
    /* Only size and a nonempty extent's base affect storage exclusion.
     * A size0 base or loader-policy change does not reassign an IPC range. */
    if (P[1]!=L->Plugin[I][1] ||
        (P[1] && ((P[0]^L->Plugin[I][0])&~1U)))
      return FALSE;
  }
  return TRUE;
}

STATIC UINT64 Pending (N976N_ACPM_SNAPSHOT *R)
{
  UINT32 A=Read(R,N976N_ACPM_MAILBOX+INTSR0);
  UINT32 B=Read(R,N976N_ACPM_MAILBOX+INTSR1);
  return ((UINT64)A<<32)|B;
}

STATIC BOOLEAN TransportFail (N976N_ACPM_SNAPSHOT *R, UINT64 Predicate)
{
  if (!R->TransportFailure) R->TransportFailure=Predicate;
  return FALSE;
}

STATIC BOOLEAN Indices (CONST ACPM_LAYOUT *L, N976N_ACPM_SNAPSHOT *R,
  UINT64 *Packed, UINT32 Raw[4])
{
  BOOLEAN Valid=TRUE;
  CONST UINT32 Off[]={L->TxRear,L->TxFront,L->RxRear,L->RxFront};
  *Packed=0;
  for (UINTN I=0;I<4;I++) {
    Raw[I]=SramRead(R,Off[I]);
    if (Raw[I]>=L->Length) Valid=FALSE;
  }
  if (!Valid) return FALSE;
  for (UINTN I=0;I<4;I++) *Packed|=(UINT64)Raw[I]<<(I*16);
  return TRUE;
}

/* The synchronous early SEC call keeps normal CPU exceptions masked. Follow
 * the actual9820 raw-poll client: either inherited mailbox mask is admissible,
 * but its selected bit must remain unchanged throughout this borrowed lease.
 * This does not claim exclusivity against a secure/remote firmware producer.
 * All unknown inherited work is still refused, never drained or acknowledged.
 */
STATIC BOOLEAN Observe (ACPM_LAYOUT *L, N976N_ACPM_SNAPSHOT *R,
  UINT64 Stage, UINT64 *Index, UINT64 *P)
{
  UINT32 Raw[4];
  BOOLEAN Valid=Indices(L,R,Index,Raw);
  *P=Pending(R);
  UINT32 Mask=Read(R,N976N_ACPM_MAILBOX+INTMR1);
  if (!R->TransportFailure) {
    if (!R->TransportSamples) {
      R->IndicesBefore=*Index;R->PendingBefore=*P;R->MaskBefore=Mask;
      CopyMem(R->RawIndicesBefore,Raw,sizeof(Raw));
    }
    R->TransportSamples++;R->TransportStage=Stage;
    R->IndicesAfter=*Index;R->PendingAfter=*P;R->MaskAfter=Mask;
    CopyMem(R->RawIndicesAfter,Raw,sizeof(Raw));
  }
  if (!Valid) {
    for (UINTN I=0;I<4;I++)
      if (Raw[I]>=L->Length) return TransportFail(R,I+1);
  }
  if (L->MaskAcquired && (Mask&ChannelBit(L))!=L->SelectedMask)
    return TransportFail(R,ACPM_FAIL_MASK_CHANGED);
  return TRUE;
}

STATIC BOOLEAN IdleValues (CONST ACPM_LAYOUT *L, UINT64 I, UINT64 P, N976N_ACPM_SNAPSHOT *R)
{
  if ((UINT16)I!=(UINT16)(I>>16)) return TransportFail(R,ACPM_FAIL_TX_BUSY);
  if ((UINT16)(I>>32)!=(UINT16)(I>>48)) return TransportFail(R,ACPM_FAIL_RX_BUSY);
  if (P&((UINT64)TxPending(L)<<32)) return TransportFail(R,ACPM_FAIL_TX_PENDING);
  if (P&ChannelBit(L)) return TransportFail(R,ACPM_FAIL_RX_PENDING);
  return TRUE;
}

STATIC BOOLEAN IdleStable (ACPM_LAYOUT *L, UINT64 Expected, UINT64 Stage,
  N976N_ACPM_SNAPSHOT *R)
{
  UINT64 P=0,I=0;
  if (!Observe(L,R,Stage,&I,&P)) return FALSE;
  if (I!=Expected) return TransportFail(R,ACPM_FAIL_INDEX_CHANGED);
  if (!IdleValues(L,I,P,R)) return FALSE;
  if (!Stable(L,R)) return TransportFail(R,ACPM_FAIL_METADATA);
  return TRUE;
}

STATIC BOOLEAN CompletionStable (ACPM_LAYOUT *L, UINT64 Expected, UINT64 Stage,
  N976N_ACPM_SNAPSHOT *R)
{
  UINT64 P=0,I=0;
  if (!Observe(L,R,Stage,&I,&P)) return FALSE;
  if (I!=Expected) return TransportFail(R,ACPM_FAIL_PROGRESS);
  if (P&((UINT64)TxPending(L)<<32)) return TransportFail(R,ACPM_FAIL_TX_PENDING);
  if (!(P&ChannelBit(L))) return TransportFail(R,ACPM_FAIL_COMPLETION);
  if (!Stable(L,R)) return TransportFail(R,ACPM_FAIL_METADATA);
  return TRUE;
}

STATIC BOOLEAN Sequence (ACPM_LAYOUT *L, N976N_ACPM_SNAPSHOT *R)
{
  UINT64 Used=L->ExcludedSequences|1;
  /* Retained slots also cover a request already dequeued by ACPM whose reply
   * has not arrived. Never restart blindly at sequence1 on an inherited ring. */
  for (UINTN I=0;I<L->Length;I++) {
    Used|=1ULL<<((SramRead(R,L->TxBase+I*16)>>16)&63);
    Used|=1ULL<<((SramRead(R,L->RxBase+I*16)>>16)&63);
  }
  L->ExcludedSequences=Used;
  for (UINTN I=1;I<64;I++) if (!(Used&(1ULL<<I))) {
    L->ExcludedSequences|=1ULL<<I;R->Sequence=I;return TRUE;
  }
  Fail(R,0x72C,EFI_NOT_READY,0);return FALSE;
}

STATIC VOID Quarantine (N976N_ACPM_SNAPSHOT *R, UINT64 Reason,
  EFI_STATUS Status, UINT64 Offset)
{
  R->Quarantined=1;R->Checks&=~ACPM_CHECK_RETIRED;R->RetireCheck=0;
  Fail(R,Reason,Status,Offset);
}

STATIC BOOLEAN Transfer (ACPM_LAYOUT *L, UINT32 Reg, UINT32 Operation,
  UINT32 Result[4], N976N_ACPM_SNAPSHOT *R)
{
  BOOLEAN Rate=L->ChannelId==0, Thermal=L->ChannelId==9;
  if ((Rate && (R->PowerMode || Reg || !((R->RequestCount==0 && Operation==STEP_TARGET_KHZ) ||
        (R->RequestCount==1 && R->ResponseCount==1 && R->RetireCheck==ACPM_RETIRE_ALL &&
         Operation==STEP_START_KHZ)))) ||
      (Thermal && (R->PowerMode || Reg || Operation || R->RequestCount)) ||
      (!Rate && !Thermal && (L->ChannelId!=2 || (Reg!=0x58 && Reg!=0x60) ||
       R->RequestCount>=N976N_ACPM_MAX_REQUESTS ||
       (Operation && ((R->PowerMode!=1 && R->PowerMode!=2) || !(R->PowerChecks&ACPM_POWER_POLICY) ||
       (Operation&~0xC000U)!=0xC00002U ||
       (R->PowerPhase!=3 && R->PowerPhase!=4 && R->PowerPhase!=7)))))) {
    Fail(R,0x737,EFI_INVALID_PARAMETER,Reg);return FALSE;
  }
  UINT64 StartIndex=R->IndicesAfter;
  if (!Sequence(L,R) || !IdleStable(L,StartIndex,ACPM_STAGE_QUERY,R)) {
    Fail(R,0x726,EFI_NOT_READY,0);return FALSE;
  }
  UINT32 Tx=(UINT16)(StartIndex>>16), Rx=(UINT16)(StartIndex>>32);
  UINT32 TxNext=(Tx+1)%L->Length, RxNext=(Rx+1)%L->Length;
  UINT32 Slot=L->TxBase+Tx*16, Saved[4];
  UINT32 Cmd[4]={ (UINT32)(R->Sequence<<16)|0x100U|Reg,Operation,0,0 };
  if (Rate || Thermal) {
    Cmd[0]=(UINT32)R->Sequence<<16;
    if (Rate) {
      Cmd[0]|=DvfsCpuCl0;
      Cmd[1]=Operation; /* Samsung FREQ_REQ = opcode 0 in word 2 */
    } else {
      Cmd[1]=0x00020002U; /* READ_TEMP, LITTLE zone 2 */
    }
  }
  for (UINTN I=0;I<4;I++) Saved[I]=SramRead(R,Slot+I*4);
  if (!IdleStable(L,StartIndex,ACPM_STAGE_PAYLOAD,R)) {
    Fail(R,0x726,EFI_NOT_READY,0);return FALSE;
  }
  R->Phase=4;R->LastRegister=Reg;R->RetireCheck=0;
  for (UINTN I=0;I<4;I++) Write(R,N976N_ACPM_SRAM+Slot+I*4,Cmd[I]);
  BOOLEAN Same=TRUE;
  for (UINTN I=0;I<4;I++) if (SramRead(R,Slot+I*4)!=Cmd[I]) Same=FALSE;
  if (!Same || !IdleStable(L,StartIndex,ACPM_STAGE_PUBLISH,R)) {
    Fail(R,0x727,EFI_DEVICE_ERROR,Slot);
    /* Before producer publication, restore only this owned unused slot, and
     * only if the queues/metadata still prove no consumer can reach it. */
    if (!IdleStable(L,StartIndex,ACPM_STAGE_ROLLBACK,R)) {
      Quarantine(R,0x727,EFI_DEVICE_ERROR,Slot);return FALSE;
    }
    for (UINTN I=0;I<4;I++) Write(R,N976N_ACPM_SRAM+Slot+I*4,Saved[I]);
    Same=TRUE;
    for (UINTN I=0;I<4;I++) if (SramRead(R,Slot+I*4)!=Saved[I]) Same=FALSE;
    if (!Same || !IdleStable(L,StartIndex,ACPM_STAGE_ROLLBACK,R))
      Quarantine(R,0x727,EFI_DEVICE_ERROR,Slot);
    else R->RetireCheck=ACPM_RETIRE_ALL;
    return FALSE;
  }
  Write(R,N976N_ACPM_SRAM+L->TxFront,TxNext);
  /* Once publication was attempted, no index rollback or request retry. */
  R->RequestCount++;
  if (SramRead(R,L->TxFront)!=TxNext) {
    Quarantine(R,0x727,EFI_DEVICE_ERROR,L->TxFront);return FALSE;
  }
  UINT64 Published=0,PubPending=0;
  if (!Observe(L,R,ACPM_STAGE_PUBLISHED,&Published,&PubPending)) {
    Quarantine(R,0x727,EFI_DEVICE_ERROR,L->TxFront);return FALSE;
  }
  /* Front publication already makes the request visible to firmware. Accept
   * the same owned progress as the wait loop, even before the doorbell. */
  UINT32 Ptr=(UINT16)Published,Ptf=(UINT16)(Published>>16);
  UINT32 Prr=(UINT16)(Published>>32),Prf=(UINT16)(Published>>48);
  if (Ptf!=TxNext || Prr!=Rx || (Ptr!=Tx && Ptr!=TxNext) ||
      (Prf!=Rx && Prf!=RxNext)) {
    TransportFail(R,ACPM_FAIL_PROGRESS);
    Quarantine(R,0x727,EFI_DEVICE_ERROR,L->TxFront);return FALSE;
  }
  if (!Stable(L,R)) {
    TransportFail(R,ACPM_FAIL_METADATA);
    Quarantine(R,0x727,EFI_DEVICE_ERROR,L->TxFront);return FALSE;
  }
  Write(R,N976N_ACPM_MAILBOX+INTGR0,TxPending(L));
  R->Phase=5;
  UINT64 Started=AcpmCounter(), Elapsed=0;
  BOOLEAN Complete=FALSE;
  for (UINTN Poll=0;Poll<N976N_ACPM_POLL_LIMIT;Poll++) {
    UINT64 Index=0,P=0;
    if (!Observe(L,R,ACPM_STAGE_WAIT,&Index,&P)) {
      Quarantine(R,0x729,EFI_DEVICE_ERROR,0);break;
    }
    UINT32 Tr=(UINT16)Index,Tf=(UINT16)(Index>>16);
    UINT32 Rr=(UINT16)(Index>>32),Rf=(UINT16)(Index>>48);
    if (Tf!=TxNext || Rr!=Rx || (Tr!=Tx && Tr!=TxNext) ||
        (Rf!=Rx && Rf!=RxNext)) {
      TransportFail(R,ACPM_FAIL_PROGRESS);
      Quarantine(R,0x729,EFI_DEVICE_ERROR,0);break;
    }
    if (Tr==TxNext && Rf==RxNext && (P&ChannelBit(L)) &&
        !(P&((UINT64)TxPending(L)<<32))) { Complete=TRUE;break; }
    Elapsed=AcpmCounter()-Started;
    if (Elapsed>=R->CounterHz*N976N_ACPM_WAIT_US/1000000) break;
  }
  R->WaitTicks+=AcpmCounter()-Started;
  if (!Complete) {
    if (!R->TransportFailure) TransportFail(R,ACPM_FAIL_TIMEOUT);
    Quarantine(R,0x728,EFI_TIMEOUT,0);return FALSE;
  }
  UINT64 Completed=(UINT64)TxNext|((UINT64)TxNext<<16)|
    ((UINT64)Rx<<32)|((UINT64)RxNext<<48);
  if (!CompletionStable(L,Completed,ACPM_STAGE_RESPONSE,R)) {
    Quarantine(R,0x729,EFI_DEVICE_ERROR,0);return FALSE;
  }
  UINT32 Reply[4],Again[4];
  for (UINTN I=0;I<4;I++) Reply[I]=SramRead(R,L->RxBase+Rx*16+I*4);
  for (UINTN I=0;I<4;I++) Again[I]=SramRead(R,L->RxBase+Rx*16+I*4);
  for (UINTN I=0;I<4;I++) Result[I]=Reply[I];
  if (R->PowerMode) CopyMem(R->PowerLastResponse,Reply,sizeof(Reply));
  Same=TRUE;
  for (UINTN I=0;I<4;I++) if (Reply[I]!=Again[I]) Same=FALSE;
  /* Samsung's actual AP ABI matches only sequence6 and decodes status/data
   * from word1. No unsupported address echo or OWN/RSP flag claim is added.
   * Fresh ring progression and retained-tag exclusion establish ownership. */
  if (!Same || ((Reply[0]>>16)&63)!=R->Sequence) {
    TransportFail(R,ACPM_FAIL_RESPONSE);
    Quarantine(R,0x729,EFI_DEVICE_ERROR,L->RxBase+Rx*16);return FALSE;
  }
  if (!CompletionStable(L,Completed,ACPM_STAGE_CONSUME,R)) {
    Quarantine(R,0x729,EFI_DEVICE_ERROR,0);return FALSE;
  }
  R->Phase=6;
  Write(R,N976N_ACPM_SRAM+L->RxRear,RxNext);
  if (SramRead(R,L->RxRear)!=RxNext) {
    Quarantine(R,0x72B,EFI_DEVICE_ERROR,L->RxRear);return FALSE;
  }
  UINT64 Expected=(UINT64)TxNext|((UINT64)TxNext<<16)|
    ((UINT64)RxNext<<32)|((UINT64)RxNext<<48);
  if (!CompletionStable(L,Expected,ACPM_STAGE_ACK,R)) {
    Quarantine(R,0x72B,EFI_DEVICE_ERROR,0);return FALSE;
  }
  /* Clear only our channel after consuming exactly our sole response. Never
   * drain/reorder inherited data or acknowledge any other channel. */
  Write(R,N976N_ACPM_MAILBOX+INTCR1,ChannelBit(L));
  UINT32 NewFront=SramRead(R,L->RxFront);
  if (NewFront!=RxNext) {
    /* Actual Samsung ACK race recovery: restore the notification for newly
     * arrived data, never consume/reorder it or retry our request. */
    if (NewFront<L->Length) Write(R,N976N_ACPM_MAILBOX+INTGR1,ChannelBit(L));
    /* Repair the notification our ACK may have cleared before any broader
     * guard can return. Never consume the newly arrived entry. */
    UINT64 AfterClear=0,AfterPending=0;
    Observe(L,R,ACPM_STAGE_RETIRED,&AfterClear,&AfterPending);
    TransportFail(R,ACPM_FAIL_PROGRESS);
    Quarantine(R,0x72B,EFI_DEVICE_ERROR,L->RxFront);return FALSE;
  }
  if (!IdleStable(L,Expected,ACPM_STAGE_RETIRED,R)) {
    Quarantine(R,0x72B,EFI_DEVICE_ERROR,0);return FALSE;
  }
  R->RetireCheck=ACPM_RETIRE_ALL;R->ResponseCount++;
  if (!Rate && !Thermal && (Reply[1]>>24)) { Fail(R,0x72A,EFI_DEVICE_ERROR,Reg);return FALSE; }
  return TRUE;
}

STATIC BOOLEAN Query (ACPM_LAYOUT *L, UINT32 Reg, UINTN Number,
  N976N_ACPM_SNAPSHOT *R)
{
  if (!Transfer(L,Reg,0,R->Response[Number],R)) return FALSE;
  R->LdoValues|=(UINT64)((R->Response[Number][1]>>8)&255)<<(Number*8);
  R->ValidValues|=1ULL<<Number;
  R->Checks|=Number?ACPM_CHECK_LDO27:ACPM_CHECK_LDO19;
  return TRUE;
}

STATIC BOOLEAN PowerFail (N976N_ACPM_SNAPSHOT *R, UINT64 Reason,
  EFI_STATUS Status)
{
  if (!R->PowerReason) {
    R->PowerReason=Reason;R->PowerStatus=Status;
    R->PowerFailureStage=R->PowerPhase;
  }
  Fail(R,Reason,Status,R->LastRegister);
  return FALSE;
}

STATIC BOOLEAN PowerTransportFailure (N976N_ACPM_SNAPSHOT *R)
{
  return PowerFail(R,R->Reason?R->Reason:0x737,
    EFI_ERROR(R->Status)?R->Status:EFI_DEVICE_ERROR);
}

STATIC BOOLEAN PowerDelay (N976N_ACPM_SNAPSHOT *R, UINT32 Microseconds)
{
  UINT64 Start=AcpmCounter(),Previous=Start,Now=Start;
  UINT64 Target=R->CounterHz*Microseconds/1000000;
  for (UINTN I=0;I<N976N_ACPM_DELAY_POLL_LIMIT;I++) {
    Now=AcpmCounter();
    if (Now<Previous) break;
    Previous=Now;
    if (Now-Start>=Target) {R->PowerWaitTicks+=Now-Start;return TRUE;}
  }
  if (Now>=Start) R->PowerWaitTicks+=Now-Start;
  return PowerFail(R,0x733,EFI_TIMEOUT);
}

STATIC BOOLEAN PowerRead (ACPM_LAYOUT *L, UINTN Rail, UINT32 *Value,
  N976N_ACPM_SNAPSHOT *R)
{
  UINT32 Reply[4]={0};
  if (!Transfer(L,Rail?0x60:0x58,0,Reply,R)) return PowerTransportFailure(R);
  *Value=(Reply[1]>>8)&255;return TRUE;
}

STATIC BOOLEAN PowerUpdate (ACPM_LAYOUT *L, UINTN Rail, UINT32 Enable,
  N976N_ACPM_SNAPSHOT *R)
{
  UINT64 Before=R->RequestCount;
  UINT32 Reply[4]={0};
  BOOLEAN Ok=Transfer(L,Rail?0x60:0x58,2U|((Enable&0xC0U)<<8)|(0xC0U<<16),Reply,R);
  if (R->RequestCount!=Before) R->PowerAttempted|=1ULL<<Rail;
  if (!Ok) return PowerTransportFailure(R);
  return TRUE;
}

STATIC BOOLEAN PowerSequenceBudget (ACPM_LAYOUT *L, N976N_ACPM_SNAPSHOT *R)
{
  UINT64 Used=L->ExcludedSequences|1;
  for (UINTN I=0;I<L->Length;I++) {
    Used|=1ULL<<((SramRead(R,L->TxBase+I*16)>>16)&63);
    Used|=1ULL<<((SramRead(R,L->RxBase+I*16)>>16)&63);
  }
  /* An inherited pair needs two rechecks before the touch callback plus
   * two final samples. Reserve all unused sequences before the callback. */
  UINTN Free=0,Required=(R->PowerMode==2 && R->LdoValues==N976N_TOUCH_WARM_LDOS)?4:2;
  for (UINTN Rail=0;Rail<2;Rail++)
    if (!((R->LdoValues>>(Rail*8))&0xC0)) Required+=4;
  for (UINTN I=1;I<64;I++) if (!(Used&(1ULL<<I))) Free++;
  if (Free<Required) return PowerFail(R,0x731,EFI_NOT_READY);
  return TRUE;
}

STATIC BOOLEAN PowerOn (ACPM_LAYOUT *L, UINTN Rail, N976N_ACPM_SNAPSHOT *R)
{
  UINT32 Original=(UINT32)(R->LdoValues>>(Rail*8))&255,Value;
  if ((Original&0xC0)!=0xC0) {
    if (!PowerUpdate(L,Rail,0xC0,R)) return FALSE;
    R->PowerChanged|=1ULL<<Rail;
    if (!PowerRead(L,Rail,&Value,R)) return FALSE;
  } else Value=Original;
  R->PowerEnabled|=(UINT64)Value<<(Rail*8);
  R->PowerValid|=1ULL<<Rail;
  if (Value!=(Original|0xC0)) return PowerFail(R,0x732,EFI_DEVICE_ERROR);
  return TRUE;
}

STATIC BOOLEAN PowerRestoreOne (ACPM_LAYOUT *L, UINTN Rail,
  N976N_ACPM_SNAPSHOT *R)
{
  UINT32 Original=(UINT32)(R->LdoValues>>(Rail*8))&255,Value;
  /* A fresh complete byte must still be exactly the value we established.
   * A changed VSEL/enable means another actor or ambiguous hardware outcome;
   * never overwrite its policy with a stale saved full-register value. */
  if (!PowerRead(L,Rail,&Value,R)) return FALSE;
  if (Value!=(Original|0xC0)) return PowerFail(R,0x735,EFI_DEVICE_ERROR);
  if (R->PowerChanged&(1ULL<<Rail)) {
    if (!PowerUpdate(L,Rail,Original&0xC0,R) ||
        !PowerRead(L,Rail,&Value,R)) return FALSE;
  }
  R->PowerRestored|=(UINT64)Value<<(Rail*8);
  R->PowerValid|=1ULL<<(Rail+2);
  if (Value!=Original) return PowerFail(R,0x736,EFI_DEVICE_ERROR);
  R->PowerRestoreMask|=1ULL<<Rail;
  return TRUE;
}

STATIC VOID PowerRun (ACPM_LAYOUT *L, N976N_ACPM_TOUCH_PROBE Callback,
  VOID *Context, N976N_ACPM_SNAPSHOT *R, BOOLEAN Retain)
{
  R->PowerPhase=2;R->PowerChecks|=ACPM_POWER_ORIGINAL;
  BOOLEAN Warm = Retain && R->LdoValues == N976N_TOUCH_WARM_LDOS;
  if (Retain && (R->LdoValues & 0xC0C0) && !Warm) {
    PowerFail(R,0x760,EFI_NOT_READY);return;
  }
  for (UINTN Rail=0;Rail<2;Rail++) {
    UINT32 Mode=(UINT32)(R->LdoValues>>(Rail*8))&0xC0;
    if (Mode && Mode!=0xC0) {
      PowerFail(R,0x730,EFI_UNSUPPORTED);return;
    }
  }
  /* Restoring IO-off while inherited analog remains on would violate the
   * source-backed shutdown dependency. Refuse that contradictory takeover. */
  if (!(R->LdoValues&0xC0) && (R->LdoValues&0xC000)) {
    PowerFail(R,0x730,EFI_UNSUPPORTED);return;
  }
  R->PowerChecks|=ACPM_POWER_POLICY;
  if (!PowerSequenceBudget(L,R)) return;
  if (Warm) {
    /* We only observe these inherited rails. Never update or restore an
     * enable field that was already set when SEC arrived. */
    R->PowerPhase=5;
    if (!PowerDelay(R,70000)) return;
    for (UINTN Rail=0;Rail<2;Rail++) {
      UINT32 Value;
      if (!PowerRead(L,Rail,&Value,R)) return;
      R->PowerEnabled |= (UINT64)Value << (Rail*8);
      R->PowerValid |= 1ULL << Rail;
    }
    if (R->PowerEnabled != R->LdoValues) {
      PowerFail(R,0x763,EFI_NOT_READY);return;
    }
    R->PowerChecks |= ACPM_POWER_ENABLED | ACPM_POWER_SETTLED;
  } else {
    R->PowerPhase=3;
    if (!PowerOn(L,0,R)) goto Cleanup;
    if (!PowerDelay(R,1000)) goto Cleanup;
    R->PowerPhase=4;
    if (!PowerOn(L,1,R)) goto Cleanup;
    R->PowerChecks|=ACPM_POWER_ENABLED;
    R->PowerPhase=5;
    if (!PowerDelay(R,70000)) goto Cleanup;
    R->PowerChecks|=ACPM_POWER_SETTLED;
  }
  R->PowerPhase=6;R->PowerCallbackCount=1;R->PowerChecks|=ACPM_POWER_TOUCH;
  R->PowerCallbackRetired=Callback(Context)?1:0;
  if (!R->PowerCallbackRetired) {
    PowerFail(R,0x734,EFI_NOT_READY);
    if (Warm) return; /* No PMIC writes were made in this attempt. */
    goto Cleanup;
  }
  R->PowerChecks|=ACPM_POWER_TOUCH_RETIRED;
  if (Retain) {
    /* Retained power is a separate state, never ACPM_POWER_RESTORED. Both
     * control bytes must still equal the VSEL-preserving values we set. */
    for (UINTN Rail=0;Rail<2;Rail++) {
      UINT32 Value;
      if (!PowerRead(L,Rail,&Value,R) ||
          Value!=(((UINT32)(R->LdoValues>>(Rail*8))&255)|0xC0)) {
        PowerFail(R,0x761,EFI_DEVICE_ERROR);return;
      }
    }
    R->PowerRestoreStatus=EFI_NOT_READY;return;
  }
Cleanup:
  R->PowerPhase=7;R->PowerRestoreStatus=EFI_NOT_READY;
  /* A possibly applied update without its matched success is ambiguous.
   * No further request or speculative power rollback is permitted. */
  if (R->Quarantined || R->TransportFailure ||
      (R->PowerAttempted&~R->PowerChanged) ||
      (R->PowerCallbackCount && !R->PowerCallbackRetired)) {
    R->PowerRestoreReason=R->PowerReason?R->PowerReason:0x737;return;
  }
  /* If L27 was never enabled, only undo L19 after fresh proof L27 remains
   * original. Otherwise normal shutdown is analog,4ms,digital. */
  for (UINTN I=0;I<2;I++) {
    UINTN Rail=1-I;
    if (!(R->PowerChanged&(1ULL<<Rail)) &&
        !(R->PowerValid&(1ULL<<Rail))) {
      UINT32 Value=0,Original=(UINT32)(R->LdoValues>>(Rail*8))&255;
      if (!PowerRead(L,Rail,&Value,R)) goto RestoreFailed;
      if (Value!=Original) {
        PowerFail(R,0x735,EFI_DEVICE_ERROR);goto RestoreFailed;
      }
      R->PowerRestored|=(UINT64)Value<<(Rail*8);
      R->PowerValid|=1ULL<<(Rail+2);R->PowerRestoreMask|=1ULL<<Rail;
    } else if (!PowerRestoreOne(L,Rail,R)) goto RestoreFailed;
    if (Rail==1 && (R->PowerChanged&2) && !PowerDelay(R,4000)) goto RestoreFailed;
  }
  R->PowerChecks|=ACPM_POWER_RESTORED;
  R->PowerRestoreStatus=EFI_SUCCESS;return;
RestoreFailed:
  if (!R->PowerRestoreReason) {
    R->PowerRestoreStatus=EFI_ERROR(R->Status)?R->Status:EFI_DEVICE_ERROR;
    R->PowerRestoreReason=R->PowerReason?R->PowerReason:0x736;
  }
}

STATIC BOOLEAN ProbeStateRetain (CONST N976N_ACPM_ADMISSION *A, BOOLEAN TouchRetired,
  UINT64 El, UINT64 Sctlr, UINT64 Daif, UINT64 CounterHz,
  N976N_ACPM_TOUCH_PROBE Callback, VOID *Context, N976N_ACPM_SNAPSHOT *R, BOOLEAN Retain)
{
  if (!R || ((UINTN)R&7) || (UINTN)R>MAX_UINTN-sizeof(*R) ||
      (A && (((UINTN)A&7) || (UINTN)A>MAX_UINTN-sizeof(*A) ||
       Overlap((UINTN)A,sizeof(*A),(UINTN)R,sizeof(*R))))) return FALSE;
  ZeroMem(R,sizeof(*R));
  R->Magic=N976N_ACPM_SNAPSHOT_MAGIC;R->Version=N976N_ACPM_SNAPSHOT_VERSION;R->Size=sizeof(*R);
  R->Profile=A?A->Profile:0;R->Phase=1;R->Status=EFI_INVALID_PARAMETER;
  R->CpuEl=El;R->CpuSctlr=Sctlr;R->CpuDaif=Daif;
  if (!Admission(A)) { Fail(R,0x720,EFI_INVALID_PARAMETER,0); return FALSE; }
  R->Checks=ACPM_CHECK_ADMISSION;
  if (!TouchRetired || El!=4 || (Sctlr&(BIT0|BIT2|BIT12|BIT25)) ||
      (Daif&0x3C0)!=0x3C0 || (A->Profile==0 && CounterHz!=26000000) ||
      (A->Profile==1 && !CounterHz)) {
    Fail(R,0x721,EFI_UNSUPPORTED,0); return FALSE;
  }
  R->Checks|=ACPM_CHECK_CPU;
  if (A->Profile==N976N_PLATFORM_PROFILE_QEMU) {
    R->Checks|=ACPM_CHECK_RETIRED;R->Phase=8;
    Fail(R,0x722,EFI_UNSUPPORTED,0);return TRUE;
  }
  R->CounterHz=CounterHz;R->Status=EFI_NOT_READY;R->Phase=2;
  if (Callback) {
    R->PowerMode=Retain?2:1;R->PowerPhase=1;R->PowerStatus=EFI_NOT_READY;
    R->PowerRestoreStatus=EFI_NOT_READY;
  }
  ACPM_LAYOUT L;ZeroMem(&L,sizeof(L)); L.ChannelId=2;
  if (!Metadata(&L,R) || !Layout(&L,R)) goto Done;
  R->Phase=3;
  UINT64 Initial=0,InitialPending=0;
  if (!Observe(&L,R,ACPM_STAGE_ACQUIRE,&Initial,&InitialPending) ||
      !IdleValues(&L,Initial,InitialPending,R)) {
    Fail(R,0x725,EFI_NOT_READY,0);goto Done;
  }
  L.SelectedMask=(UINT32)R->MaskBefore&ChannelBit(&L);L.MaskAcquired=TRUE;
  if (!Stable(&L,R)) {
    TransportFail(R,ACPM_FAIL_METADATA);
    Fail(R,0x726,EFI_NOT_READY,0);goto Done;
  }
  UINT64 Recheck=0,RecheckPending=0;
  if (!Observe(&L,R,ACPM_STAGE_ACQUIRE_CHECK,&Recheck,&RecheckPending) ||
      Recheck!=Initial) {
    if (!R->TransportFailure) TransportFail(R,ACPM_FAIL_INDEX_CHANGED);
    Fail(R,0x726,EFI_NOT_READY,0);goto Done;
  }
  if (!IdleValues(&L,Recheck,RecheckPending,R)) {
    Fail(R,0x725,EFI_NOT_READY,0);goto Done;
  }
  R->Checks|=ACPM_CHECK_IDLE;
  if (!Query(&L,0x58,0,R) || !Query(&L,0x60,1,R)) goto Done;
  if (Callback) PowerRun(&L,Callback,Context,R,Retain);
  if (!R->Reason) R->Status=EFI_SUCCESS;
Done:
  if (!R->Quarantined && (!R->WriteCount || R->RetireCheck==ACPM_RETIRE_ALL))
    R->Checks|=ACPM_CHECK_RETIRED;
  if (Callback) {
    if (R->Reason && !R->PowerReason) PowerTransportFailure(R);
    if (R->Checks&ACPM_CHECK_RETIRED) R->PowerChecks|=ACPM_POWER_TRANSPORT_RETIRED;
    if (!R->PowerReason && R->PowerChecks==(Retain ? (ACPM_POWER_ALL & ~ACPM_POWER_RESTORED) : ACPM_POWER_ALL)) R->PowerStatus=EFI_SUCCESS;
    R->PowerPhase=8;
  }
  R->Phase=8;
  return TRUE;
}

STATIC BOOLEAN ProbeStateEx (CONST N976N_ACPM_ADMISSION *A, BOOLEAN TouchRetired,
  UINT64 El, UINT64 Sctlr, UINT64 Daif, UINT64 CounterHz,
  N976N_ACPM_TOUCH_PROBE Callback, VOID *Context, N976N_ACPM_SNAPSHOT *R)
{ return ProbeStateRetain(A,TouchRetired,El,Sctlr,Daif,CounterHz,Callback,Context,R,FALSE); }

STATIC BOOLEAN ProbeState (CONST N976N_ACPM_ADMISSION *A, BOOLEAN TouchRetired,
  UINT64 El, UINT64 Sctlr, UINT64 Daif, UINT64 CounterHz, N976N_ACPM_SNAPSHOT *R)
{ return ProbeStateEx(A,TouchRetired,El,Sctlr,Daif,CounterHz,NULL,NULL,R); }

/* AArch64 entry wrapper: this routine is used only before MMU/cache activation. */
STATIC UINT64 AcpmCounter (VOID)
{ UINT64 V; __asm__ volatile ("mrs %0, cntpct_el0":"=r"(V));return V; }

STATIC bool ReadTopologyWord (void *Ctx, uint32_t Offset, uint32_t *Value)
{
  if (!Range(Offset,4)) return false;
  *Value=SramRead(Ctx,Offset);
  return true;
}

STATIC N976N_A55_CLOCK_RESULT Get1Pll (UINT32 Raw[8])
{
  CONST UINT32 Offsets[]={N976N_A55_CLOCK_PATH_OFFSET,N976N_A55_CLOCK_PARENT_OFFSET,
                          N976N_A55_CLOCK_APLL_OFFSET,N976N_A55_CLOCK_PLL_OFFSET};
  for (UINTN Pass=0;Pass<2;Pass++) {
    for (UINTN I=0;I<4;I++)
      Raw[Pass*4+I]=MmioRead32(N976N_A55_CLOCK_CMU_BASE+Offsets[I]);
    MemoryFence();
  }
  N976N_A55_CLOCK_SAMPLE Sample;
  STATIC_ASSERT(sizeof(Sample)==8*sizeof(UINT32),"PLL capture layout");
  CopyMem(&Sample,Raw,sizeof(Sample));
  return N976nA55ClockDecode(&Sample);
}

STATIC UINT32 Get1Khz (N976N_A55_CLOCK_RESULT P)
{
  return P.Reason==N976nA55ClockPll && P.WithinDtPolicy && P.Hertz%1000==0 ?
    (UINT32)(P.Hertz/1000) : 0;
}

/* Early phone SEC, one BSP, IRQ/FIQ masked, caches/MMU off. No Windows or
 * secondary AP channel client exists yet. SRAM exclusion and observed
 * retirement establish only this bounded AP transaction, not a remote lock. */
STATIC UINT32 Get1GateMask (CONST N976N_ACPM_ADMISSION *A, BOOLEAN Board,
  BOOLEAN Retired, UINT64 El, UINT64 Sctlr, UINT64 Daif, UINT64 Hz)
{
  UINT32 M=0;
  if (!Admission(A)) M|=BIT0;
  if (!A || A->Profile!=N976N_PLATFORM_PROFILE_PHONE) M|=BIT1;
  if (!Board) M|=BIT2;
  if (!Retired) M|=BIT3;
  if (El!=4) M|=BIT4;
  if (Sctlr&(BIT0|BIT2|BIT12|BIT25)) M|=BIT5;
  if ((Daif&0x3C0)!=0x3C0) M|=BIT6;
  if (Hz!=26000000) M|=BIT7;
  return M;
}

STATIC BOOLEAN AcquireStepChannel (ACPM_LAYOUT *L, UINT32 Id, N976N_ACPM_SNAPSHOT *R)
{
  ZeroMem(L,sizeof(*L)); L->ChannelId=Id;
  if (!Metadata(L,R) || !Layout(L,R) || !Stable(L,R)) return FALSE;
  UINT64 Index=0, PendingBits=0;
  if (!Observe(L,R,ACPM_STAGE_ACQUIRE,&Index,&PendingBits) ||
      !IdleValues(L,Index,PendingBits,R)) return FALSE;
  L->SelectedMask=(UINT32)R->MaskBefore&ChannelBit(L); L->MaskAcquired=TRUE;
  return IdleStable(L,Index,ACPM_STAGE_ACQUIRE_CHECK,R);
}

/* Samsung acpm.c uses the resident DVFS plugin base plus the DT FVMap offset.
 * Zero is a valid SRAM-relative base for an already resident plugin. Never
 * follow a firmware pointer outside the admitted SRAM. No voltage writes. */
STATIC BOOLEAN CheckStepOpp (ACPM_LAYOUT *L, N976N_ACPM_SNAPSHOT *R, N976N_GET1_GATE *G)
{
  STATIC CONST CHAR8 Name[]="plugin_DVFS_0_0_0.fw";
  UINT32 Map=0, Found=0;
  for (UINT32 I=0;I<L->Framework[1];++I) {
    UINT32 Desc=L->Framework[0]+48*I;
    if (SramRead(R,Desc)!=4) continue;
    ++Found;
    if ((SramRead(R,Desc+32)&255)!=1 || (SramRead(R,Desc+40)&255)!=1) return FALSE;
    UINT32 Addr=SramRead(R,Desc+44);
    if (!Addr || Addr>N976N_ACPM_SRAM_BYTES-sizeof(Name)) return FALSE;
    for (UINT32 J=0;J<sizeof(Name);++J) {
      UINT32 At=Addr+J;
      if ((UINT8)(SramRead(R,At&~3U)>>((At&3)*8))!=(UINT8)Name[J]) return FALSE;
    }
    UINT64 At=(UINT64)(SramRead(R,Desc+4)&~1U)+0xa400;
    if (!Range(At,8192)) return FALSE;
    Map=(UINT32)At;
  }
  if (Found!=1) return FALSE;
  G->FvBase=Map;
  CONST UINT32 RingOffsets[]={L->TxRear,L->TxFront,L->TxBase,L->RxRear,L->RxFront,L->RxBase};
  for (UINTN I=0;I<ARRAY_SIZE(RingOffsets);I++)
    if (Overlap(Map,8192,RingOffsets[I],I%3==2 ? L->Length*16 : 4)) return FALSE;
  /* sizeof Samsung fvmap_header = 24; CPUCL0 is domain 2, ratevolt offset is u16 at 20. */
  UINT32 Header=Map+2*24, Shape=SramRead(R,Header);
  G->FvHeader=Shape;
  if ((Shape&0xffffff)!=0x031302U) return FALSE; /* id 2, 19 levels, 3 members */
  UINT32 Off=SramRead(R,Header+20)&0xffffU;
  if (Off<3*24 || (Off&3) || Off>8192-19*8) return FALSE;
  /* This same-phone FVMap slice contains the two endpoints and six
   * intervening policy rows. The ACPM receives one upward request. */
  STATIC CONST UINT32 Interval[]={STEP_TARGET_KHZ,1846000,1742000,1586000,
                                 1456000,1300000,1157000,STEP_START_KHZ};
  UINT32 Previous=MAX_UINT32;
  UINTN Seen=0;
  for (UINT32 I=0;I<19;I++) {
    UINT32 At=Map+Off+8*I, Rate=SramRead(R,At), Uv=SramRead(R,At+4);
    if (!Rate || Rate>=Previous) return FALSE;
    Previous=Rate;
    if (Rate<STEP_START_KHZ || Rate>STEP_TARGET_KHZ) continue;
    if (Seen>=ARRAY_SIZE(Interval) || Rate!=Interval[Seen++]) return FALSE;
    if (Rate==STEP_TARGET_KHZ) G->TargetUv=Uv;
    if (Rate==STEP_START_KHZ) G->StartUv=Uv;
  }
  return Seen==ARRAY_SIZE(Interval) && G->StartUv==STEP_START_UV && G->TargetUv==STEP_TARGET_UV;
}

STATIC UINT32 SampleUntilPll (UINT32 Target, UINT32 Raw[8], UINT64 Hz)
{
  UINT64 Start=AcpmCounter();
  UINT32 Khz=0;
  for (UINT32 I=0;I<2048;I++) {
    Khz=Get1Khz(Get1Pll(Raw));
    if (Khz==Target || AcpmCounter()-Start>=Hz/500) break;
  }
  return Khz;
}

STATIC BOOLEAN Get1State (CONST N976N_ACPM_ADMISSION *A, BOOLEAN Board, BOOLEAN PriorRetired,
  UINT64 El, UINT64 Sctlr, UINT64 Daif, UINT64 Hz, UINT64 Mpidr, UINT64 Midr,
  N976N_ACPM_SNAPSHOT *R, N976N_GET1 *D,
  N976N_GET1_GATE *G)
{
  ACPM_LAYOUT L;
  ZeroMem(R,sizeof(*R)); ZeroMem(D,sizeof(*D));
  D->Magic=GET1_MAGIC; D->Version=3; D->Bytes=sizeof(*D); D->Outcome=Get1Refused;
  G->BoardOk=Board; G->PmicRetired=PriorRetired; G->Stage=StepBoard;
  G->CurrentEl=El; G->Sctlr=Sctlr; G->Daif=Daif; G->CounterHz=Hz;
  G->GateMask=Get1GateMask(A,Board,PriorRetired,El,Sctlr,Daif,Hz);
  if ((Mpidr&0xff00ffffffULL)!=0 || ((Midr>>24)&0xff)!=0x41 || ((Midr>>4)&0xfff)!=0xd05)
    G->GateMask|=BIT8; /* Cortex-A55 BSP, not another online cluster */
  if (G->GateMask) { D->Reason=0x901; return FALSE; }

  R->CounterHz=Hz;
  G->Stage=StepThermalChannel;
  if (!AcquireStepChannel(&L,9,R)) goto Finish;
  G->Stage=StepOppTable;
  if (!CheckStepOpp(&L,R,G)) goto Finish;
  G->Stage=StepTemperature;
  UINT32 Thermal[4]={0};
  BOOLEAN Received=Transfer(&L,0,0,Thermal,R);
  G->ThermalRequests=(UINT32)R->RequestCount; G->ThermalReplies=(UINT32)R->ResponseCount;
  G->ThermalRetire=(UINT32)R->RetireCheck;
  G->TmuWord1=Thermal[1]; G->TmuWord2=Thermal[2]; G->TempC=Thermal[1]>>24;
  if (!Received || G->ThermalRetire!=ACPM_RETIRE_ALL || G->ThermalReplies!=1 ||
      (Thermal[1]&0xffffff)!=0x020002 || (Thermal[2]&255) || G->TempC<10 || G->TempC>65)
    goto Finish;
  UINT64 SampleTime=AcpmCounter();

  ZeroMem(R,sizeof(*R)); R->CounterHz=Hz; G->Stage=StepRateChannel;
  DvfsTopology Shape;
  if (DvfsObserveSram(ReadTopologyWord,R,&Shape)!=DvfsOk ||
      !AcquireStepChannel(&L,0,R) || Shape.rate.slots!=L.Length) goto Finish;
  D->DescriptorOffset=(UINT32)R->ChannelOffset; D->Slots=L.Length;
  D->SlotBytes=16; D->PluginOwner=L.Channel[L.Selected][2];
  D->SramBase=(UINT32)A->Sram; D->TxBaseOffset=L.TxBase; D->RxBaseOffset=L.RxBase;
  G->Stage=StepOppTable;
  UINT32 FirstMap=G->FvBase;
  if (!CheckStepOpp(&L,R,G) || FirstMap!=G->FvBase) goto Finish;
  G->Stage=StepStartPll;
  D->BeforeKhz=Get1Khz(Get1Pll(D->RawPllBefore));
  if (D->BeforeKhz!=STEP_START_KHZ || AcpmCounter()-SampleTime>Hz/10) goto Finish;
  G->Stage=StepRaise;
  if (!Transfer(&L,0,STEP_TARGET_KHZ,D->Reply,R)) goto Finish;
  G->UpSequence=(UINT32)R->Sequence; G->UpRetire=(UINT32)R->RetireCheck;
  D->Outcome=Get1Unconfirmed;
  G->Stage=StepObserve;
  D->AfterKhz=SampleUntilPll(STEP_TARGET_KHZ,D->RawPllAfter,Hz);
  /* After an owned, retired upward command, request the original OPP exactly
   * once. Even a delayed or inconclusive PLL sample must not leave a known
   * completed request in force. Never issue a second command on quarantine. */
  G->Stage=StepRestore;
  if (!Transfer(&L,0,STEP_START_KHZ,D->Reply,R)) goto Finish;
  G->DownSequence=(UINT32)R->Sequence; G->DownRetire=(UINT32)R->RetireCheck;
  G->Stage=StepEnd;
  G->ReturnedKhz=SampleUntilPll(STEP_START_KHZ,G->RawPllRestored,Hz);
  if (D->AfterKhz==STEP_TARGET_KHZ && G->ReturnedKhz==STEP_START_KHZ &&
      R->ResponseCount==2 && R->RetireCheck==ACPM_RETIRE_ALL)
    D->Outcome=Get1Matched;
Finish:
  if (R->Quarantined || (R->RequestCount && R->RetireCheck!=ACPM_RETIRE_ALL))
    D->Outcome=Get1Quarantined;
  D->Reason=(UINT32)R->Reason; D->Predicate=(UINT32)R->TransportFailure;
  D->Retire=(UINT32)R->RetireCheck; D->Sequence=(UINT32)R->Sequence;
  if (G->Stage>=StepRateChannel && D->Slots) {
    D->Requests=(UINT32)R->RequestCount; D->Responses=(UINT32)R->ResponseCount;
  }
  return D->Outcome==Get1Matched;
}

VOID N976nGet1Run (CONST N976N_ACPM_ADMISSION *A, BOOLEAN Board, BOOLEAN PriorRetired,
                   N976N_GET1 *D, N976N_GET1_GATE *G)
{
  UINT64 El,Sctlr,Daif,Hz,Mpidr,Midr;
  __asm__ volatile ("mrs %0, mpidr_el1":"=r"(Mpidr));
  __asm__ volatile ("mrs %0, midr_el1":"=r"(Midr));
  __asm__ volatile ("mrs %0, CurrentEL":"=r"(El));
  __asm__ volatile ("mrs %0, sctlr_el1":"=r"(Sctlr));
  __asm__ volatile ("mrs %0, daif":"=r"(Daif));
  __asm__ volatile ("mrs %0, cntfrq_el0":"=r"(Hz));
  N976N_ACPM_SNAPSHOT Transport;
  Get1State(A,Board,PriorRetired,El,Sctlr,Daif,Hz,Mpidr,Midr,&Transport,D,G);
}
BOOLEAN EFIAPI N976nProbeAcpm (
  CONST N976N_ACPM_ADMISSION *Admission, BOOLEAN TouchRetired,
  N976N_ACPM_SNAPSHOT *Snapshot)
{
  UINT64 El,Sctlr,Daif,Hz;
  __asm__ volatile ("mrs %0, CurrentEL":"=r"(El));
  __asm__ volatile ("mrs %0, sctlr_el1":"=r"(Sctlr));
  __asm__ volatile ("mrs %0, daif":"=r"(Daif));
  __asm__ volatile ("mrs %0, cntfrq_el0":"=r"(Hz));
  return ProbeState(Admission,TouchRetired,El,Sctlr,Daif,Hz,Snapshot);
}

BOOLEAN EFIAPI N976nProbePoweredTouchAcpm (
  CONST N976N_ACPM_ADMISSION *Admission, BOOLEAN TouchRetired,
  N976N_ACPM_TOUCH_PROBE Callback, VOID *Context,
  N976N_ACPM_SNAPSHOT *Snapshot)
{
  UINT64 El,Sctlr,Daif,Hz;
  __asm__ volatile ("mrs %0, CurrentEL":"=r"(El));
  __asm__ volatile ("mrs %0, sctlr_el1":"=r"(Sctlr));
  __asm__ volatile ("mrs %0, daif":"=r"(Daif));
  __asm__ volatile ("mrs %0, cntfrq_el0":"=r"(Hz));
  if (!Callback) return FALSE;
  return ProbeStateEx(Admission,TouchRetired,El,Sctlr,Daif,Hz,Callback,Context,Snapshot);
}

BOOLEAN EFIAPI N976nRetainTouchPowerAcpm (
  CONST N976N_ACPM_ADMISSION *Admission, BOOLEAN TouchRetired,
  N976N_ACPM_TOUCH_PROBE Callback, VOID *Context,
  N976N_ACPM_SNAPSHOT *Snapshot)
{
  UINT64 El,Sctlr,Daif,Hz;
  __asm__ volatile ("mrs %0, CurrentEL":"=r"(El));
  __asm__ volatile ("mrs %0, sctlr_el1":"=r"(Sctlr));
  __asm__ volatile ("mrs %0, daif":"=r"(Daif));
  __asm__ volatile ("mrs %0, cntfrq_el0":"=r"(Hz));
  if (!Callback) return FALSE;
  return ProbeStateRetain(Admission,TouchRetired,El,Sctlr,Daif,Hz,Callback,Context,Snapshot,TRUE);
}
