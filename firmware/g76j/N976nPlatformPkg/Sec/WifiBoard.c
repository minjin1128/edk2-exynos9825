/* SPDX-License-Identifier: MIT */
#include "WifiBoard.h"
#include <Library/BaseMemoryLib.h>
#include <Library/FdtLib.h>

#define PCIE  "/pcie0@13ED0000"
#define FSYS1 "/pinctrl@13C40000"
#define PERIC0 "/pinctrl@10430000"
#define ALIVE "/pinctrl@15850000"

STATIC BOOLEAN
Property (CONST VOID *Dt, INT32 Node, CONST CHAR8 *Name, CONST VOID *Expected, UINTN Size)
{
  INT32 Len;
  CONST VOID *Value = FdtGetProp (Dt, Node, Name, &Len);
  return Value != NULL && Len >= 0 && (UINTN)Len == Size &&
         (Size == 0 || CompareMem (Value, Expected, Size) == 0);
}

STATIC BOOLEAN
Enabled (CONST VOID *Dt, INT32 Node)
{
  INT32 Len;
  if (Node < 0) return FALSE;
  CONST CHAR8 *Status = FdtGetProp (Dt, Node, "status", &Len);
  return (Status == NULL && Len == -FDT_ERR_NOTFOUND) ||
         Property (Dt, Node, "status", "okay", 5) || Property (Dt, Node, "status", "ok", 3);
}

STATIC BOOLEAN
Compatible (CONST VOID *Dt, INT32 Node, CONST CHAR8 *Name)
{
  INT32 Len;
  CONST CHAR8 *List = FdtGetProp (Dt, Node, "compatible", &Len);
  return List != NULL && Len > 0 && List[Len - 1] == 0 &&
         FdtStringListContains (List, Len, Name);
}

STATIC BOOLEAN
Cells (CONST VOID *Dt, INT32 Node, CONST CHAR8 *Key, CONST UINT32 *Expected, UINTN Count)
{
  INT32 Len;
  CONST UINT32 *Value = FdtGetProp (Dt, Node, Key, &Len);
  if (Value == NULL || Len != (INT32)(Count * sizeof (UINT32))) return FALSE;
  for (UINTN I = 0; I < Count; I++)
    if (Fdt32ToCpu (Value[I]) != Expected[I]) return FALSE;
  return TRUE;
}

STATIC BOOLEAN
Cell (CONST VOID *Dt, INT32 Node, CONST CHAR8 *Key, UINT32 Expected)
{
  return Cells (Dt, Node, Key, &Expected, 1);
}

STATIC BOOLEAN
Range (CONST VOID *Dt, INT32 Node, UINT32 Base, UINT32 Length)
{
  CONST UINT32 Words[] = {0, Base, Length};
  return Cells (Dt, Node, "reg", Words, ARRAY_SIZE (Words));
}

STATIC UINT32
Handle (CONST VOID *Dt, CONST CHAR8 *Path)
{
  INT32 Node = FdtPathOffset (Dt, Path);
  if (!Enabled (Dt, Node)) return 0;
  UINT32 Value = FdtGetPhandle (Dt, Node);
  if (Value == 0 || Value == MAX_UINT32 || FdtNodeOffsetByPhandle (Dt, Value) != Node) return 0;
  return Value;
}

STATIC BOOLEAN
GpioBank (CONST VOID *Dt, CONST CHAR8 *Bank, UINT32 Base)
{
  INT32 Node = FdtPathOffset (Dt, Bank);
  if (!Enabled (Dt, Node)) return FALSE;
  INT32 Parent = FdtParentOffset (Dt, Node);
  return Enabled (Dt, Parent) && Compatible (Dt, Parent, "samsung,exynos9820-pinctrl") &&
         Range (Dt, Parent, Base, 0x1000) && Cell (Dt, Node, "#gpio-cells", 2) &&
         Property (Dt, Node, "gpio-controller", NULL, 0);
}

STATIC BOOLEAN
PinState (CONST VOID *Dt, CONST CHAR8 *Path, CONST CHAR8 *Pin, UINTN Bytes, UINT32 Function)
{
  INT32 Node = FdtPathOffset (Dt, Path);
  return Enabled (Dt, Node) && Property (Dt, Node, "samsung,pins", Pin, Bytes) &&
         Cell (Dt, Node, "samsung,pin-function", Function);
}

/* Any other enabled root PCI host must have its own channel, register spans and
   CPU-side outbound ranges. No controller or modem register is accessed. */
STATIC BOOLEAN
OtherPortsSeparate (CONST VOID *Dt, INT32 Primary, CONST UINT32 *Reg, UINTN RegCells)
{
  INT32 Node;
  for (Node = FdtFirstSubnode (Dt, 0); Node >= 0; Node = FdtNextSubnode (Dt, Node)) {
    if (Node == Primary || !Enabled (Dt, Node) || !Property (Dt, Node, "device_type", "pci", 4)) continue;
    if (Cell (Dt, Node, "ch-num", 0)) return FALSE;
    INT32 Len;
    CONST UINT32 *Cells32 = FdtGetProp (Dt, Node, "reg", &Len);
    if (Cells32 == NULL || Len <= 0 || Len % 12 != 0) return FALSE;
    for (INT32 I = 0; I < Len / 4; I += 3) {
      UINT64 Base = ((UINT64)Fdt32ToCpu (Cells32[I]) << 32) | Fdt32ToCpu (Cells32[I+1]);
      UINT64 Size = Fdt32ToCpu (Cells32[I+2]);
      if (!Size || Base > MAX_UINT64 - Size) return FALSE;
      for (UINTN J = 0; J < RegCells; J += 3)
        if (Base < (UINT64)Reg[J+1] + Reg[J+2] && (UINT64)Reg[J+1] < Base + Size) return FALSE;
      if (Base < 0x14FF0000U && Base + Size > 0x14000000U) return FALSE;
    }
    if (!Cell (Dt, Node, "#address-cells", 3) || !Cell (Dt, Node, "#size-cells", 2)) return FALSE;
    Cells32 = FdtGetProp (Dt, Node, "ranges", &Len);
    if (Cells32 == NULL || Len <= 0 || Len % 28 != 0) return FALSE;
    for (INT32 I = 0; I < Len / 4; I += 7) {
      UINT64 Base = ((UINT64)Fdt32ToCpu (Cells32[I+3]) << 32) | Fdt32ToCpu (Cells32[I+4]);
      UINT64 Size = ((UINT64)Fdt32ToCpu (Cells32[I+5]) << 32) | Fdt32ToCpu (Cells32[I+6]);
      if (!Size || Base > MAX_UINT64 - Size) return FALSE;
      if (Base < 0x14FF0000U && Base + Size > 0x14000000U) return FALSE;
      for (UINTN J = 0; J < RegCells; J += 3)
        if (Base < (UINT64)Reg[J+1] + Reg[J+2] && (UINT64)Reg[J+1] < Base + Size) return FALSE;
    }
  }
  return Node == -FDT_ERR_NOTFOUND;
}

UINT32
N976nWifi1BoardReasons (CONST VOID *Dt, UINTN Bytes)
{
  STATIC CONST UINT32 Reg[] = {0,0x13ed0000,0x1000, 0,0x13ef0000,0x1000, 0,0x13c11044,0x10,
                               0,0x13f00000,0x1000, 0,0x13ee0000,0x1fc, 0,0x14ffe000,0x2000,
                               0,0x13ec0000,0x1000};
  STATIC CONST CHAR8 Names[] = "elbi\0phy\0sysreg\0dbi\0pcs\0config\0ia";
  STATIC CONST UINT32 Ranges[] = {0x82000000,0,0x14000000,0,0x14000000,0,0xFF0000};
  if (Dt == NULL || ((UINTN)Dt & 7U) || Bytes < sizeof (FDT_HEADER) || Bytes > 0x100000U ||
      FdtCheckHeader (Dt) != 0 || FdtTotalSize (Dt) != Bytes ||
      !Cell (Dt, 0, "#address-cells", 2) || !Cell (Dt, 0, "#size-cells", 1) ||
      !Compatible (Dt, 0, "samsung,armv8") ||
      !(Compatible (Dt, 0, "samsung,exynos9820") || Compatible (Dt, 0, "samsung,exynos9825")))
    return WifiBoardInvalidDt;
  INT32 Port = FdtPathOffset (Dt, PCIE);
  INT32 Wlan = FdtPathOffset (Dt, "/wlan");
  if (!Enabled (Dt, Port) || !Compatible (Dt, Port, "samsung,exynos-pcie") ||
      !Enabled (Dt, Wlan) || !Compatible (Dt, Wlan, "samsung,brcm-wlan") ||
      !Cell (Dt, Port, "ch-num", 0) || !Cell (Dt, Port, "ep-device-type", 1) ||
      !Cell (Dt, Port, "ip-ver", 0x982000) || !Cell (Dt, Port, "num-lanes", 1) ||
      !Cell (Dt, Port, "max-link-speed", 1)) return WifiBoardWrongPort;
  UINT32 Reasons = 0;
  if (!Cells (Dt, Port, "reg", Reg, ARRAY_SIZE (Reg)) ||
      !Property (Dt, Port, "reg-names", Names, sizeof (Names)) ||
      !Property (Dt, Port, "device_type", "pci", 4) ||
      !Cell (Dt, Port, "#address-cells", 3) || !Cell (Dt, Port, "#size-cells", 2) ||
      !Cells (Dt, Port, "ranges", Ranges, ARRAY_SIZE (Ranges)) ||
      !Cells (Dt, Port, "interrupts", (CONST UINT32[]){0,0xfd,0}, 3) ||
      !Property (Dt, Port, "use-sysmmu", "true", 5) ||
      !Property (Dt, Port, "use-msi", "false", 6)) Reasons |= WifiBoardPortResources;
  UINT32 Reset = Handle (Dt, FSYS1 "/gpf2"), En = Handle (Dt, PERIC0 "/gpg0"), Wake = Handle (Dt, ALIVE "/gpa0");
  if (!Reset || !En || !Wake ||
      !GpioBank (Dt, FSYS1 "/gpf2", 0x13c40000) || !GpioBank (Dt, PERIC0 "/gpg0", 0x10430000) ||
      !GpioBank (Dt, ALIVE "/gpa0", 0x15850000) ||
      !Cells (Dt, Port, "gpios", (CONST UINT32[]){Reset,2,1}, 3) ||
      !Cells (Dt, Wlan, "gpios", (CONST UINT32[]){En,5,1,Wake,7,1}, 6)) Reasons |= WifiBoardGpio;
  UINT32 Pins[] = { Handle (Dt, FSYS1 "/pcie0_clkreq"), Handle (Dt, FSYS1 "/pcie0_perst"),
                    Handle (Dt, PERIC0 "/cfg_wlanen"), Handle (Dt, ALIVE "/wlan_host_wake") };
  if (!Pins[0] || !Pins[1] || !Pins[2] || !Pins[3] ||
      !PinState (Dt, FSYS1 "/pcie0_clkreq", "gpf2-0", 7, 2) ||
      !PinState (Dt, FSYS1 "/pcie0_perst", "gpf2-2", 7, 1) ||
      !PinState (Dt, PERIC0 "/cfg_wlanen", "gpg0-5", 7, 1) ||
      !PinState (Dt, ALIVE "/wlan_host_wake", "gpa0-7", 7, 15) ||
      !Cell (Dt, FdtPathOffset (Dt, FSYS1 "/pcie0_clkreq"), "samsung,pin-pud", 3) ||
      !Cell (Dt, FdtPathOffset (Dt, FSYS1 "/pcie0_clkreq"), "samsung,pin-drv", 3) ||
      !Cell (Dt, FdtPathOffset (Dt, FSYS1 "/pcie0_perst"), "samsung,pin-drv", 3) ||
      !Cell (Dt, FdtPathOffset (Dt, PERIC0 "/cfg_wlanen"), "samsung,pin-pud", 0) ||
      !Cell (Dt, FdtPathOffset (Dt, PERIC0 "/cfg_wlanen"), "samsung,pin-drv", 3) ||
      !Cells (Dt, Port, "pinctrl-0", Pins, 4) ||
      !Cells (Dt, Wlan, "pinctrl-0", Pins + 2, 2)) Reasons |= WifiBoardPinState;
  CONST CHAR8 *ClockPath = "/clock-controller@0x1a240000", *PmuPath = "/system-controller@15860000";
  CONST CHAR8 *SysPath = "/sysreg-controller@13C10000";
  UINT32 Clock = Handle (Dt, ClockPath), Pmu = Handle (Dt, PmuPath), Sys = Handle (Dt, SysPath);
  INT32 C = FdtPathOffset (Dt, ClockPath), P = FdtPathOffset (Dt, PmuPath), S = FdtPathOffset (Dt, SysPath);
  INT32 Mmu = FdtPathOffset (Dt, "/sysmmu@13C20000");
  if (!Clock || !Pmu || !Sys ||
      !Cells (Dt, Port, "clocks", (CONST UINT32[]){Clock,0x129}, 2) ||
      !Cell (Dt, Port, "samsung,syscon-phandle", Pmu) || !Cell (Dt, Port, "samsung,sysreg-phandle", Sys) ||
      !Compatible (Dt, C, "samsung,exynos9820-clock") || !Range (Dt, C, 0x1a240000, 0x8000) ||
      !Cell (Dt, C, "#clock-cells", 1) || !Compatible (Dt, P, "samsung,exynos9820-pmu") ||
      !Range (Dt, P, 0x15860000, 0x10000) || !Compatible (Dt, S, "samsung,exynos8895-sysreg") ||
      !Range (Dt, S, 0x13c10000, 0x1200) || !Enabled (Dt, Mmu) ||
      !Compatible (Dt, Mmu, "samsung,pcie-sysmmu") || !Range (Dt, Mmu, 0x13c20000, 0x9000) ||
      !Cell (Dt, Mmu, "ch-num", 0)) Reasons |= WifiBoardProviders;
  if (!OtherPortsSeparate (Dt, Port, Reg, ARRAY_SIZE (Reg))) Reasons |= WifiBoardPortConflict;
  return Reasons;
}
