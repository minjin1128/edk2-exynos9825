// SPDX-License-Identifier: MIT
#ifndef N976N_RADIO_START_H
#define N976N_RADIO_START_H

#ifdef _KERNEL_MODE
#include <ntdef.h>
typedef UINT8 RADIO_U8;
typedef UINT16 RADIO_U16;
typedef UINT32 RADIO_U32;
typedef UINT64 RADIO_U64;
typedef INT32 RADIO_I32;
#else
#include <stdint.h>
typedef uint8_t RADIO_U8;
typedef uint16_t RADIO_U16;
typedef uint32_t RADIO_U32;
typedef uint64_t RADIO_U64;
typedef int32_t RADIO_I32;
#endif

enum { RadioStockClmBytes = 28736, RadioChunkBytes = 1408,
       RadioMaxControlBytes = 1432 };

enum RADIO_STAGE {
    RadioIdle, RadioMac, RadioMacRead, RadioCredits, RadioClm,
    RadioCountry, RadioReadMask, RadioWriteMask, RadioRaise, RadioReadUp,
    RadioScanFormat, RadioSubmitScan, RadioAwaitEvents
};

enum RADIO_STATUS {
    RadioOk, RadioBadCall, RadioTransportLost, RadioFirmwareError,
    RadioBadReply, RadioWrongBlob, RadioCountryUnavailable, RadioCreditsMissing
};

struct RADIO_PORT {
    void *Context;
    /* Owns validates a previously retired WLC_GET_VERSION and the same live
       token/run, protection domain and firmware. A fresh run gets a new state. */
    int (*Owns)(void *, RADIO_U64);
    /* Passive, serialized and bounded. Return 1 only after attributed IRQ,
       ACK, IOCTL completion, both retirements and validated DMA extent. It
       verifies transaction, returned command/credit and the real response length,
       and captures firmware status including negatives. On transport failure the
       transport fences or pins; this code never authorizes freeing DMA. Input
       and output above this interface are ordinary CPU-owned RAM. Output can
       be NULL when the caller has no use for returned bytes. */
    int (*Exchange)(void *, RADIO_U64, RADIO_U32 cmd, const RADIO_U8 *input,
                    RADIO_U16 inBytes, RADIO_U8 *output, RADIO_U16 outCapacity,
                    RADIO_U16 *copied, RADIO_I32 *fwStatus);
    /* Check live owned posts and processing for RX and event buffers. Called
       before mutation and before every command that depends on the credits.
       A data TX flow ring is unnecessary to listen for passive scan events. */
    int (*HasReceiveCredits)(void *, RADIO_U64);
    /* Verify exact in-memory, read-only CLM bytes against the supplied digest
       and the bound CID-selected N976N firmware/NVRAM in this generation. */
    int (*VerifyStockClm)(void *, RADIO_U64, const RADIO_U8 *, RADIO_U32,
                         const RADIO_U8 sha256[32]);
};

struct RADIO_RUN {
    RADIO_U64 Run;
    enum RADIO_STAGE Stage;
    enum RADIO_STATUS Status;
    RADIO_I32 FirmwareStatus;
    RADIO_U32 LastCommand, ClmAccepted;
    RADIO_U16 SyncId;
    RADIO_U8 Mac[6], Country[12], ScanVersion, UpConfirmed;
};

/* One zeroed receipt and one private CPU scratch area per serialized run.
   ReadMac is separately useful on a control-only transport. The caller must
   keep CLM immutable for the full transfer and own the event consumer before
   posting a scan. AwaitEvents means submission only. Feed CPU-owned events to
   N976nDecodeEscanEvent with the same SyncId to establish actual results. */
enum RADIO_STATUS RadioReadMac(struct RADIO_RUN *, const struct RADIO_PORT *,
                               RADIO_U64 run);
enum RADIO_STATUS RadioStartPassiveScan(struct RADIO_RUN *, const struct RADIO_PORT *,
                                       const RADIO_U8 *clm, RADIO_U32 clmBytes,
                                       RADIO_U16 syncId,
                                       RADIO_U8 workspace[RadioMaxControlBytes]);
#endif
