// SPDX-License-Identifier: MIT
#ifndef N976N_SCAN_COMMON_H
#define N976N_SCAN_COMMON_H
#include "RingCtl.h"
#include "RxCredits.h"

enum SCAN_RESULT { ScanBad = -1, ScanWait = 0, ScanOk = 1 };
struct SCAN_COMMON {
    RADIO_U64 Run, Hput, Hgot, Dgot, Dvisible, Irq, IrqAtSubmit, TxEnd;
    struct RCTL_TX Tx;
    unsigned Active, HaveAck, HaveDone, Fault;
    RADIO_U16 Bytes;
    int Status;
};
/* One serialized PASSIVE owner for all ring 0 messages and all ring 2 slots.
   Hput/Hgot/Dgot count actual physical slots: IOCTL and event contributions
   share sequencing and wrap; an event never advances the IOCTL state. */
struct SCAN_SLOTS {
    void *Context;
    int (*Owns)(void *, RADIO_U64);
    int (*Get)(void *, RADIO_U64, RADIO_U16 slot, RADIO_U8 bytes[24]);
    /* Set/readback of D2H consumer only for an IOCTL. RxCreditsReceive's
       existing RX_PORT.Commit is the sole writer for an event slot. */
    int (*Commit)(void *, RADIO_U64, RADIO_U16 slot);
    void *FlowContext;
    int (*FlowReceive)(void *,RADIO_U64,const struct RX_RECEIPT *,const RADIO_U8 *);
};
int ScanCommonInit(struct SCAN_COMMON *, RADIO_U64 run);
int ScanPosition(struct SCAN_COMMON *, RADIO_U16 hp, RADIO_U16 hc, unsigned count,
                 RADIO_U64 serial, struct RX_POST_POSITION *);
int ScanPublished(struct SCAN_COMMON *, const struct RX_POST_POSITION *, unsigned count);
int ScanIrqWindow(struct SCAN_COMMON *, RADIO_U64 serial, RADIO_U16 publishedAtIrq,
                  RADIO_U16 liveProducer, RADIO_U16 liveConsumer);
int ScanBeginIoctl(struct SCAN_COMMON *, const struct RCTL_TX *, RADIO_U64 serial);
int ScanService(struct SCAN_COMMON *, const struct SCAN_SLOTS *, struct RX_POOL *,
                RADIO_U8 scratch[RxBufferBytes]);
int ScanServiceWithRoom(struct SCAN_COMMON *c, const struct SCAN_SLOTS *io, struct RX_POOL *rx,
                        RADIO_U8 scratch[RxBufferBytes], int (*room)(void *,RADIO_U64,int));
int ScanIoctlRetired(const struct SCAN_COMMON *);
/* Call only after private response payload/poison, source and guarded domain
   were verified. */
int ScanRetireIoctl(struct SCAN_COMMON *);
#endif
