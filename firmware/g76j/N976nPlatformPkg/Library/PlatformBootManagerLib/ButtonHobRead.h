/* SPDX-License-Identifier: MIT */
#include <ButtonObservation.h>

STATIC UINT32
N976nButtonObservedReasons (VOID)
{
  VOID *Hob = GetFirstGuidHob (&mN976nButtonObservationGuid);
  N976N_BUTTON_OBSERVATION Info;
  if (Hob == NULL || GET_GUID_HOB_DATA_SIZE (Hob) != sizeof (Info) ||
      GetNextGuidHob (&mN976nButtonObservationGuid, GET_NEXT_HOB (Hob)) != NULL)
    return N976N_BUTTON_NO_RECORD;
  CopyMem (&Info, GET_GUID_HOB_DATA (Hob), sizeof (Info));
  if (Info.Format != N976N_BUTTON_FORMAT || Info.Inverse != ~Info.Reasons ||
      (Info.Reasons & ~N976N_BUTTON_KNOWN_REASONS) || Info.Reserved != 0)
    return N976N_BUTTON_NO_RECORD;
  return Info.Reasons;
}
