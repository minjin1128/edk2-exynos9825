/* SPDX-License-Identifier: MIT
 * Read-only diagnostic. Call only while SEC/DXE owns admitted current-boot
 * Device mappings for ALIVE and GICD; never interpret a quiet line as a lease.
 * The includer supplies TouchIrqRoute.h from the IRQ1 firmware to reuse the
 * masked/inactive/level/group/target checks from the physically used route.
 */
#ifndef N976N_BUTTON_ROUTE_H
#define N976N_BUTTON_ROUTE_H

enum {
  ButtonRouteNoBoard = 1U, ButtonRouteNoMapping = 2U, ButtonRoutePin = 4U,
  ButtonRouteMask = 8U, ButtonRoutePending = 16U, ButtonRouteGic = 32U,
  ButtonRoutePower = 64U, ButtonRouteVolumeUp = 128U, ButtonRouteVolumeDown = 256U,
  ButtonRouteHeld = 512U
};

STATIC UINT32
N976nObserveButtonRoute (BOOLEAN Board, BOOLEAN Mapped, TOUCH_IRQ_READ32 Read)
{
  if (!Board || !Mapped || Read == NULL)
    return (Board ? 0U : ButtonRouteNoBoard) | ((Mapped && Read != NULL) ? 0U : ButtonRouteNoMapping);
  CONST UINTN Gpio = 0x15850000U, Gic = 0x10101000U;
  CONST UINT32 Pins[] = {0x18U, 0x10U};
  CONST UINT32 ConOffset[] = {0, 0x40U}, EintOffset[] = {0, 8U};
  UINT32 Reasons = 0;
  for (UINTN I = 0; I < ARRAY_SIZE (Pins); ++I) {
    UINT32 Con = Read (Gpio + ConOffset[I]);
    UINT32 Data = Read (Gpio + ConOffset[I] + 4U);
    UINT32 Trigger = Read (Gpio + 0x700U + EintOffset[I]);
    UINT32 Mask = Read (Gpio + 0x900U + EintOffset[I]);
    UINT32 Pending = Read (Gpio + 0xA00U + EintOffset[I]);
    for (UINT32 Pin = 3; Pin <= 4; ++Pin) {
      if (!(Pins[I] & (1U << Pin))) continue;
      UINT32 Mux = (Con >> (4 * Pin)) & 15U;
      if (Con == MAX_UINT32 || (Mux != 0 && Mux != 15) ||
          ((Trigger >> (4 * Pin)) & 15U) > 4) Reasons |= ButtonRoutePin;
    }
    if (Mask == MAX_UINT32 || (Mask & Pins[I]) != Pins[I]) Reasons |= ButtonRouteMask;
    if (Pending & Pins[I]) Reasons |= ButtonRoutePending;
    if (Data == MAX_UINT32 || (Data & Pins[I]) != Pins[I]) Reasons |= ButtonRouteHeld;
  }
  UINT32 Typer = Read (Gic + 4), CpuMask = Read (Gic + 0x800U) & 0xFF;
  UINT32 CpuCount = 1U + ((Typer >> 5) & 7U);
  if (Typer == MAX_UINT32 || ((Typer & 31U) + 1U) * 32U <= 57U ||
      !CpuMask || (CpuMask & (CpuMask - 1U)) || CpuMask >= (1U << CpuCount))
    return Reasons | ButtonRouteGic;
  if (!N976nTouchParentReady (Read, 57, Typer, CpuMask)) Reasons |= ButtonRoutePower;
  if (!N976nTouchParentReady (Read, 40, Typer, CpuMask)) Reasons |= ButtonRouteVolumeUp;
  if (!N976nTouchParentReady (Read, 41, Typer, CpuMask)) Reasons |= ButtonRouteVolumeDown;
  return Reasons;
}
#endif
