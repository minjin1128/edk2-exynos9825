/* SPDX-License-Identifier: MIT
 * Current-boot interrupt route admission. The DT parser and v2 lease bind these
 * MMIO ranges; the caller must hold that lease before any register access.
 * Only the masked pin0 selectors may be prepared. No acknowledgment or
 * distributor state change is permitted.
 */
#ifndef N976N_TOUCH_IRQ_ROUTE_H
#define N976N_TOUCH_IRQ_ROUTE_H

enum {
  TouchIrqNoLease = 1U, TouchIrqPin = 2U, TouchIrqChildMask = 4U,
  TouchIrqDistributor = 8U, TouchIrqGpioParent = 16U, TouchIrqBusParent = 32U,
  TouchIrqBusNotQuiet = 64U, TouchIrqPreparation = 128U, TouchIrqRestoreFailed = 256U
};

typedef UINT32 (EFIAPI *TOUCH_IRQ_READ32)(UINTN Address);

STATIC BOOLEAN
N976nTouchParentReady (TOUCH_IRQ_READ32 Read, UINT32 Id, UINT32 Typer, UINT32 CpuMask)
{
  CONST UINTN Gic = 0x10101000U;
  UINT32 Bit = 1U << (Id % 32);
  UINTN Word = (Id / 32) * 4;
  UINT32 Config = Read(Gic + 0xC00 + (Id / 16) * 4);
  UINT32 Shift = (Id % 4) * 8;
  UINT32 Targets = (Read(Gic + 0x800 + (Id & ~3U)) >> Shift) & 0xFF;
  UINT32 Priority = (Read(Gic + 0x400 + (Id & ~3U)) >> Shift) & 0xFF;

  /* DT interrupt flags are zero. Check the live GICv2 trigger setting.
   * A nonzero priority is a positive NS-access witness on a TZ GIC
   * (Group 0 reads RAZ). A zero priority is ambiguous, so withhold both.
   * GICD_ITARGETSR0 supplies the boot CPU's interface bit. The HAL owns
   * routing after it acquires the published GSIs. */
  return !(Config & (2U << ((Id % 16) * 2))) &&
         (Targets & CpuMask) != 0 &&
         (!(Typer & (1U << 10)) || Priority != 0) &&
         !(Read(Gic + 0x100 + Word) & Bit) &&
         !(Read(Gic + 0x200 + Word) & Bit) &&
         !(Read(Gic + 0x300 + Word) & Bit);
}

STATIC UINT32
N976nTouchIrqReasons (TOUCH_IRQ_READ32 Read)
{
  CONST UINTN Gic = 0x10101000U;
  UINT32 Reasons = 0;
  UINT32 Pin = Read(0x15850020U), Mode = Read(0x15850704U);
  UINT32 Pull = Read(0x15850028U), Mask = Read(0x15850904U);
  if (Pin == 0xFFFFFFFFU || (Pin & 15U) != 15U || (Mode & 15U) != 0 || (Pull & 15U) != 0)
    Reasons |= TouchIrqPin;
  if (Mask == 0xFFFFFFFFU || (Mask & 1U) == 0)
    Reasons |= TouchIrqChildMask;

  UINT32 Typer = Read(Gic + 4), CpuMask = Read(Gic + 0x800) & 0xFF;
  UINT32 CpuCount = 1U + ((Typer >> 5) & 7U);
  if (Typer == 0xFFFFFFFFU || ((Typer & 31U) + 1U) * 32U <= 420U ||
      !CpuMask || (CpuMask & (CpuMask - 1U)) || CpuMask >= (1U << CpuCount))
    Reasons |= TouchIrqDistributor;
  else {
    if (!N976nTouchParentReady(Read, 45, Typer, CpuMask)) Reasons |= TouchIrqGpioParent;
    if (!N976nTouchParentReady(Read, 420, Typer, CpuMask)) Reasons |= TouchIrqBusParent;
  }
  if (Read(0x104B0020U) != 0 || Read(0x104B0024U) != 0)
    Reasons |= TouchIrqBusNotQuiet;
  return Reasons;
}
/* SEC's current-boot touch ownership is validated again by the caller.
 * Only the pin0 mux, pull and trigger nibbles are configurable, while both parents
 * and EINT8 are masked and idle. Never clear the sensor pending latch.
 * With input/IRQ muxes only, the firmware never drives the sensor pin. */
typedef UINT32 (EFIAPI *TOUCH_IRQ_WRITE32)(UINTN Address, UINT32 Value);

STATIC BOOLEAN
N976nTouchPinWrite (TOUCH_IRQ_READ32 Read, TOUCH_IRQ_WRITE32 Write,
                    UINTN Address, UINT32 Expected, UINT32 Want)
{
  UINT32 Before, After;
  if ((N976nTouchIrqReasons(Read) & ~TouchIrqPin) != 0 ||
      (Read(0x15850A04U) & 1U) != 0) return FALSE;
  Before = Read(Address);
  if (Before == 0xFFFFFFFFU || (Before & 15U) != Expected) return FALSE;
  Write(Address, (Before & ~15U) | Want);
  After = Read(Address);
  return After == ((Before & ~15U) | Want);
}

STATIC BOOLEAN
N976nTouchPinRestore (TOUCH_IRQ_READ32 Read, TOUCH_IRQ_WRITE32 Write,
                      UINTN Address, UINT32 New, UINT32 Old)
{
  if (Old == New) return TRUE;
  UINT32 Current = Read(Address);
  if (Current == 0xFFFFFFFFU) return FALSE;
  if ((Current & 15U) == Old) return TRUE;
  return N976nTouchPinWrite(Read, Write, Address, New, Old);
}

STATIC UINT32
N976nTouchIrqPrepare (TOUCH_IRQ_READ32 Read, TOUCH_IRQ_WRITE32 Write,
                      UINT32 OriginalMux, UINT32 OriginalPull)
{
  CONST UINTN Gpa = 0x15850020U, Eint = 0x15850704U, Pud = 0x15850028U;
  UINT32 Reasons = N976nTouchIrqReasons(Read);
  if (Reasons == 0 && (OriginalMux != 15U || OriginalPull != 0)) return TouchIrqPreparation;
  if (Reasons != TouchIrqPin) return Reasons;
  UINT32 OldGpa = Read(Gpa), OldEint = Read(Eint), OldPud = Read(Pud);
  if (OldGpa == 0xFFFFFFFFU || OldEint == 0xFFFFFFFFU || OldPud == 0xFFFFFFFFU) return TouchIrqPin;
  UINT32 Pin = OldGpa & 15U, Mode = OldEint & 15U, Pull = OldPud & 15U;
  if ((Pin != 0 && Pin != 15U) || Pin != OriginalMux || Mode > 4U ||
      Pull != OriginalPull || (Pull != 0 && Pull != 1U && Pull != 3U))
    return TouchIrqPin;
  if (Read(0x15850A04U) & 1U) return TouchIrqPreparation;

  BOOLEAN ModeTried = Mode != 0, PullTried = FALSE, PinTried = FALSE;
  if (ModeTried && !N976nTouchPinWrite(Read, Write, Eint, Mode, 0)) goto Restore;
  PullTried = Pull != 0;
  if (PullTried && !N976nTouchPinWrite(Read, Write, Pud, Pull, 0)) goto Restore;
  PinTried = Pin != 15U;
  if (PinTried && !N976nTouchPinWrite(Read, Write, Gpa, Pin, 15U)) goto Restore;
  Reasons = N976nTouchIrqReasons(Read);
  if (Reasons == 0) return 0;
Restore:
  if ((PinTried && !N976nTouchPinRestore(Read, Write, Gpa, 15U, Pin)) ||
      (PullTried && !N976nTouchPinRestore(Read, Write, Pud, 0, Pull)) ||
      (ModeTried && !N976nTouchPinRestore(Read, Write, Eint, 0, Mode)))
    return TouchIrqRestoreFailed;
  if (Read(Gpa) != OldGpa || Read(Eint) != OldEint || Read(Pud) != OldPud) return TouchIrqRestoreFailed;
  return Reasons | TouchIrqPreparation;
}
#endif
