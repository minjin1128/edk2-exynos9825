/* SPDX-License-Identifier: MIT */
#include "WifiLink.h"
#include "WifiBoard.h"
STATIC UINT32 mHz;
VOID EFIAPI N976nPhoneSecStop (UINT64 Reason);
STATIC VOID Progress (UINT32 Stage) { WifiDiag ((UINT8)(1 + Stage), 0, Stage); }

VOID N976nWifiDelayUs (UINT32 Us) {
  UINT64 Start, Now;
  __asm__ volatile ("isb\n\tmrs %0, cntpct_el0" : "=r"(Start));
  UINT64 Delta = ((UINT64)Us * mHz + 999999U) / 1000000U;
  UINTN Stalls=0;
  UINT64 Last=Start;
  do {
    __asm__ volatile ("isb\n\tmrs %0, cntpct_el0" : "=r"(Now));
    if (Now==Last) {
      if (++Stalls>=100000) N976nPhoneSecStop(0x90F2);
    } else Stalls=0;
    Last=Now;
  } while (Now-Start<Delta);
}

VOID N976nWifiObserve (CONST VOID *Dt, UINTN Size, N976N_WIFI_LEASE *Lease) {
  N976N_WIFI_LINK_RESULT Result={0};
  Result.Stop=WifiBarUnsupported;
  UINT64 Hz;
  __asm__ volatile ("mrs %0, cntfrq_el0" : "=r"(Hz));
  if (Hz>=1000000 && Hz<=1000000000) {
    mHz=(UINT32)Hz;
    N976nWifiLinkDiag(N976nWifi1BoardReasons(Dt,Size),Progress,&Result,Lease);
    if (Result.Cleanup) N976nPhoneSecStop(0x90F3);
  }
  WifiDiag (0x24, (UINT16)((Result.Stop << 8) | Result.Cleanup), Result.Detail);
  if (!Lease->Data.Flags) {
    Lease->Data.Stage=Result.Stage;
    Lease->Data.Stop=Result.Stop;
    Lease->Data.Cleanup=Result.Detail; // Disabled receipt only: gate evidence.
    WifiSeal(Lease);
  }
  if (!WifiLeaseValid(Lease)) N976nPhoneSecStop(0x90F4);
}
