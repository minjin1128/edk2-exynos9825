/* SPDX-License-Identifier: MIT
 * SEC88 FIX1 four-page ownership and W^X contract, with bounded map growth.
 * Source: edk2/sec88-fix1/N976nPlatformPkg/Library/PlatformBootManagerLib/A55Probe.c
 */
typedef struct {UINT64 El,Sctlr,Tcr,Root,Mair,Mpidr,Midr;} A55_CPU;
#ifdef N976N_A55_HOST_TEST
STATIC VOID A55ReadCpu(A55_CPU *C);
#else
STATIC VOID A55ReadCpu(A55_CPU *C) {
  ZeroMem(C,sizeof(*C));
  __asm__ volatile("mrs %0, CurrentEL":"=r"(C->El));
  if(C->El!=4)return;
  __asm__ volatile("mrs %0, sctlr_el1":"=r"(C->Sctlr));
  __asm__ volatile("mrs %0, tcr_el1":"=r"(C->Tcr));
  __asm__ volatile("mrs %0, ttbr0_el1":"=r"(C->Root));
  __asm__ volatile("mrs %0, mair_el1":"=r"(C->Mair));
  __asm__ volatile("mrs %0, mpidr_el1":"=r"(C->Mpidr));
  __asm__ volatile("mrs %0, midr_el1":"=r"(C->Midr));
}
#endif

/* Actual identity leaves; follow only firmware-owned low table pages. Code
 * is Normal WB/RO/X (AP permissions forbid EL0), every other arena page
 * Device/RW/PXN/UXN. Match the existing EDK2 executable-page contract.
 * A table attribute or block mapping cannot silently widen the contract. */
STATIC BOOLEAN A55Page(UINT64 Address,CONST A55_CPU *C,BOOLEAN Code) {
  UINTN T0=C->Tcr&63;
  if((Address&4095) || C->El!=4 || (C->Sctlr&5)!=5 || (C->Sctlr&BIT25) ||
     T0<16 || T0>39 || (C->Tcr&(BIT7|BIT14|BIT15|BIT37|BIT39|BIT40|BIT59)) ||
     ((C->Tcr>>32)&7)>5 || (C->Root&0xFFE) || Address>MAX_UINT64-PAGE ||
     Address+PAGE>(1ULL<<(64-T0)))return FALSE;
  UINT64 Table=C->Root&TT_ADDRESS_MASK_DESCRIPTION_TABLE,Entry=0;
  for(UINTN L=(T0-16)/9;L<=3;++L) {
    if(Table<N976N_BOOTSTRAP_HEAP_BASE || Table>N976N_BOOTSTRAP_HEAP_END-PAGE)return FALSE;
    Entry=((volatile UINT64 *)(UINTN)Table)[(Address>>(12+(3-L)*9))&511];
    if((Entry&3)!=3)return FALSE;
    if(L<3) {
      if(Entry&(BIT59|BIT60|BIT61|BIT62|BIT63))return FALSE;
      Table=Entry&TT_ADDRESS_MASK_DESCRIPTION_TABLE;
    }
  }
  if((Entry&TT_ADDRESS_MASK_BLOCK_ENTRY)!=Address || !(Entry&TT_AF))return FALSE;
  UINT64 Mair=(C->Mair>>(((Entry>>2)&7)*8))&255;
  if(Code)return (Entry&TT_AP_MASK)==TT_AP_NO_RO && !(Entry&(TT_PXN_MASK|TT_UXN_MASK)) &&
    (Entry&TT_SH_MASK)==TT_SH_INNER_SHAREABLE && Mair==255;
  return (Entry&TT_AP_MASK)==TT_AP_NO_RW &&
    (Entry&(TT_PXN_MASK|TT_UXN_MASK))==(TT_PXN_MASK|TT_UXN_MASK) &&
    (Entry&TT_SH_MASK)==0 && Mair==0;
}

STATIC BOOLEAN A55ArenaBounds(UINT64 A) {
  return !(A&(PAGE-1)) && A>=N976N_BOOTSTRAP_HEAP_BASE &&
    A<=N976N_BOOTSTRAP_HEAP_END-N976N_A55_PROBE_ARENA_BYTES;
}

STATIC BOOLEAN A55Owned(UINT64 A) {
  UINTN Bytes=0, Key=0, Stride=0;
  UINT32 Version=0;
  EFI_MEMORY_DESCRIPTOR *Map=NULL;
  EFI_STATUS S=gBS->GetMemoryMap(&Bytes,NULL,&Key,&Stride,&Version);
  for (UINTN Try=0; S==EFI_BUFFER_TOO_SMALL && Try<3; ++Try) {
    if (!Bytes || Stride<sizeof(*Map) || Stride>(MAX_UINTN-Bytes)/8) return FALSE;
    UINTN Capacity=Bytes+8*Stride;
    Map=AllocatePool(Capacity);
    if (!Map) return FALSE;
    Bytes=Capacity;
    S=gBS->GetMemoryMap(&Bytes,Map,&Key,&Stride,&Version);
    if (EFI_ERROR(S) || Bytes>Capacity) {
      FreePool(Map);
      Map=NULL;
      if (S!=EFI_BUFFER_TOO_SMALL) return FALSE;
    }
  }
  if (EFI_ERROR(S) || !Map) return FALSE;
  UINT64 Covered=0;
  BOOLEAN Ok=Stride>=sizeof(*Map) && !(Stride % _Alignof(EFI_MEMORY_DESCRIPTOR)) && Bytes && !(Bytes%Stride);
  for(UINTN I=0;Ok && I<Bytes;I+=Stride) {
    CONST EFI_MEMORY_DESCRIPTOR *D=(CONST VOID *)((CONST UINT8 *)Map+I);
    if((D->PhysicalStart&(PAGE-1)) || !D->NumberOfPages || D->NumberOfPages>MAX_UINT64/PAGE ||
       D->PhysicalStart>MAX_UINT64-D->NumberOfPages*PAGE){Ok=FALSE;break;}
    UINT64 End=D->PhysicalStart+D->NumberOfPages*PAGE;
    if(End<=A || D->PhysicalStart>=A+N976N_A55_PROBE_ARENA_BYTES)continue;
    if(D->Type!=EfiReservedMemoryType || (D->Attribute&EFI_MEMORY_RUNTIME)){Ok=FALSE;break;}
    for(UINTN P=0;P<4;++P)if(D->PhysicalStart<=A+P*PAGE && End>=A+(P+1)*PAGE) {
      if(Covered&(1ULL<<P)){Ok=FALSE;break;}
      Covered|=1ULL<<P;
    }
  }
  FreePool(Map);
  return Ok && Covered==15;
}

STATIC BOOLEAN A55Maps(UINT64 A) {
  if(!A55ArenaBounds(A) || !mAttributes || !A55Owned(A))return FALSE;
  A55_CPU C;A55ReadCpu(&C);
  for(UINTN I=0;I<4;++I) {
    UINT64 P=A+I*PAGE,Attr=0,Want=I==1?EFI_MEMORY_RO:EFI_MEMORY_XP;
    EFI_GCD_MEMORY_SPACE_DESCRIPTOR G;
    if(!A55Page(P,&C,I==1) || EFI_ERROR(gDS->GetMemorySpaceDescriptor(P,&G)) ||
       G.GcdMemoryType!=EfiGcdMemoryTypeSystemMemory || G.BaseAddress>P ||
       G.Length<PAGE || P-G.BaseAddress>G.Length-PAGE ||
       G.Attributes!=(Want|(I==1?EFI_MEMORY_WB:EFI_MEMORY_UC)) ||
       EFI_ERROR(mAttributes->GetMemoryAttributes(mAttributes,P,PAGE,&Attr)) || Attr!=Want)return FALSE;
  }
  return TRUE;
}

