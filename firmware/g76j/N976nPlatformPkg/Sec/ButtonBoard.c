/* SPDX-License-Identifier: MIT
 * Supplement the existing power + GIC admissions with the three actual
 * key/pinctrl relationships. The caller owns a bounded, parsed SEC DT buffer.
 * Success qualifies the stated routes for observation only.
 */
#include <Base.h>
#include <Library/BaseLib.h>
#include <Library/BaseMemoryLib.h>
#include <Library/FdtLib.h>

STATIC BOOLEAN
PropertyIs (CONST VOID *Dt, INT32 Node, CONST CHAR8 *Key, CONST VOID *Want, UINTN Size)
{
  INT32 Len;
  CONST VOID *Value = FdtGetProp (Dt, Node, Key, &Len);
  return Value != NULL && Len >= 0 && (UINTN)Len == Size &&
         (!Size || CompareMem (Value, Want, Size) == 0);
}

STATIC BOOLEAN
CellsAre (CONST VOID *Dt, INT32 Node, CONST CHAR8 *Key, CONST UINT32 *Want, UINTN Count)
{
  INT32 Len;
  CONST UINT32 *Value = FdtGetProp (Dt, Node, Key, &Len);
  if (Value == NULL || Len != (INT32)(Count * sizeof (*Value))) return FALSE;
  for (UINTN I = 0; I < Count; ++I)
    if (Fdt32ToCpu (Value[I]) != Want[I]) return FALSE;
  return TRUE;
}

STATIC BOOLEAN
Enabled (CONST VOID *Dt, INT32 Node)
{
  INT32 Len;
  if (Node < 0) return FALSE;
  CONST VOID *Value = FdtGetProp (Dt, Node, "status", &Len);
  return (Value == NULL && Len == -FDT_ERR_NOTFOUND) ||
         (Value != NULL && ((Len == 5 && CompareMem (Value, "okay", 5) == 0) ||
                            (Len == 3 && CompareMem (Value, "ok", 3) == 0)));
}

/* Requiring the exact three recognized children rejects conflicting extra keys.
 * The consumer's pin index is independent of DT child order. */
BOOLEAN
N976nButtonBoard (CONST VOID *Dt, UINTN Bytes)
{
  STATIC CONST struct {
    CHAR8 ButtonPath[sizeof ("/gpio_keys/button@4")], BankPath[sizeof ("/pinctrl@15850000/gpa2")],
          StatePath[sizeof ("/pinctrl@15850000/key-voldown")], PinName[sizeof ("gpa2-4")];
    UINT32 Code, Pin, Spi;
  } Key[] = {
    {"/gpio_keys/button@4", "/pinctrl@15850000/gpa2", "/pinctrl@15850000/key-power",   "gpa2-4", 116, 4, 25},
    {"/gpio_keys/button@3", "/pinctrl@15850000/gpa0", "/pinctrl@15850000/key-volup",   "gpa0-3", 115, 3,  8},
    {"/gpio_keys/button@2", "/pinctrl@15850000/gpa0", "/pinctrl@15850000/key-voldown", "gpa0-4", 114, 4,  9}
  };
  if (Dt == NULL || Bytes < sizeof (FDT_HEADER) || Bytes > 0x100000 ||
      ((UINTN)Dt & 7) != 0 || FdtCheckHeader (Dt) != 0 || FdtTotalSize (Dt) != Bytes)
    return FALSE;
  INT32 Keys = FdtPathOffset (Dt, "/gpio_keys");
  INT32 Gic = FdtPathOffset (Dt, "/interrupt-controller@10100000");
  INT32 Gpio = FdtPathOffset (Dt, "/pinctrl@15850000");
  if (!Enabled (Dt, Keys) || !Enabled (Dt, Gic) || !Enabled (Dt, Gpio)) return FALSE;
  UINT32 GicId = FdtGetPhandle (Dt, Gic);
  if (!GicId || GicId == MAX_UINT32 || FdtNodeOffsetByPhandle (Dt, GicId) != Gic ||
      !CellsAre (Dt, 0, "interrupt-parent", &GicId, 1) ||
      !PropertyIs (Dt, Gic, "interrupt-controller", NULL, 0) ||
      !CellsAre (Dt, Gic, "#interrupt-cells", (CONST UINT32[]){3}, 1) ||
      !PropertyIs (Dt, Gpio, "compatible", "samsung,exynos9820-pinctrl", sizeof ("samsung,exynos9820-pinctrl")) ||
      !CellsAre (Dt, Gpio, "reg", (CONST UINT32[]){0, 0x15850000, 0x1000}, 3) ||
      !PropertyIs (Dt, Keys, "compatible", "gpio-keys", sizeof ("gpio-keys")) ||
      !PropertyIs (Dt, Keys, "pinctrl-names", "default", sizeof ("default")))
    return FALSE;
  INT32 Child = FdtFirstSubnode (Dt, Keys);
  UINT32 Count = 0;
  for (; Child >= 0; Child = FdtNextSubnode (Dt, Child))
    if (++Count > ARRAY_SIZE (Key)) return FALSE;
  if (Count != ARRAY_SIZE (Key) || Child != -FDT_ERR_NOTFOUND) return FALSE;

  UINT32 States[ARRAY_SIZE (Key)];
  for (UINTN I = 0; I < ARRAY_SIZE (Key); ++I) {
    INT32 Button = FdtPathOffset (Dt, Key[I].ButtonPath);
    INT32 Bank = FdtPathOffset (Dt, Key[I].BankPath);
    INT32 State = FdtPathOffset (Dt, Key[I].StatePath);
    if (!Enabled (Dt, Button) || !Enabled (Dt, Bank) || !Enabled (Dt, State)) return FALSE;
    UINT32 BankId = FdtGetPhandle (Dt, Bank);
    UINT32 StateId = FdtGetPhandle (Dt, State);
    INT32 Len;
    CONST UINT32 *Irq = FdtGetProp (Dt, Bank, "interrupts", &Len);
    UINTN Offset = Key[I].Pin * 3;
    if (!BankId || BankId == MAX_UINT32 || FdtNodeOffsetByPhandle (Dt, BankId) != Bank ||
        !StateId || StateId == MAX_UINT32 || FdtNodeOffsetByPhandle (Dt, StateId) != State ||
        !CellsAre (Dt, Button, "gpios", (CONST UINT32[]){BankId, Key[I].Pin, 1}, 3) ||
        !CellsAre (Dt, Button, "linux,code", &Key[I].Code, 1) ||
        !PropertyIs (Dt, Bank, "gpio-controller", NULL, 0) ||
        !PropertyIs (Dt, Bank, "interrupt-controller", NULL, 0) ||
        !CellsAre (Dt, Bank, "#gpio-cells", (CONST UINT32[]){2}, 1) ||
        !CellsAre (Dt, Bank, "#interrupt-cells", (CONST UINT32[]){3}, 1) ||
        !CellsAre (Dt, Bank, "interrupt-parent", &GicId, 1) ||
        Irq == NULL || Len != 8 * 3 * (INT32)sizeof (*Irq) ||
        Fdt32ToCpu (Irq[Offset]) != 0 || Fdt32ToCpu (Irq[Offset+1]) != Key[I].Spi ||
        Fdt32ToCpu (Irq[Offset+2]) != 0 ||
        !PropertyIs (Dt, State, "samsung,pins", Key[I].PinName, sizeof ("gpa0-3")) ||
        !CellsAre (Dt, State, "samsung,pin-function", (CONST UINT32[]){15}, 1))
      return FALSE;
    /* Samsung's default pinctrl array lists down, up, then power. */
    States[ARRAY_SIZE (Key) - 1 - I] = StateId;
  }
  return CellsAre (Dt, Keys, "pinctrl-0", States, ARRAY_SIZE (States));
}
