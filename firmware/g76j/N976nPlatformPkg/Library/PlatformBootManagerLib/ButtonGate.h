/* SPDX-License-Identifier: MIT
 * One private ACPI NVS page. Firmware alone writes the gate before StartImage.
 * AML reads one DWORD and can never write any pin controller or GIC register.
 */
#ifndef N976N_BUTTON_GATE_H
#define N976N_BUTTON_GATE_H
#include <Uefi.h>
UINT32 N976nButtonGatePrepare (UINT64 Profile);
UINTN N976nButtonGateAddress (VOID);
BOOLEAN N976nButtonGateValid (VOID);
VOID N976nButtonGateCommit (VOID);
VOID N976nButtonGateClear (VOID);
#endif
