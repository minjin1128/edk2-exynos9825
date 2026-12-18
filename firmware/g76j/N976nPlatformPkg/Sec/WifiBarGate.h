/* SPDX-License-Identifier: MIT */
// Single-CPU pre-MMU admission for downstream CPU PIO. See SOURCES.md.
// SEC-only: one fixed memory read with the known function's memory decoder off.
#define BAR_MEM_PAGE 0x14403000U
#define BAR_WINDOW 0x14401440U  // bridge base 0x14400000, limit 0x144fffff
#define BAR_ERR_RESPONSE (DBI + 0x8d0)
#define BAR_CORE_VERSION (DBI + 0x8f8)

STATIC BOOLEAN
WifiBarWindowsIdle (UINT32 Old, N976N_WIFI_LINK_RESULT *Out)
{
  // Viewport mode reports the number of implemented selector bits. Unmapped
  // slots inside that range may read as zero. Never probe them by writing targets.
  BOOLEAN Idle = FALSE;
  UINT32 Last;
  MmioWrite32 (DBI + 0x900, 0xff);
  Last = MmioRead32 (DBI + 0x900);
  if (Last < 1 || Last > 255) goto Done;
  for (UINT32 Dir=0; Dir<2; ++Dir) {
    for (UINT32 I=0; I<=Last; ++I) {
      UINT32 Select = (Dir << 31) | I;
      MmioWrite32 (DBI + 0x900, Select);
      if (MmioRead32 (DBI + 0x900) != Select ||
          (MmioRead32 (DBI + 0x908) & ENABLE)) goto Done;
    }
  }
  Idle = TRUE;
Done:
  MmioWrite32 (DBI + 0x900, Old);
  if (MmioRead32 (DBI + 0x900) != Old) Out->Cleanup |= 1;
  if (!Idle) Out->Detail=DBI+0x908;
  return Idle && !Out->Cleanup;
}

STATIC BOOLEAN
BarErrorBitsClear (N976N_WIFI_LINK_RESULT *Out, UINT32 Offset, UINT32 Mask)
{
  UINT32 V=MmioRead32(DBI+Offset);
  if (V!=INVALID_MMIO && !(V&Mask)) return TRUE;
  Out->Detail=DBI+Offset;
  return FALSE;
}

STATIC BOOLEAN
BarNoPendingErrors (N976N_WIFI_LINK_RESULT *Out, UINT32 *Aer)
{
  *Aer=0;
  if (!BarErrorBitsClear(Out,4,0xf9000140U) ||
      !BarErrorBitsClear(Out,0x78,0xf000fU) ||
      !BarErrorBitsClear(Out,0x8c,7)) return FALSE;
  UINT32 Offset=0x100;
  for (UINTN I=0; I<64; ++I) {
    UINT32 H=MmioRead32(DBI+Offset);
    if (!H) return TRUE;
    if (H==INVALID_MMIO || !(H&0xffffU)) break;
    if ((H&0xffffU)==1) {
      if (Offset>0xfc8 || !(H & 0x000f0000U)) break;
      *Aer=Offset;
      return BarErrorBitsClear(Out,Offset+4,MAX_UINT32) &&
             BarErrorBitsClear(Out,Offset+0x10,MAX_UINT32) &&
             BarErrorBitsClear(Out,Offset+0x2c,7) &&
             BarErrorBitsClear(Out,Offset+0x30,0x7f);
    }
    UINT32 Next=H>>20;
    if (!Next) return TRUE;
    if (Next<Offset+4 || (Next&3)) break;
    Offset=Next;
  }
  Out->Detail=DBI+Offset;
  return FALSE;
}

#define BAR0_BASE 0x14400000U
#define RESTORE_VERIFIED (1U << 8)
STATIC CONST UINT32 mUnassigned[] = {4,0,4,0};
STATIC CONST UINT32 mMemRoute[] = {0,BAR_MEM_PAGE,0,BAR_MEM_PAGE+0xfff,BAR_MEM_PAGE,0,ENABLE};

typedef struct {
  CONST OWNER *Owner;
  N976N_WIFI_LINK_RESULT *Out;
  UINT32 View, SavedRoute[7], SavedBridge;
  UINT32 BarDirty, RouteTouched;
  BOOLEAN SavedEndpoint, SavedLocal, BarAssigned, RcDecode, BridgeTouched;
} BAR_TX;

STATIC BOOLEAN
BarFail (BAR_TX *T, UINT32 Reason, UINT32 Address)
{
  T->Out->Bar.Outcome=Reason;
  T->Out->Detail=Address;
  return FALSE;
}

// Validate locally owned supply, pins, clocks, reset and Gen1 x1 before
// touching the CFG or memory aperture. Only an explicitly journaled MSE
// transition may be in flight; all other low command bits must remain zero.
STATIC BOOLEAN
BarLocal (BAR_TX *T)
{
  CONST OWNER *O=T->Owner;
  N976N_WIFI_LINK_RESULT *R=T->Out;
  if (!O->Controller || !O->Rail || !O->Pins || !O->Selected || !O->AtuOwned ||
      O->SysContested || O->Used!=WIFI_FIELDS || R->Cleanup || R->SysValid!=7 ||
      R->VendorDevice!=0x447514e4 || R->ClassRevision!=0x02800005 ||
      R->Subsystem!=0x437514e4 || (R->Command & 0xf900ffff)) return FALSE;
  for (UINTN I=0; I<WIFI_FIELDS; ++I) {
    CONST FIELD *F=&O->Fields[I];
    if (F->Address!=mWifiFields[I].Address || F->Mask!=mWifiFields[I].Mask) return FALSE;
    UINT32 V=MmioRead32(F->Address);
    UINT32 Expected=I==23 ? (R->SysAfterMux & 0xfe) : mWifiFields[I].Live;
    if (V==INVALID_MMIO || (V & F->Mask)!=Expected) return FALSE;
  }
  if (MmioRead32(ELBI+0x1b8)!=2 || MmioRead32(ELBI+0x1d0)!=1 ||
      MmioRead32(ELBI+0x2c)!=1 || (MmioRead32(DBI+0x98)&31) ||
      (MmioRead32(DBI+0x18)&0xffffff)!=0x010100 || MmioRead32(DBI+0x7c)==INVALID_MMIO)
    return FALSE;
  UINT16 Rc=MmioRead16(DBI+4);
  return (Rc==0 || (T->RcDecode && Rc==2)) && LinkWithCommand(R,Rc);
}

STATIC BOOLEAN
BarView (BAR_TX *T, UINT32 View)
{
  if (!BarLocal(T) || MmioRead32(DBI+0x900)!=T->View)
    return BarFail(T,SecBarGuard,DBI+0x900);
  if (View!=T->View) {
    MmioWrite32(DBI+0x900,View);
    if (MmioRead32(DBI+0x900)!=View) return BarFail(T,SecBarGuard,DBI+0x900);
    T->View=View;
  }
  return TRUE;
}

STATIC BOOLEAN
BarCfg (BAR_TX *T, UINT32 Offset, UINT32 *Value)
{
  if (!BarView(T,1) || !CfgMatches()) return BarFail(T,SecBarGuard,CFG_BASE+Offset);
  return N976nWifiCfgRead32(Offset,Value) || BarFail(T,SecBarLoadFailed,CFG_BASE+Offset);
}

STATIC BOOLEAN
BarExpect (BAR_TX *T, UINT32 Offset, UINT32 Mask, UINT32 Expected)
{
  UINT32 V;
  return BarCfg(T,Offset,&V) &&
         ((V & Mask)==Expected || BarFail(T,SecBarGuard,CFG_BASE+Offset));
}

STATIC BOOLEAN
BarDevice (BAR_TX *T)
{
  return BarExpect(T,0,MAX_UINT32,0x447514e4) &&
         BarExpect(T,8,MAX_UINT32,0x02800005) &&
         BarExpect(T,0x2c,MAX_UINT32,0x437514e4) &&
         BarExpect(T,0xc,0x00ff0000,0);
}

STATIC BOOLEAN
BarCommands (BAR_TX *T, UINT16 Rc)
{
  return BarDevice(T) && BarExpect(T,4,MAX_UINT32,T->Out->Command) &&
         (MmioRead16(DBI+4)==Rc || BarFail(T,SecBarGuard,DBI+4));
}

STATIC BOOLEAN
BarPairValues (BAR_TX *T, BOOLEAN Assigned)
{
  for (UINT32 I=0; I<4; ++I) {
    UINT32 Expected=mUnassigned[I] | ((I==0 && Assigned) ? BAR0_BASE : 0);
    if (!BarExpect(T,0x10+I*4,MAX_UINT32,Expected)) return FALSE;
  }
  return TRUE;
}

STATIC BOOLEAN
BarWrite (BAR_TX *T, UINT32 I, UINT32 V)
{
  if (!BarCommands(T,0)) return FALSE;
  T->BarDirty |= 1U<<I; // A failing store may have reached the endpoint.
  return N976nWifiCfgWriteBar32(0x10+4*I,V) || BarFail(T,SecBarStoreFailed,CFG_BASE+0x10+4*I);
}

// The hardware transforms an all-ones write into a size mask. Never
// compensate a foreign address. A contiguous 64-bit size has either zero
// address bits or contiguous high ones in its low dword.
STATIC BOOLEAN
BarMayRestore (BAR_TX *T, UINT32 I, UINT32 V)
{
  if (V==mUnassigned[I]) return TRUE;
  if (T->BarAssigned) return I==0 && V==(BAR0_BASE|4);
  if (T->Out->Bar.Valid & (1U<<I)) {
    if (V!=T->Out->Bar.Mask[I]) return FALSE;
  }
  if (I&1) return ((~V) & ((~V)+1U))==0;
  if ((V&15U)!=4U) return FALSE;
  UINT32 Inverse=~(V & ~15U);
  return (Inverse & (Inverse+1U))==0;
}

STATIC BOOLEAN
BarRestorePairs (BAR_TX *T)
{
  WifiDiag (0x19, 0, CFG_BASE+0x10);
  if (!BarCommands(T,0)) return FALSE;
  // Inspect the whole group, including untouched registers, before any write.
  for (UINT32 I=0; I<4; ++I) {
    UINT32 V;
    if (!BarCfg(T,0x10+4*I,&V)) return FALSE;
    if (T->BarDirty & (1U<<I)) {
      if (!BarMayRestore(T,I,V)) return BarFail(T,SecBarGuard,CFG_BASE+0x10+4*I);
    } else if (V!=mUnassigned[I]) return BarFail(T,SecBarGuard,CFG_BASE+0x10+4*I);
  }
  for (UINT32 J=4; J>0; --J) {
    UINT32 I=J-1;
    if (!(T->BarDirty & (1U<<I))) continue;
    UINT32 V;
    if (!BarCommands(T,0) || !BarCfg(T,0x10+4*I,&V) || !BarMayRestore(T,I,V)) return FALSE;
    if (V!=mUnassigned[I] && !BarWrite(T,I,mUnassigned[I])) return FALSE;
    if (!BarExpect(T,0x10+4*I,MAX_UINT32,mUnassigned[I])) return FALSE;
    T->BarDirty &= ~(1U<<I);
  }
  T->BarAssigned=FALSE;
  return BarPairValues(T,FALSE);
}

STATIC BOOLEAN
BarSizePair (BAR_TX *T, UINT32 Pair)
{
  WifiDiag ((UINT8)(0x11 + Pair), 0, CFG_BASE+0x10+8*Pair);
  UINT32 I=2*Pair;
  WIFI_SECBAR_SAMPLE *S=&T->Out->Bar;
  if (!BarCommands(T,0) || !BarPairValues(T,FALSE) ||
      !BarWrite(T,I,MAX_UINT32) || !BarWrite(T,I+1,MAX_UINT32)) return FALSE;
  for (UINT32 J=I; J<I+2; ++J) {
    if (!BarCommands(T,0) || !BarCfg(T,0x10+4*J,&S->Mask[J])) return FALSE;
    S->Valid |= 1U<<J;
  }
  // A failed config read can also present as an all-ones data word. Require
  // the other dword's attributes and a fresh successful identity & command.
  if (!BarCommands(T,0)) return FALSE;
  UINT32 Size=WifiSecBarSize(S->Mask[I],S->Mask[I+1]);
  if (!Size) return BarFail(T,SecBarBadMask,CFG_BASE+0x10+4*I);
  S->Size[Pair]=Size; S->Valid |= 1U<<(Pair+4);
  if (!BarRestorePairs(T)) {
    T->Out->Cleanup |= 32;  // An uncertain restoration is never retried for admission.
    return FALSE;
  }
  return TRUE;
}

STATIC BOOLEAN
BarRouteReadback (BAR_TX *T, CONST UINT32 *Words)
{
  if (!BarView(T,0)) return FALSE;
  for (UINTN I=0; I<COUNT(mAtuOff); ++I)
    if (MmioRead32(DBI+mAtuOff[I])!=Words[I]) return BarFail(T,SecBarGuard,DBI+mAtuOff[I]);
  return TRUE;
}

STATIC BOOLEAN
BarOpenRoute (BAR_TX *T)
{
  WifiDiag (0x14, 0, DBI+0x900);
  if (!BarView(T,0)) return FALSE;
  for (UINTN I=0; I<COUNT(mAtuOff); ++I) {
    T->SavedRoute[I]=MmioRead32(DBI+mAtuOff[I]);
    if (T->SavedRoute[I]==INVALID_MMIO) return BarFail(T,SecBarGuard,DBI+mAtuOff[I]);
  }
  if (T->SavedRoute[6]!=0) return BarFail(T,SecBarGuard,DBI+0x908);
  if (MmioRead32(DBI+0x20)!=T->SavedBridge) return BarFail(T,SecBarGuard,DBI+0x20);
  T->SavedLocal=TRUE;
  for (UINTN I=0; I<COUNT(mAtuOff); ++I) {
    UINT32 Address=DBI+mAtuOff[I];
    if (!BarView(T,0) || MmioRead32(Address)!=T->SavedRoute[I])
      return BarFail(T,SecBarGuard,Address);
    T->RouteTouched |= 1U<<I;
    MmioWrite32(Address,mMemRoute[I]);
    if (MmioRead32(Address)!=mMemRoute[I]) return BarFail(T,SecBarGuard,Address);
  }
  if (!BarRouteReadback(T,mMemRoute) || !BarCommands(T,0)) return FALSE;
  if (MmioRead32(DBI+0x20)!=T->SavedBridge) return BarFail(T,SecBarGuard,DBI+0x20);
  T->BridgeTouched=TRUE;
  MmioWrite32(DBI+0x20,BAR_WINDOW);
  return MmioRead32(DBI+0x20)==BAR_WINDOW || BarFail(T,SecBarGuard,DBI+0x20);
}

STATIC BOOLEAN
BarRestoreRoute (BAR_TX *T)
{
  WifiDiag (0x1A, 0, DBI+0x900);
  if (!T->SavedLocal) return BarView(T,1) && CfgMatches();
  if (!BarView(T,0)) return FALSE;
  for (UINTN I=0; I<COUNT(mAtuOff); ++I) {
    UINT32 Now=MmioRead32(DBI+mAtuOff[I]);
    if (Now!=T->SavedRoute[I] && (!(T->RouteTouched & (1U<<I)) || Now!=mMemRoute[I]))
      return FALSE;
  }
  UINT32 Bridge=MmioRead32(DBI+0x20);
  if (Bridge!=T->SavedBridge && (!T->BridgeTouched || Bridge!=BAR_WINDOW)) return FALSE;
  if (Bridge!=T->SavedBridge) {
    MmioWrite32(DBI+0x20,T->SavedBridge);
    if (MmioRead32(DBI+0x20)!=T->SavedBridge) return FALSE;
  }
  // Disable the owned viewport before changing its geometry.
  for (UINTN J=COUNT(mAtuOff); J>0; --J) {
    UINTN I=J-1;
    if (!(T->RouteTouched & (1U<<I))) continue;
    UINT32 Address=DBI+mAtuOff[I];
    if (!BarView(T,0)) return FALSE;
    UINT32 Now=MmioRead32(Address);
    if (Now==T->SavedRoute[I]) continue;
    if (Now!=mMemRoute[I]) return FALSE;
    MmioWrite32(Address,T->SavedRoute[I]);
    if (MmioRead32(Address)!=T->SavedRoute[I]) return FALSE;
  }
  return BarRouteReadback(T,T->SavedRoute) && MmioRead32(DBI+0x20)==T->SavedBridge &&
         BarView(T,1) && CfgMatches();
}

STATIC BOOLEAN
BarOpenDecode (BAR_TX *T)
{
  WifiDiag (0x15, 0, DBI+4);
  if (!BarCommands(T,0) || !BarPairValues(T,TRUE) || !BarRouteReadback(T,mMemRoute) ||
      !BarCommands(T,0)) return FALSE;
  if (MmioRead32(DBI+0x20)!=BAR_WINDOW) return BarFail(T,SecBarGuard,DBI+0x20);
  // The function's I/O, memory and bus-master enables stay clear, including
  // during the deliberate non-decoding read. Only the root opens forwarding.
  T->RcDecode=TRUE;
  MmioWrite16(DBI+4,2);
  return MmioRead16(DBI+4)==2 || BarFail(T,SecBarGuard,DBI+4);
}

STATIC BOOLEAN
BarCloseDecode (BAR_TX *T)
{
  WifiDiag (0x18, 0, DBI+4);
  if (T->RcDecode) {
    if (!BarLocal(T)) return FALSE;
    UINT16 Rc=MmioRead16(DBI+4);
    if (Rc!=0 && Rc!=2) return FALSE;
    if (Rc==2) MmioWrite16(DBI+4,0);
    if (MmioRead16(DBI+4)!=0) return FALSE;
    T->RcDecode=FALSE;
  }
  return TRUE;
}

STATIC BOOLEAN
BarMemoryReady (BAR_TX *T)
{
  return BarCommands(T,2) && BarPairValues(T,TRUE) &&
         BarExpect(T,0x20,MAX_UINT32,0) && BarExpect(T,0x24,MAX_UINT32,0) &&
         BarExpect(T,0x30,MAX_UINT32,0) && BarCommands(T,2) &&
         BarRouteReadback(T,mMemRoute) &&
         (MmioRead16(DBI+4)==2 || BarFail(T,SecBarGuard,DBI+4)) &&
         (MmioRead32(DBI+0x20)==BAR_WINDOW || BarFail(T,SecBarGuard,DBI+0x20));
}

// Snapshot the local root status. The before snapshot is taken after the final
// checked endpoint command/config access and with the MEM viewport selected.
// Read-only status capture; neither clear W1C bits nor enable error reporting.
STATIC BOOLEAN
BarStatus (BAR_TX *T, UINT32 Aer, BOOLEAN After)
{
  WIFI_SECBAR_SAMPLE *S=&T->Out->Bar;
  UINT32 Rc=MmioRead32(DBI+4), Dev=MmioRead32(DBI+0x78);
  UINT32 Ues=0, Ces=0, Root=0;
  if ((Rc & 0xffffU)!=2) return BarFail(T,SecBarGuard,DBI+4);
  if (Dev==INVALID_MMIO) return BarFail(T,SecBarGuard,DBI+0x78);
  if (Aer) {
    Ues=MmioRead32(DBI+Aer+4); Ces=MmioRead32(DBI+Aer+0x10); Root=MmioRead32(DBI+Aer+0x30);
    if (Ues==INVALID_MMIO || Ces==INVALID_MMIO || Root==INVALID_MMIO)
      return BarFail(T,SecBarGuard,DBI+Aer);
  }
  if (After) {
    UINT32 Link=MmioRead32(DBI+0x80);
    if (Link==INVALID_MMIO) return BarFail(T,SecBarGuard,DBI+0x80);
    S->RootStatusAfter=Rc; S->LinkStatusAfter=Link; S->PcieDeviceCtlStatusAfter=Dev;
    S->AerUncorrectableAfter=Ues; S->AerCorrectableAfter=Ces; S->AerRootAfter=Root;
    S->Valid|=1U<<10;
  } else {
    if (Rc & 0xf9000000U) return BarFail(T,SecBarGuard,DBI+4);
    if (Dev & 0xf000fU) return BarFail(T,SecBarGuard,DBI+0x78);
    if (Ues) return BarFail(T,SecBarGuard,DBI+Aer+4);
    if (Ces) return BarFail(T,SecBarGuard,DBI+Aer+0x10);
    if (Root & 0x7f) return BarFail(T,SecBarGuard,DBI+Aer+0x30);
    S->RootCommandStatus=Rc;
    S->EpCommandStatus=T->Out->Command; // BarMemoryReady checked exact current DWORD.
    S->PcieDeviceCtlStatusBefore=Dev; S->AerOffset=Aer;
    S->AerUncorrectableBefore=Ues; S->AerCorrectableBefore=Ces; S->AerRootBefore=Root;
    S->Valid|=1U<<9;
  }
  return TRUE;
}

STATIC BOOLEAN
BarMeasure (BAR_TX *T)
{
  WifiDiag (0x10, 0, DBI + 4);
  WIFI_SECBAR_SAMPLE *S=&T->Out->Bar;
  UINT32 Policy, Aer;
  if (!BarCommands(T,0) || !BarPairValues(T,FALSE)) return FALSE;
  T->SavedEndpoint=TRUE;
  if (MmioRead32(BAR_CORE_VERSION)!=0) return BarFail(T,SecBarGuard,BAR_CORE_VERSION);
  if (!N976nWifiPolicyRead32(&Policy)) return BarFail(T,SecBarLoadFailed,BAR_ERR_RESPONSE);
  if (Policy!=0) return BarFail(T,SecBarGuard,BAR_ERR_RESPONSE);
  if (!BarNoPendingErrors(T->Out,&Aer)) return FALSE;
  if (!BarSizePair(T,0) || !BarSizePair(T,1)) return FALSE;
  if (!BarNoPendingErrors(T->Out,&Aer)) return FALSE;  // all-ones high masks alone do not prove a healthy completion.
  if (S->Size[0]!=0x10000 || S->Size[1]!=0x400000)
    return BarFail(T,SecBarSizeOnly,CFG_BASE+(S->Size[0]!=0x10000 ? 0x10 : 0x18));
  // Both BARs were restored. The other Type 0 BAR slots and expansion ROM
  // must match the single-function BCM4375 seen on this N976N before MSE.
  if (!BarCommands(T,0) || !BarExpect(T,0x20,MAX_UINT32,0) ||
      !BarExpect(T,0x24,MAX_UINT32,0) || !BarExpect(T,0x30,MAX_UINT32,0)) return FALSE;
  // A non-reset open bridge window can represent somebody else's range,
  // even with RC MSE temporarily off. Leave such a window untouched.
  UINT32 Bridge=MmioRead32(DBI+0x20);
  if (Bridge==INVALID_MMIO || (Bridge!=0 && (Bridge & 0xfff0)<=((Bridge>>16) & 0xfff0)))
    return BarFail(T,SecBarSizeOnly,DBI+0x20);
  T->SavedBridge=Bridge;
  T->BarAssigned=TRUE;
  WifiDiag (0x13, 0, BAR0_BASE);
  if (!BarWrite(T,0,BAR0_BASE|4) || !BarPairValues(T,TRUE)) return FALSE;
  S->Valid |= 1U<<6;
  if (!BarOpenRoute(T) || !BarOpenDecode(T)) return FALSE;
  if (!BarMemoryReady(T) || !BarNoPendingErrors(T->Out,&Aer)) return FALSE;
  if (!BarStatus(T,Aer,FALSE)) return FALSE;
  WifiDiag (0x16, 0, BAR_MEM_PAGE);
  S->ProbeResult=N976nWifiBarRead32(S);
  WifiDiag (0x17, (UINT16)S->ProbeResult, S->Value);
  if (!S->ProbeResult) return BarFail(T,SecBarProbeRefused,BAR_MEM_PAGE);
  S->Valid |= 1U<<7;
  // Capture locally before any more configuration requests can affect the
  // sticky root status. A returned word or a precise SEA does not identify
  // the PCIe completion status or guarantee recovery from other failures.
  if (!BarStatus(T,Aer,TRUE) || !BarMemoryReady(T)) return FALSE;
  return TRUE;
}

STATIC VOID
WifiSecBarTransaction (CONST OWNER *Owner, N976N_WIFI_LINK_RESULT *Out)
{
  BAR_TX T={0};
  T.Owner=Owner; T.Out=Out; T.View=1;
  Out->Stop=WIFI_SECBAR_STOP;
  Out->Bar.Outcome=SecBarGuard;
  Out->Detail=CFG_BASE;
  if (BarMeasure(&T)) { Out->Bar.Outcome=SecBarComplete; Out->Detail=0; }
  UINT32 Outcome=Out->Bar.Outcome, Detail=Out->Detail;
  if (Out->Cleanup) return;
  if (T.SavedEndpoint) {
    if (BarCloseDecode(&T) && BarRestorePairs(&T) && BarRestoreRoute(&T) && BarCommands(&T,0))
      Out->Bar.Valid|=RESTORE_VERIFIED;
    else
      Out->Cleanup|=32;
  } else if (!CfgMatches()) {
    Out->Cleanup|=32;
  }
  // Keep the operation's first failure independently of cleanup reads. Any
  // uncertain cleanup is terminal in WifiObserve and cannot publish this HOB.
  Out->Bar.Outcome=Outcome; Out->Detail=Detail;
}
