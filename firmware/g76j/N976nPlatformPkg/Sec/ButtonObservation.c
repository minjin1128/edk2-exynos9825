/* SPDX-License-Identifier: MIT */
#include <ButtonObservation.h>
#include <Library/IoLib.h>
/* IRQ1 also defines touch-only static helpers in this header. */
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wunused-function"
#include "../Library/PlatformBootManagerLib/TouchIrqRoute.h"
#pragma clang diagnostic pop
#include "ButtonRoute.h"

VOID
N976nMeasureButtons (CONST VOID *Dt, UINTN Bytes, BOOLEAN RangesAdmitted,
                     N976N_BUTTON_OBSERVATION *Observation)
{
  BOOLEAN Board = RangesAdmitted && N976nButtonBoard (Dt, Bytes);
  UINT32 Reasons = N976nObserveButtonRoute (Board, RangesAdmitted, MmioRead32);
  Observation->Format = N976N_BUTTON_FORMAT;
  Observation->Reasons = Reasons;
  Observation->Inverse = ~Reasons;
  Observation->Reserved = 0;
}
