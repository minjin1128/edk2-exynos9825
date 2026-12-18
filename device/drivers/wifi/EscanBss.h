#ifndef N976N_ESCAN_BSS_H
#define N976N_ESCAN_BSS_H

#include <stddef.h>
#ifdef _KERNEL_MODE
#include "WireTypes.h"
typedef UINT16 uint16_t;
typedef INT16 int16_t;
typedef INT32 int32_t;
#else
#include <stdint.h>
#endif

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    N976nEscanOk,
    N976nEscanInvalid,
    N976nEscanDifferentScan,
    N976nEscanUnknownBssVersion,
    N976nEscanUnrelatedEvent,
    N976nEscanUnknownEventVersion,
    N976nEscanCompleted,
    N976nEscanFirmwareStatus,
    N976nEscanUncorrelatedStatus
} N976N_ESCAN_RESULT;

typedef struct {
    uint32_t EnvelopeVersion;
    const uint8_t *Bssid;       /* six octets */
    const uint8_t *Ssid;        /* binary, may be empty */
    uint8_t SsidLength;
    uint8_t ControlChannel;     /* raw ctl_ch, zero if not supplied */
    uint16_t Chanspec;
    uint16_t BeaconPeriod;
    uint16_t Capability;
    int16_t RssiDbm;
    uint8_t IesMalformed;
    uint8_t Flags;              /* raw wl_bss_info_v109 flags */
    const uint8_t *Ies;         /* validated complete TLVs, or NULL */
    uint32_t IesLength;
} N976N_ESCAN_BSS;

/* Input is the immutable CPU-owned event *data* for WLC_E_ESCAN_RESULT,
 * WLC_E_STATUS_PARTIAL. The caller owns event dispatch and must keep the
 * storage alive until it has copied the desired fields. On failure *Bss is
 * cleared. A malformed IE list leaves the otherwise usable BSS visible. */
N976N_ESCAN_RESULT
N976nDecodePartialEscan(const uint8_t *Data, size_t DataLength,
                        uint16_t ExpectedSyncId, N976N_ESCAN_BSS *Bss);

typedef struct {
    uint32_t Status;
    uint32_t Reason;
    N976N_ESCAN_BSS Bss;
} N976N_ESCAN_EVENT;

/* Frame starts at Ethernet DA after any firmware RX data offset. FrameBytes
 * is the actual CPU-owned completion extent, not the posted buffer capacity.
 * Only N976nEscanOk contains a BSS. Completed / FirmwareStatus require a
 * matching sync_id. With no ID, UncorrelatedStatus cannot finish a scan. */
N976N_ESCAN_RESULT
N976nDecodeEscanEvent(const uint8_t *Frame, size_t FrameBytes,
                      uint16_t ExpectedSyncId, N976N_ESCAN_EVENT *Event);

#ifdef __cplusplus
}
#endif
#endif
