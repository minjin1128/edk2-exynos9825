/* SPDX-License-Identifier: MIT
 * Adapted from SEC90 CTRL1 A55Probe.c and dev2 GicDiagPages.h. Only
 * identity-mapped, firmware-owned translation tables may be walked. No
 * descriptor from the firmware memory map alone authorizes a CPU access.
 */
typedef struct { UINT64 El, Sctlr, Tcr, Root, Mair; } REGIME;
typedef enum { DiagDevice, DiagCode, DiagWriteBack } PAGE_KIND;

#ifndef N976N_DIAG_HOST
STATIC VOID ReadRegime(REGIME *C) {
  ZeroMem(C,sizeof(*C));
  __asm__ volatile("mrs %0,CurrentEL" : "=r"(C->El));
  if (C->El != 4) return;
  __asm__ volatile("mrs %0,SCTLR_EL1" : "=r"(C->Sctlr));
  __asm__ volatile("mrs %0,TCR_EL1" : "=r"(C->Tcr));
  __asm__ volatile("mrs %0,TTBR0_EL1" : "=r"(C->Root));
  __asm__ volatile("mrs %0,MAIR_EL1" : "=r"(C->Mair));
}
#else
STATIC VOID ReadRegime(REGIME *C);
#endif

STATIC BOOLEAN InHeap(UINT64 Address, UINTN Count) {
  return Count && Count<=8 && !(Address & (PAGE-1)) &&
    Address>=N976N_BOOTSTRAP_HEAP_BASE && Address<=N976N_BOOTSTRAP_HEAP_END-Count*PAGE;
}

STATIC BOOLEAN IdentityLeaf(UINT64 Address, CONST REGIME *C, PAGE_KIND Kind) {
  UINTN T0=C->Tcr&63;
  if ((Address & (PAGE-1)) || C->El!=4 || (C->Sctlr&5)!=5 || (C->Sctlr&BIT25) ||
      T0<16 || T0>39 || (C->Tcr&(BIT7|BIT14|BIT15|BIT37|BIT39|BIT40|BIT59)) ||
      ((C->Tcr>>32)&7)>5 || (C->Root&0xffe) || Address>MAX_UINT64-PAGE ||
      Address+PAGE>(1ULL<<(64-T0))) return FALSE;
  UINT64 Table=C->Root&TT_ADDRESS_MASK_DESCRIPTION_TABLE, Entry=0;
  for (UINTN L=(T0-16)/9; L<=3; ++L) {
    if (!InHeap(Table,1)) return FALSE;
    Entry=((CONST volatile UINT64 *)(UINTN)Table)[(Address>>(12+(3-L)*9))&511];
    if ((Entry&3)!=3) return FALSE;
    if (L<3) {
      if (Entry&(BIT59|BIT60|BIT61|BIT62|BIT63)) return FALSE;
      Table=Entry&TT_ADDRESS_MASK_DESCRIPTION_TABLE;
    }
  }
  if ((Entry&TT_ADDRESS_MASK_BLOCK_ENTRY)!=Address || !(Entry&TT_AF)) return FALSE;
  UINT64 Type=(C->Mair>>(((Entry>>2)&7)*8))&255;
  UINT64 Xn=Entry&(TT_PXN_MASK|TT_UXN_MASK);
  if (Kind==DiagCode)
    return (Entry&TT_AP_MASK)==TT_AP_NO_RO && !Xn && Type==255 &&
           (Entry&TT_SH_MASK)==TT_SH_INNER_SHAREABLE;
  if ((Entry&TT_AP_MASK)!=TT_AP_NO_RW || Xn!=(TT_PXN_MASK|TT_UXN_MASK)) return FALSE;
  return Kind==DiagWriteBack ? Type==255 && (Entry&TT_SH_MASK)==TT_SH_INNER_SHAREABLE :
                               Type==0 && (Entry&TT_SH_MASK)==0;
}

STATIC BOOLEAN Owned(UINT64 Base, UINTN Count) {
  if (!Count || Count>8 || (Base&(PAGE-1)) || Base>MAX_UINT64-Count*PAGE) return FALSE;
  UINTN Size=0, Key=0, Stride=0, Capacity=0;
  UINT32 Version=0;
  EFI_MEMORY_DESCRIPTOR *Map=NULL;
  EFI_STATUS S=gBS->GetMemoryMap(&Size,NULL,&Key,&Stride,&Version);
  for (UINTN Try=0; Try<3 && S==EFI_BUFFER_TOO_SMALL; ++Try) {
    if (Size<=Capacity || Stride<sizeof(*Map) || (Stride&7) ||
        Stride>(MAX_UINTN-Size)/8) return FALSE;
    Capacity=Size+8*Stride;
    Map=AllocatePool(Capacity);
    if (!Map) return FALSE;
    Size=Capacity;
    S=gBS->GetMemoryMap(&Size,Map,&Key,&Stride,&Version);
    if (S==EFI_BUFFER_TOO_SMALL) { FreePool(Map); Map=NULL; }
  }
  if (!Map) return FALSE;
  BOOLEAN Ok=!EFI_ERROR(S) && Version==EFI_MEMORY_DESCRIPTOR_VERSION &&
    Size && Size<=Capacity && Stride>=sizeof(*Map) && !(Stride&7) && !(Size%Stride);
  UINT64 Mask=0;
  for (UINTN I=0; Ok && I<Size; I+=Stride) {
    CONST EFI_MEMORY_DESCRIPTOR *D=(CONST VOID *)((CONST UINT8 *)Map+I);
    if ((D->PhysicalStart&(PAGE-1)) || !D->NumberOfPages ||
        D->NumberOfPages>(MAX_UINT64-D->PhysicalStart)/PAGE) { Ok=FALSE; break; }
    UINT64 End=D->PhysicalStart+D->NumberOfPages*PAGE;
    if (End<=Base || D->PhysicalStart>=Base+Count*PAGE) continue;
    if (D->Type!=EfiReservedMemoryType || (D->Attribute&EFI_MEMORY_RUNTIME)) { Ok=FALSE; break; }
    for (UINTN P=0; P<Count; ++P) {
      UINT64 Addr=Base+P*PAGE, Bit=1ULL<<P;
      if (Addr<D->PhysicalStart || Addr>=End) continue;
      if (Mask&Bit) { Ok=FALSE; break; }
      Mask|=Bit;
    }
  }
  FreePool(Map);
  return Ok && Mask==((1ULL<<Count)-1);
}

STATIC BOOLEAN PageAttributes(UINT64 Address, CONST REGIME *C, PAGE_KIND Kind) {
  EFI_GCD_MEMORY_SPACE_DESCRIPTOR G;
  UINT64 Attr=0, Want=Kind==DiagCode ? EFI_MEMORY_RO : EFI_MEMORY_XP;
  if (!IdentityLeaf(Address,C,Kind) || EFI_ERROR(gDS->GetMemorySpaceDescriptor(Address,&G)) ||
      G.GcdMemoryType!=EfiGcdMemoryTypeSystemMemory || G.BaseAddress>Address ||
      G.Length<PAGE || Address-G.BaseAddress>G.Length-PAGE ||
      G.Attributes!=(Want|(Kind==DiagDevice ? EFI_MEMORY_UC : EFI_MEMORY_WB))) return FALSE;
  return !EFI_ERROR(mAttributes->GetMemoryAttributes(mAttributes,Address,PAGE,&Attr)) && Attr==Want;
}
