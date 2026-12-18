# Driver source provenance

Original notices and licenses remain in effect. The manifest records byte identity. It does not assign licenses to unmarked files.

- [Touch](touch/) retains the [GNU GPL version 2 text](touch/LICENSE), Microsoft, Samsung, Andi Shyti and Morc notices, and the per-file license headers. The WDF/HID base came through [S6SY761TouchBeyond0 at 52b14d0](https://github.com/ilyatbn/exynos-woa/tree/52b14d0346cc9a8b9cd5837f42280cdf289681bf/drivers/S6SY761TouchBeyond0). N976N adapts the Y771 event handling, controller and GPIO interrupts, clock handoff and recovery. WARM2 FIX1 is the December 13, 2026 revision. Separately marked MIT helpers retain their terms.
- [GPIO](gpio/) and [side keys](buttons/) preserve the N976N driver notices. The declaration of the shared interrupt interface is in [N976nTouchPinInterface.h](touch/N976nTouchPinInterface.h).
- [Wi-Fi](wifi/) includes adaptations from [Exynos9820WlanCx at b5696c1](https://github.com/ilyatbn/exynos-woa/tree/b5696c14cd75d4e748c9d0b64516613f9f124766/drivers/Exynos9820WlanCx). The [BSD-2-Clause-Patent license and copyright notice](wifi/LICENSE-9820.txt) apply to the upstream material. Retain these terms with redistributions. N976N sources also carry MIT notices. The private firmware, regulatory table and NVRAM remain subject to their respective owners' terms.
- See the [storage](../../experimental/sec90-storage/), [battery and shared code](../../experimental/sec89-2026-11-16/LICENSES.md) and [Mali](../../experimental/sec90-mali-g76/NOTICE) source notices. The build uses the existing snapshots directly.
- The Python and PowerShell wrappers here use the [repository MIT license](../../LICENSE). The C# signature checker comes from the project's UFS verification tools. See also the [repository attributions](../../NOTICE).

This publication includes no Windows or Samsung firmware binaries. Instructions for using privately supplied files confer no redistribution rights.
