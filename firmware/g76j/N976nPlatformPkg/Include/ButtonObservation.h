/* SPDX-License-Identifier: MIT */
#ifndef N976N_BUTTON_OBSERVATION_H
#define N976N_BUTTON_OBSERVATION_H
#include <Uefi.h>

/* SEC publishes a historical read-only observation. No field grants ownership. */
STATIC CONST EFI_GUID mN976nButtonObservationGuid =
  {0xcb05fd59,0xef8c,0x43f4,{0x8e,0xcb,0x2b,0x5e,0x4c,0x5f,0x90,0x7d}};
#define N976N_BUTTON_KNOWN_REASONS 0x3FFU
#define N976N_BUTTON_NO_RECORD     0x400U
#define N976N_BUTTON_FORMAT        0x314E5442U
typedef struct {
  UINT32 Format, Reasons, Inverse, Reserved;
} N976N_BUTTON_OBSERVATION;
STATIC_ASSERT (sizeof (N976N_BUTTON_OBSERVATION) == 16, "BTN1 HOB size");

BOOLEAN N976nButtonBoard (CONST VOID *Dt, UINTN Bytes);
VOID N976nMeasureButtons (CONST VOID *Dt, UINTN Bytes, BOOLEAN RangesAdmitted,
                          N976N_BUTTON_OBSERVATION *Observation);
#endif
