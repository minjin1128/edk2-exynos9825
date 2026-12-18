/* SPDX-License-Identifier: GPL-2.0-only
 * N976N terminal PCIe0 diagnostic. PHY register sequence adapted from
 * Samsung Electronics, SM-N976N KOR 12, drivers/pci/dwc/pci-exynos9820_cal.c
 * and pcie-exynos-host-v0.c. See LINK.md for the PHOTO2 sequence and source bindings.
 */
#include "WifiLink.h"
#include "WifiRetire.h"
#include "WifiPhy.h"
#include <Library/IoLib.h>

#define ELBI  0x13ed0000u
#define PCS   0x13ee0000u
#define PHY   0x13ef0000u
#define DBI   0x13f00000u
#define CMU   0x13c00000u
#define PMU   0x1586071cu
#define SYS   0x13c11044u
#define SYS_LANE (SYS + 0x0c)
#define MUX_FIELDS 0xfeu
#define MUX_EXPECTED 0x0cu
// N976N reads bit 3 low on a working link. Exclude it only from this immediate readback.
#define MUX_READBACK_MASK (MUX_FIELDS & ~(1u << 3))
#define LANE0 (1u << 12)
#define SYS_OWNED (MUX_FIELDS | LANE0)
#define INVALID_MMIO 0xffffffffu
#define PERST 0x13c40020u
#define WLAN  0x10430080u
#define CFG_BASE  0x14ffe000u
#define CFG_LIMIT 0x14ffefffu
#define CFG_TARGET 0x01000000u
#define ENABLE 0x80000000u
#define COUNT(A) (sizeof (A) / sizeof ((A)[0]))

typedef struct { UINT32 Address, Mask, Value; } FIELD;
typedef struct {
  FIELD Fields[32];
  UINT32 Used;
  UINT32 Viewport;
  UINT32 Atu[7];
  BOOLEAN Selected;
  BOOLEAN AtuOwned;
  BOOLEAN Controller;
  BOOLEAN Rail;
  BOOLEAN Pins;
  BOOLEAN SysContested;
} OWNER;

STATIC UINT32
Replace (UINT32 Address, UINT32 Mask, UINT32 Value)
{
  UINT32 Old = MmioRead32 (Address);
  MmioWrite32 (Address, (Old & ~Mask) | (Value & Mask));
  return MmioRead32 (Address);
}

// Journal the observed original fields before the first write. A refused write
// may change a subset of the requested bits and must also be rolled back.
STATIC BOOLEAN
Remember (OWNER *Owner, UINT32 Address, UINT32 Mask, UINT32 Original)
{
  FIELD *Field;
  if (Original == INVALID_MMIO || Owner->Used >= COUNT (Owner->Fields)) return FALSE;
  Field = &Owner->Fields[Owner->Used++];
  Field->Address = Address;
  Field->Mask = Mask;
  Field->Value = Original & Mask;
  return TRUE;
}

STATIC BOOLEAN
Acquire (OWNER *Owner, UINT32 Address, UINT32 Mask, UINT32 Value,
         N976N_WIFI_LINK_RESULT *Out)
{
  UINT32 Old = MmioRead32 (Address);
  UINT32 Actual;
  if (Remember (Owner, Address, Mask, Old)) {
    MmioWrite32 (Address, (Old & ~Mask) | (Value & Mask));
    Actual = MmioRead32 (Address);
    if (Actual != INVALID_MMIO && (Actual & Mask) == (Value & Mask)) return TRUE;
  }
  Out->Detail = Address;
  return FALSE;
}

STATIC VOID
Stage (N976N_WIFI_LINK_RESULT *Out, VOID (*Progress)(UINT32), UINT32 Id)
{
  Out->Stage = Id;
  Progress (Id);
}

STATIC BOOLEAN
PinsAvailable (N976N_WIFI_LINK_RESULT *Out)
{
  UINT32 W = MmioRead32 (WLAN);
  UINT32 P = MmioRead32 (PERST);
  UINT32 ClkReq = P & 15u;
  // A powered socket, released PERST#, or another peripheral mux is inherited.
  if (((W >> 20) & 15u) > 1u || (MmioRead32 (WLAN + 4) & 32u)) {
    Out->Detail = WLAN;
    return FALSE;
  }
  if (((P >> 8) & 15u) > 1u || (MmioRead32 (PERST + 4) & 4u) ||
      (ClkReq != 0 && ClkReq != 2)) {
    Out->Detail = PERST;
    return FALSE;
  }
  return TRUE;
}

STATIC BOOLEAN
SetupPins (OWNER *Owner, N976N_WIFI_LINK_RESULT *Out)
{
  // Drive both latches low BEFORE selecting output. CLKREQ and PERST have
  // different owners from neighboring FSYS1 UFS pins.
  return Acquire (Owner, PERST + 4, 4, 0, Out) &&
         Acquire (Owner, WLAN + 4, 32, 0, Out) &&
         Acquire (Owner, PERST + 8, 15, 3, Out) &&
         Acquire (Owner, PERST + 12, 0xf0f, 0x303, Out) &&
         Acquire (Owner, WLAN + 8, 0xf00000, 0, Out) &&
         Acquire (Owner, WLAN + 12, 0xf00000, 0x300000, Out) &&
         Acquire (Owner, PERST, 0xf0f, 0x102, Out) &&
         Acquire (Owner, WLAN, 0xf00000, 0x100000, Out);
}

STATIC BOOLEAN
ClockOn (OWNER *Owner, N976N_WIFI_LINK_RESULT *Out)
{
  STATIC CONST UINT16 Gates[] = {0x2000,0x2030,0x2034,0x2038,0x203c,0x2040,0x2044};
  STATIC CONST UINT16 Qch[] = {0x3034,0x3038,0x303c,0x3040,0x3044};
  UINTN I;
  for (I=0; I<COUNT (Gates); I++) {
    if (!Acquire (Owner, CMU + Gates[I], 3u << 20, 3u << 20, Out)) return FALSE;
  }
  for (I=0; I<COUNT (Qch); I++) {
    if (!Acquire (Owner, CMU + Qch[I], 3, 3, Out)) return FALSE;
  }
  return Acquire (Owner, PMU, 1, 1, Out);
}

STATIC VOID
Pulse (UINT32 Address, UINT32 TailUs)
{
  MmioWrite32 (Address, 1);
  N976nWifiDelayUs (10);
  MmioWrite32 (Address, 0);
  N976nWifiDelayUs (10);
  MmioWrite32 (Address, 1);
  N976nWifiDelayUs (TailUs);
}

STATIC BOOLEAN
CheckSource (OWNER *Owner, N976N_WIFI_LINK_RESULT *Out, UINT32 Current, UINT32 Expected, UINT32 StableMask)
{
  if (Current == INVALID_MMIO) return FALSE;
  if (((Current ^ Expected) & StableMask) != 0) {
    // The terminal owner no longer has a stable source word. Do not write
    // these potentially contested fields during either programming or unwind.
    Owner->SysContested = TRUE;
    Out->Stop = WifiSysChanged;
    return FALSE;
  }
  return TRUE;
}

STATIC BOOLEAN
ProgramPhy (OWNER *Owner, VOID (*Progress)(UINT32), N976N_WIFI_LINK_RESULT *Out)
{
  UINTN I;
  UINT32 Source;
  UINT32 Expected;

  // Korean N976N CAL, channel 0: PCS_HIGH_SPEED first, lane mux next,
  // then a fresh read and an independent write setting only lane enable.
  Stage (Out, Progress, WifiSysInitial);
  if (!Acquire (Owner, SYS, 2, 2, Out)) return FALSE;
  Out->Detail = SYS_LANE;
  Out->SysInitial = MmioRead32 (SYS_LANE);
  Out->SysValid |= 1;
  Progress (WifiSysSample);
  if (Out->SysInitial == INVALID_MMIO) return FALSE;

  Stage (Out, Progress, WifiSysMux);
  Source = MmioRead32 (SYS_LANE);
  if (!CheckSource (Owner, Out, Source, Out->SysInitial, SYS_OWNED) ||
      !Remember (Owner, SYS_LANE, MUX_FIELDS, Source)) return FALSE;
  Expected = (Source & ~MUX_FIELDS) | MUX_EXPECTED;
  MmioWrite32 (SYS_LANE, Expected);
  Out->SysAfterMux = MmioRead32 (SYS_LANE);
  Out->SysValid |= 2;
  Progress (WifiSysSample);
  // Check untouched fields first: a simultaneous mismatch in the write's
  // own field must not hide evidence that this word is contested.
  if (!CheckSource (Owner, Out, Out->SysAfterMux, Source, LANE0) ||
      ((Out->SysAfterMux ^ MUX_EXPECTED) & MUX_READBACK_MASK) != 0) return FALSE;

  Stage (Out, Progress, WifiSysLane);
  Source = MmioRead32 (SYS_LANE);
  if (!CheckSource (Owner, Out, Source, Out->SysAfterMux, SYS_OWNED) ||
      !Remember (Owner, SYS_LANE, LANE0, Source)) return FALSE;
  MmioWrite32 (SYS_LANE, Source | LANE0);
  Out->SysAfterLane = MmioRead32 (SYS_LANE);
  Out->SysValid |= 4;
  Progress (WifiSysSample);
  if (!CheckSource (Owner, Out, Out->SysAfterLane, Source, MUX_FIELDS) ||
      (Out->SysAfterLane & LANE0) == 0) return FALSE;

  Out->Detail = 0;
  Stage (Out, Progress, WifiPhy);
  Pulse (ELBI + 0x288, 10);
  for (I=0; I<COUNT (mPhyCommon); I++) MmioWrite32 (PHY + 4*I, mPhyCommon[I]);
  for (I=0; I<COUNT (mPhyLane); I++) MmioWrite32 (PHY + 0xc0 + 4*I, mPhyLane[I]);
  MmioWrite32 (PCS + 0xf8, 0x70);
  MmioWrite32 (PCS + 0x100, 0x87);
  MmioWrite32 (PCS + 0x104, 0x50);
  Replace (PCS + 0x0c, 0x12, 0x10);
  Pulse (ELBI + 0x290, 10);
  Pulse (ELBI + 0x28c, 100);
  Replace (PCS + 0xd0, 0xc0, 0xc0);
  N976nWifiDelayUs (20);
  Replace (PCS + 0xd0, 0xc0, 0x80);
  Replace (PCS + 0xd0, 0xc0, 0);
  return TRUE;
}

STATIC BOOLEAN
ColdController (N976N_WIFI_LINK_RESULT *Out)
{
  STATIC CONST UINT16 IdleRegs[] = {0x2c,0x0c,0x10,0x14,0x34};
  UINTN I;
  for (I=0; I<COUNT (IdleRegs); I++) {
    WifiDiag (0x23, 0, ELBI + IdleRegs[I]);
    UINT32 Raw = MmioRead32 (ELBI + IdleRegs[I]);
    WifiDiag (0x23, 1, Raw);
    if (Raw != 0) {
      Out->Detail = ELBI + IdleRegs[I];
      return FALSE;
    }
  }
  WifiDiag (0x23, 0, ELBI + 0x74);
  Out->Ltssm = MmioRead32 (ELBI + 0x74);
  WifiDiag (0x23, 1, Out->Ltssm);
  if ((Out->Ltssm & 31) != 0) {
    Out->Detail = ELBI + 0x74;
    return FALSE;
  }
  return TRUE;
}

// Inspect the still-unmodified controller before the soft core reset can erase
// evidence of prior ownership. PCS electrical-idle ignore is saved and restored
// by Owner while DBI is being accessed with the link down (Samsung v0).
STATIC BOOLEAN WifiBarWindowsIdle (UINT32 Old, N976N_WIFI_LINK_RESULT *Out);

STATIC BOOLEAN
HoldDbiPcs (OWNER *Owner, N976N_WIFI_LINK_RESULT *Out)
{
  WifiDiag (0x25, 0, PCS + 0xec);
  if (!Acquire (Owner, PCS + 0xec, 8, 8, Out)) return FALSE;
  WifiDiag (0x25, 1, 0);
  return TRUE;
}

STATIC BOOLEAN
InspectDbi (N976N_WIFI_LINK_RESULT *Out, BOOLEAN ShowResult)
{
  UINT32 Old, Selected, Enabled, Command;
  WifiDiag (0x26, 0, DBI + 4);
  Command = MmioRead32 (DBI + 4);
  WifiDiag (0x26, 1, Command);
  if (ShowResult) N976nWifiDelayUs (3000000);
  if ((Command & 7) != 0) {
    Out->Detail = DBI + 4;
    return FALSE;
  }
  WifiDiag (0x27, 0, DBI + 0x900);
  Old = MmioRead32 (DBI + 0x900);
  WifiDiag (0x27, 1, Old);
  if (Old == 0xffffffffu) { Out->Detail = DBI + 0x900; return FALSE; }
  WifiDiag (0x28, 0, DBI + 0x900);
  if (!WifiBarWindowsIdle (Old, Out)) return FALSE;
  WifiDiag (0x28, 1, Old);
  MmioWrite32 (DBI + 0x900, 1);
  WifiDiag (0x29, 0, DBI + 0x900);
  Selected = MmioRead32 (DBI + 0x900);
  WifiDiag (0x29, 1, Selected);
  WifiDiag (0x29, 0, DBI + 0x908);
  Enabled = MmioRead32 (DBI + 0x908);
  WifiDiag (0x29, 1, Enabled);
  MmioWrite32 (DBI + 0x900, Old);
  if (MmioRead32 (DBI + 0x900) != Old) Out->Cleanup |= 1;
  if (Selected != 1 || (Enabled & ENABLE) || Out->Cleanup != 0) {
    Out->Detail = DBI + 0x908;
    return FALSE;
  }
  return TRUE;
}

// SPDX-License-Identifier: GPL-2.0-only
// KOR12 host-v0 rd_own_conf and 9820 channel-0 phy_all_pwrdn_clear.
// WIFI1 has retired the port on this CPU. Only wake that precise state.
// These temporary fields do not enter the retained Windows lease.
typedef struct {
  UINT32 Address;
  UINT32 Mask;
  UINT32 Retired;
  UINT32 Awake;
} DBI_WAKE_FIELD;

STATIC BOOLEAN
EndpointIsolated (N976N_WIFI_LINK_RESULT *Out)
{
  if (MmioRead32 (WLAN + 4) & 32) {
    Out->Detail = WLAN + 4;
    return FALSE;
  }
  if (MmioRead32 (PERST + 4) & 4) {
    Out->Detail = PERST + 4;
    return FALSE;
  }
  return TRUE;
}

STATIC BOOLEAN
SetWakeField (CONST DBI_WAKE_FIELD *F, BOOLEAN Restore, N976N_WIFI_LINK_RESULT *Out)
{
  UINT32 From = Restore ? F->Awake : F->Retired;
  UINT32 To = Restore ? F->Retired : F->Awake;
  UINT32 Raw = MmioRead32 (F->Address);
  if (Raw != INVALID_MMIO) {
    UINT32 Bits = Raw & F->Mask;
    // A refused store may already be back in its original state.
    if (Restore && Bits == To) return TRUE;
    if (Bits == From) {
      if (From == To) return TRUE;
      MmioWrite32 (F->Address, (Raw & ~F->Mask) | To);
      Raw = MmioRead32 (F->Address);
      if (Raw != INVALID_MMIO && (Raw & F->Mask) == To) return TRUE;
      Out->Detail = F->Address;
      return FALSE;
    }
  }
  Out->Detail = F->Address;
  // The original field changed before our store. Do not claim that change
  // or compensate a different owner during a later cleanup.
  Out->Cleanup |= 32;
  return FALSE;
}

STATIC BOOLEAN
SecondDbiAvailable (OWNER *Owner, N976N_WIFI_LINK_RESULT *Out)
{
  DBI_WAKE_FIELD Wake[] = {
    {PCS + 0x100, 0x40, 0x40, 0},
    {PCS + 0x104, 0x80, 0x80, 0},
    {PHY + 0x80, MAX_UINT32, 0xc1, 0xc0},
    {PHY + 0x15c, MAX_UINT32, 0xfe, 0x7e},
    {ELBI + 0x2f0, MAX_UINT32, 0, 0},
    {ELBI + 0x1d0, MAX_UINT32, 0, 1},
  };
  UINTN Used = 0;
  BOOLEAN Checked = FALSE;
  UINT32 Raw;

  if (!EndpointIsolated (Out)) {
    Out->Cleanup |= 32;
    return FALSE;
  }
  // Snapshot before the first preparation write. Samsung writes whole-word
  // 0/4 to L12ERR_CTRL. Refuse other bits instead of replaying unknown fields.
  for (UINTN I = 0; I < COUNT (Wake); ++I) {
    DBI_WAKE_FIELD *F = &Wake[I];
    WifiDiag (0x23, 0x10, F->Address);
    Raw = MmioRead32 (F->Address);
    WifiDiag (0x23, 0x11, Raw);
    if (F->Address == ELBI + 0x2f0 && (Raw == 0 || Raw == 4)) F->Retired = Raw;
    if (Raw == INVALID_MMIO || (Raw & F->Mask) != F->Retired) {
      Out->Detail = F->Address;
      Out->Cleanup |= 32;
      return FALSE;
    }
  }
  while (Used < COUNT (Wake)) {
    CONST DBI_WAKE_FIELD *F = &Wake[Used];
    if (F->Address == ELBI + 0x1d0) {
      if (!HoldDbiPcs (Owner, Out)) goto Unwind;
      if (!ColdController (Out) || !EndpointIsolated (Out)) {
        Out->Cleanup |= 32;
        return FALSE;
      }
      // The observed reset was asserted and verified by WIFI1. Do not
      // assert a fresh reset that could erase evidence of a live owner.
      WifiDiag (0x2B, 0x10, F->Address);
    } else {
      WifiDiag (0x23, 0x12, F->Address);
    }
    ++Used;  // Include a refused or partially accepted store in rollback.
    if (!SetWakeField (F, FALSE, Out)) {
      if (Out->Cleanup) return FALSE;
      goto Unwind;
    }
    if (F->Address == ELBI + 0x1d0) WifiDiag (0x2B, 0x11, F->Awake);
  }

  if (!InspectDbi (Out, TRUE)) {
    // DBI may have exposed an active decoder, BME or a foreign iATU. No
    // reset assertion, clock gating or pin cleanup against an uncertain owner.
    Out->Cleanup |= 32;
    return FALSE;
  }
  Checked = TRUE;

Unwind:
  // Restore only this short local inspection, before normal link training.
  // Ensure the endpoint and LTSSM remain isolated before rolling back.
  if (!ColdController (Out) || !EndpointIsolated (Out)) {
    Out->Cleanup |= 32;
    return FALSE;
  }
  while (Used != 0) {
    if (!SetWakeField (&Wake[--Used], TRUE, Out)) {
      Out->Cleanup |= 32;
      return FALSE;
    }
  }
  return Checked;
}

STATIC BOOLEAN
PrepareRc (N976N_WIFI_LINK_RESULT *Out)
{
  UINT32 Header = MmioRead32 (DBI + 0x0c);
  UINT32 Command = MmioRead32 (DBI + 4);
  UINT32 Cap = MmioRead32 (DBI + 0x70);
  if (((Header >> 16) & 0x7f) != 1 || (Cap & 0xff) != 0x10 ||
      ((Cap >> 20) & 15) != 4 || ((Cap >> 16) & 15) < 2 || (Command & 7) != 0) {
    Out->Detail = (Command & 7) ? DBI + 4 : DBI + 0x70;
    return FALSE;
  }
  Replace (DBI + 0x710, 0x3f0000, 0x10000);
  Replace (DBI + 0x80c, 0x1f00, 0x100);
  Replace (DBI + 0x18, 0xffffff, 0x010100);
  MmioWrite32 (DBI + 0xb40, 0x1a);
  // These 16-bit control words are adjacent to Status/W1C fields.
  MmioWrite16 (DBI + 0x80, (UINT16)(MmioRead32 (DBI + 0x80) & ~3u));
  MmioWrite16 (DBI + 0xa0, (UINT16)((MmioRead32 (DBI + 0xa0) & ~15u) | 1));
  // Default 50 us .. 50 ms PCIe completion timeout, timeout disable = 0.
  MmioWrite16 (DBI + 0x98, (UINT16)(MmioRead32 (DBI + 0x98) & ~31u));
  Replace (DBI + 0x80c, 1u << 17, 1u << 17);
  if ((MmioRead32 (DBI + 0x18) & 0xffffff) != 0x010100 ||
      (MmioRead32 (DBI + 0xa0) & 15) != 1 ||
      (MmioRead32 (DBI + 0x98) & 31) != 0 ||
      (MmioRead32 (DBI + 0x80) & 3) != 0) {
    Out->Detail = DBI;
    return FALSE;
  }
  return TRUE;
}

STATIC BOOLEAN
LinkWithCommand (N976N_WIFI_LINK_RESULT *Out, UINT16 Command)
{
  Out->Ltssm = MmioRead32 (ELBI + 0x74);
  if ((Out->Ltssm & 31) != 0x11) return FALSE;
  Out->LinkStatus = MmioRead32 (DBI + 0x80);
  // Gen1 x1, training clear, data-link-active when its reporting is supported.
  return ((Out->LinkStatus >> 16) & 0xbff) == 0x11 &&
         (!(MmioRead32 (DBI + 0x7c) & (1u << 20)) || (Out->LinkStatus & (1u << 29))) &&
         ((MmioRead32 (DBI + 4) & 7) == Command);
}

STATIC BOOLEAN
LinkValid (N976N_WIFI_LINK_RESULT *Out)
{
  return LinkWithCommand (Out,0);
}

STATIC CONST UINT16 mAtuOff[] = {0x904,0x90c,0x910,0x914,0x918,0x91c,0x908};
STATIC CONST UINT32 mCfg[] = {4,CFG_BASE,0,CFG_LIMIT,CFG_TARGET,0,ENABLE};

STATIC BOOLEAN
CfgMatches (VOID)
{
  UINTN I;
  if (MmioRead32 (DBI + 0x900) != 1) return FALSE;
  for (I=0; I<COUNT (mCfg); I++) {
    if (MmioRead32 (DBI + mAtuOff[I]) != mCfg[I]) return FALSE;
  }
  return TRUE;
}

STATIC BOOLEAN
PrepareCfg (OWNER *Owner, N976N_WIFI_LINK_RESULT *Out)
{
  UINTN I;
  Owner->Viewport = MmioRead32 (DBI + 0x900);
  // A controller reset intervened since DbiAvailable inspected inbound and
  // outbound windows. A newly active window can shadow the fixed MEM page
  // or represent another owner. Inspect again before issuing our first TLP.
  if (Owner->Viewport == INVALID_MMIO || !WifiBarWindowsIdle(Owner->Viewport,Out)) {
    if (Owner->Viewport == INVALID_MMIO) Out->Detail=DBI+0x900;
    Out->Stop=WifiInherited;
    Out->Cleanup|=32;  // No CFG/target writes or blind reset of the live owner.
    return FALSE;
  }
  Owner->Selected = TRUE;
  MmioWrite32 (DBI + 0x900, 1);
  if (MmioRead32 (DBI + 0x900) != 1 || (MmioRead32 (DBI + 0x908) & ENABLE)) {
    Out->Detail = DBI + 0x908;
    return FALSE;
  }
  for (I=0; I<COUNT (mCfg); I++) Owner->Atu[I] = MmioRead32 (DBI + mAtuOff[I]);
  Owner->AtuOwned = TRUE;
  for (I=0; I<COUNT (mCfg); I++) MmioWrite32 (DBI + mAtuOff[I], mCfg[I]);
  for (I=0; I<100; I++) {
    if (CfgMatches ()) return TRUE;
    N976nWifiDelayUs (10);
  }
  Out->Detail = DBI + 0x908;
  return FALSE;
}

#include "WifiBarGate.h"

STATIC VOID
RestoreLast (OWNER *Owner, N976N_WIFI_LINK_RESULT *Out)
{
  FIELD *F = &Owner->Fields[--Owner->Used];
  UINT32 Current, Actual;
  // Do not compensate from a sentinel or a known ownership conflict.
  if (Owner->SysContested && F->Address == SYS_LANE) {
    Out->Cleanup |= 16;
    return;
  }
  Current = MmioRead32 (F->Address);
  if (Current == INVALID_MMIO) {
    Out->Cleanup |= 16;
    return;
  }
  MmioWrite32 (F->Address, (Current & ~F->Mask) | F->Value);
  Actual = MmioRead32 (F->Address);
  if (Actual == INVALID_MMIO || (Actual & F->Mask) != F->Value) Out->Cleanup |= 16;
}

STATIC VOID
RestoreCfg (OWNER *Owner, N976N_WIFI_LINK_RESULT *Out)
{
  UINTN I;
  if (Owner->AtuOwned) {
    if (MmioRead32 (DBI + 0x900) == 1) {
      MmioWrite32 (DBI + 0x908, 0);
      if (MmioRead32 (DBI + 0x908) != 0) Out->Cleanup |= 1;
      else {
        for (I=0; I<COUNT (mCfg); I++) {
          MmioWrite32 (DBI + mAtuOff[I], Owner->Atu[I]);
          if (MmioRead32 (DBI + mAtuOff[I]) != Owner->Atu[I]) Out->Cleanup |= 1;
        }
      }
    } else Out->Cleanup |= 1;
  }
  if (Owner->Selected) {
    MmioWrite32 (DBI + 0x900, Owner->Viewport);
    if (MmioRead32 (DBI + 0x900) != Owner->Viewport) Out->Cleanup |= 1;
  }
  Owner->AtuOwned = FALSE;
  Owner->Selected = FALSE;
}

STATIC VOID
CleanupPort (OWNER *Owner, N976N_WIFI_LINK_RESULT *Out)
{
  RestoreCfg (Owner, Out);
  if (Owner->Controller) {
    MmioWrite32 (ELBI + 0x2c, 0);
    if (MmioRead32 (ELBI + 0x2c) != 0) Out->Cleanup |= 2;
  }
  if (Owner->Pins && (Replace (PERST + 4, 4, 0) & 4)) Out->Cleanup |= 4;
  // Restore SYSREG after isolating the endpoint and before dropping the rail,
  // placing the PHY in standby or asserting the local core reset.
  while (Owner->Used != 0) {
    UINT32 Address = Owner->Fields[Owner->Used - 1].Address;
    if (Address != SYS && Address != SYS_LANE) break;
    RestoreLast (Owner, Out);
  }
  if (Owner->Rail && (Replace (WLAN + 4, 32, 0) & 32)) Out->Cleanup |= 8;
  if (Owner->Controller) {
    MmioWrite32 (PHY + 0x15c, 0xfe);
    MmioWrite32 (PHY + 0x80, 0xc1);
    Replace (PCS + 0x100, 0x40, 0x40);
    Replace (PCS + 0x104, 0x80, 0x80);
    WifiDiag (0x2C, 0, ELBI + 0x1d0);
    MmioWrite32 (ELBI + 0x1d0, 0);
    WifiDiag (0x2C, 1, 0);
    if (MmioRead32 (ELBI + 0x1d0) != 0) Out->Cleanup |= 2;
  }
  while (Owner->Used != 0) RestoreLast (Owner, Out);
  if (Out->Cleanup != 0 && Out->Stop == WifiOk) Out->Stop = WifiCleanupFailed;
}

STATIC BOOLEAN
ExportLease (OWNER *Owner, N976N_WIFI_LINK_RESULT *Out, N976N_WIFI_LEASE *Lease)
{
  N976N_WIFI_LEASE Checked = {0};
  if (Owner->Used != WIFI_FIELDS || Owner->SysContested || !Owner->Controller ||
      !Owner->Rail || !Owner->Pins || Owner->Selected || Owner->AtuOwned ||
      Out->Cleanup || Out->SysValid != 7 || !LinkValid (Out)) return FALSE;
  Checked.Data = (WIFI_RECEIPT){WIFI_LEASE_MAGIC, WIFI_VERSION, 64, WIFI_RETAINED,
    Out->VendorDevice, Out->Command, Out->ClassRevision, Out->Subsystem,
    Out->Ltssm, Out->LinkStatus, Out->SysInitial, Out->SysAfterMux, Out->SysAfterLane, Out->Stage, WIFI_BAR_GATE, Out->Cleanup};
  for (UINTN I = 0; I < WIFI_FIELDS; ++I) {
    FIELD *F = &Owner->Fields[I];
    if (F->Address != mWifiFields[I].Address || F->Mask != mWifiFields[I].Mask) return FALSE;
    UINT32 Live = MmioRead32 (F->Address);
    if (Live == MAX_UINT32) return FALSE;
    Checked.Field[I].Original = F->Value;
    Checked.Field[I].Live = Live & F->Mask;
  }
  WifiSeal (&Checked);
  if (!WifiLeaseValid (&Checked)) return FALSE;
  *Lease = Checked;
  return TRUE;
}

BOOLEAN N976nWifiUnwind (N976N_WIFI_LEASE *Lease)
{
  return WifiRetireRetained (Lease);
}

STATIC BOOLEAN
WifiReacquired (CONST OWNER *Owner, N976N_WIFI_LINK_RESULT *Out)
{
  UINT32 Policy, Aer;
  BAR_TX Tx = {0};
  Tx.Owner=Owner; Tx.Out=Out; Tx.View=1;
  Out->Stop=WifiBarReacquire;
  return !MmioRead32(BAR_CORE_VERSION) && N976nWifiPolicyRead32(&Policy) && !Policy &&
    BarCommands(&Tx,0) && BarPairValues(&Tx,FALSE) && BarNoPendingErrors(Out,&Aer) &&
    Aer==0x100 && BarExpect(&Tx,0x20,MAX_UINT32,0) && BarExpect(&Tx,0x24,MAX_UINT32,0) &&
    BarExpect(&Tx,0x30,MAX_UINT32,0) && CfgMatches();
}

STATIC VOID
WifiPass (UINT32 BoardReasons, VOID (*Progress)(UINT32), N976N_WIFI_LINK_RESULT *Out, N976N_WIFI_LEASE *Lease, BOOLEAN Canary)
{
  OWNER Owner = {0};
  UINTN I;
  UINT32 Again;
  *Out = (N976N_WIFI_LINK_RESULT){0};
  *Lease = (N976N_WIFI_LEASE){0};
  WifiDiagBank (Canary ? 1 : 2);
  Stage (Out, Progress, WifiBoard);
  if (BoardReasons) {
    Out->Stop = WifiWrongBoard;
    Out->Detail = BoardReasons;
    return;
  }
  Stage (Out, Progress, WifiPins);
  if (!PinsAvailable (Out)) {
    Out->Stop = WifiInherited;
    return;
  }
  Out->Stop = WifiReadback;
  if (!SetupPins (&Owner, Out)) goto Done;
  Owner.Pins = TRUE;
  Stage (Out, Progress, WifiClocks);
  if (!ClockOn (&Owner, Out)) goto Done;
  N976nWifiDelayUs (10);
  if (!ColdController (Out)) {
    if (!Canary) Out->Cleanup |= 32;
    Out->Stop = WifiInherited;
    goto Done;
  }
  if (!(Canary ? (HoldDbiPcs (&Owner, Out) && InspectDbi (Out, FALSE))
               : SecondDbiAvailable (&Owner, Out))) {
    Out->Stop = WifiInherited;
    goto Done;
  }
  Stage (Out, Progress, WifiPhy);
  Owner.Rail = TRUE;
  if (!(Replace (WLAN + 4, 32, 32) & 32)) { Out->Detail = WLAN + 4; goto Done; }
  N976nWifiDelayUs (100000);
  Owner.Controller = TRUE;
  Replace (PCS + 0x100, 0x40, 0);
  Replace (PCS + 0x104, 0x80, 0);
  MmioWrite32 (PHY + 0x80, 0xc0);
  MmioWrite32 (PHY + 0x15c, 0x7e);
  Replace (PCS + 0xec, 8, 8);
  WifiDiag (0x2A, 0, ELBI + 0x1d0);
  MmioWrite32 (ELBI + 0x1d0, 0);
  N976nWifiDelayUs (20);
  WifiDiag (0x2A, 1, 0);
  WifiDiag (0x2B, 0, ELBI + 0x1d0);
  MmioWrite32 (ELBI + 0x1d0, 1);
  WifiDiag (0x2B, 1, 1);
  if (!(Replace (PERST + 4, 4, 4) & 4)) { Out->Detail = PERST + 4; goto Done; }
  N976nWifiDelayUs (20000);
  Replace (ELBI + 0xf4, 0x11, 0x11);
  MmioWrite32 (ELBI + 0x1b8, 2);
  Replace (ELBI + 0x2c8, 0xfff, 0);
  if (!ProgramPhy (&Owner, Progress, Out)) goto Done;
  Replace (ELBI + 0x18, 2, 0);
  Stage (Out, Progress, WifiRc);
  if (!PrepareRc (Out)) goto Done;
  Replace (PCS + 0xec, 8, 0);

  Stage (Out, Progress, WifiTrain);
  MmioWrite32 (ELBI + 0x2c, 1);
  for (I=0; I<2000; I++) {
    if (LinkValid (Out)) break;
    N976nWifiDelayUs (100);
  }
  if (I == 2000) { Out->Stop = WifiTimeout; goto Done; }
  // Allow reset-to-configuration readiness even if training was very short.
  N976nWifiDelayUs (100000);
  if (!LinkValid (Out)) { Out->Stop = WifiLostLink; goto Done; }
  Stage (Out, Progress, WifiCfg);
  if (!PrepareCfg (&Owner, Out)) goto Done;
  Stage (Out, Progress, WifiIdentify);
  // Between every downstream TLP re-check the single owned viewport and L0.
  Out->Stop = WifiLostLink;
  if (!LinkValid (Out) || !CfgMatches ()) goto Done;
  if (!N976nWifiCfgRead32 (0, &Out->VendorDevice)) { Out->Stop = WifiCfgFault; goto Done; }
  if (Out->VendorDevice != 0x447514e4u) { Out->Stop = WifiWrongDevice; goto Done; }
  if (!LinkValid (Out) || !CfgMatches ()) goto Done;
  if (!N976nWifiCfgRead32 (4, &Out->Command)) { Out->Stop = WifiCfgFault; goto Done; }
  if ((Out->Command & 7) != 0) { Out->Stop = WifiDmaEnabled; goto Done; }
  if (!LinkValid (Out) || !CfgMatches ()) goto Done;
  if (!N976nWifiCfgRead32 (8, &Out->ClassRevision)) { Out->Stop = WifiCfgFault; goto Done; }
  if ((Out->ClassRevision >> 8) != 0x028000u) { Out->Stop = WifiWrongDevice; goto Done; }
  if (!LinkValid (Out) || !CfgMatches ()) goto Done;
  if (!N976nWifiCfgRead32 (0x2c, &Out->Subsystem)) { Out->Stop = WifiCfgFault; goto Done; }
  if (Out->Subsystem != 0x437514e4u) { Out->Stop = WifiWrongDevice; goto Done; }
  if (!LinkValid (Out) || !CfgMatches ()) goto Done;
  if (!N976nWifiCfgRead32 (0, &Again)) { Out->Stop = WifiCfgFault; goto Done; }
  if (Again != Out->VendorDevice || !LinkValid (Out) || !CfgMatches ()) goto Done;
  if (Canary) {
    WifiSecBarTransaction (&Owner, Out);
    if (!Out->Cleanup && WifiNegativeCanaryPassed (&Out->Bar)) Out->Stop = WifiOk;
    goto Done;
  }

  // The canary's rail, link, routes and core have been retired. Re-establish
  // identity, BAR reset state, error routing and the exact port profile fresh.
  WifiDiag (0x1e, 0, BAR_CORE_VERSION);
  if (!WifiReacquired(&Owner,Out)) goto Done;
  WifiDiag (0x1f, 0, DBI + 0x900);
  RestoreCfg(&Owner,Out);
  // Issuing any downstream request after this point requires a new OS owner.
  WifiDiag (0x20, 0, Owner.Viewport);
  if (Out->Cleanup || MmioRead32(DBI+0x900)!=Owner.Viewport ||
      !WifiBarWindowsIdle(Owner.Viewport,Out) || !ExportLease(&Owner,Out,Lease)) {
    Out->Cleanup|=32;
    return;
  }
  WifiDiag (0x21, 1, Lease->Data.Flags);
  Out->Stop=WifiOk;
  return;

Done:
  Progress (WifiCleanup);
  // On a contested/uncertain route never touch another owner's selector or
  // access an endpoint through an untrusted window. The caller fences boot.
  if (Out->Cleanup & 32U) return;
  WifiDiag (0x1b, (UINT16)((Out->Stop << 8) | Out->Cleanup), Out->Detail);
  CleanupPort (&Owner, Out);
}

VOID
N976nWifiLinkDiag (UINT32 BoardReasons, VOID (*Progress)(UINT32),
                   N976N_WIFI_LINK_RESULT *Out, N976N_WIFI_LEASE *Lease)
{
  WifiDiagBank (1);
  WifiPass(BoardReasons,Progress,Out,Lease,TRUE);
  WifiDiag (0x1c, (UINT16)((Out->Stop << 8) | Out->Cleanup), Out->Detail);
  if (Out->Stop || Out->Cleanup) return;
  WifiDiag (0x1d, 0, 100000);
  N976nWifiDelayUs(100000);
  WifiPass(BoardReasons,Progress,Out,Lease,FALSE);
  WifiDiag (0x1c, (UINT16)((Out->Stop << 8) | Out->Cleanup), Out->Detail);
}
