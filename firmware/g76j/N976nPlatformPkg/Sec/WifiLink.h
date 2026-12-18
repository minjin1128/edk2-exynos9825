#ifndef N976N_WIFI_LINK_H
#define N976N_WIFI_LINK_H
#include "WifiLease.h"
VOID WifiDiag (UINT8 Op, UINT16 Aux, UINT32 Value);
VOID WifiDiagBank (UINT8 Bank);

enum {
  WifiBoard, WifiPins, WifiClocks, WifiPhy, WifiRc, WifiTrain,
  WifiCfg, WifiIdentify, WifiCleanup, WifiSysInitial, WifiSysMux, WifiSysLane,
  WifiSysSample
};

enum {
  WifiOk, WifiWrongBoard, WifiInherited, WifiReadback, WifiTimeout,
  WifiLostLink, WifiCfgFault, WifiWrongDevice, WifiDmaEnabled, WifiCleanupFailed,
  WifiSysChanged, WifiBarUnsupported, WifiBarCanary, WifiBarReacquire
};

typedef struct {
  UINT32 Stage;
  UINT32 Stop;
  UINT32 Detail;
  UINT32 Ltssm;
  UINT32 LinkStatus;
  UINT32 VendorDevice;
  UINT32 Command;
  UINT32 Cleanup; // Bit 0 unsafe viewport, 1 LTSSM, 2 reset, 3 rail, 4 restored fields.
  UINT32 SysInitial;
  UINT32 SysAfterMux;
  UINT32 SysAfterLane;
  UINT32 SysValid; // Bits 0, 1, 2 identify completed raw reads, including 0xffffffff.
  UINT32 ClassRevision;
  UINT32 Subsystem;
  WIFI_SECBAR_SAMPLE Bar;
  UINT32 GateRaw; // Disabled receipt: readback at the rejected gate.
} N976N_WIFI_LINK_RESULT;

// A terminal, single-owner SEC path only. The caller supplies a bounded delay,
// checked current-EL configuration load and a photographable stage callback.
VOID N976nWifiDelayUs (UINT32 Us);
BOOLEAN N976nWifiCfgWriteBar32 (UINT32 Offset, UINT32 Value);
BOOLEAN N976nWifiPolicyRead32 (UINT32 *Value);
UINT32 N976nWifiBarRead32 (WIFI_SECBAR_SAMPLE *Sample);
BOOLEAN N976nWifiCfgRead32 (UINT32 Offset, UINT32 *Value);
VOID N976nWifiLinkDiag (UINT32 BoardReasons, VOID (*Progress)(UINT32),
                        N976N_WIFI_LINK_RESULT *Out, N976N_WIFI_LEASE *Lease);
BOOLEAN N976nWifiUnwind (N976N_WIFI_LEASE *Lease);
#endif
