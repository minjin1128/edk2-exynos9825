// SPDX-License-Identifier: MIT
#ifndef N976N_TX_STA_H
#define N976N_TX_STA_H
#include "TxDomain.h"
#include "RxCredits.h"

/* Single serialized STA association, interface 0, best effort/TID 0. Physical
   ring identity is direction-specific: flow ID 2 refers to H2D's third index,
   control completion is common D2H ring 2, TX status is common D2H ring 3. */
enum TX_STA_STATE { TxCold, TxCreating, TxOpen, TxInFlight, TxRetiring, TxRejected, TxFenced };
enum TX_OUTCOME { TxBadArgument=-2, TxLost=-1, TxPending=0, TxAccepted=1, TxFirmwareRejected=2, TxNotMine=3, TxWouldBlock=4 };
enum TX_REASON { TxNone, TxInvalid, TxOwnership, TxAmbiguous, TxWrongReceipt, TxExpired, TxStopped };
struct TX_POSITION {
    RADIO_U64 Sequence, Irq;
    RADIO_U16 Slot;
    RADIO_U8 Phase, Epoch;
};
struct TX_PORT {
    void *Context;
    /* Run + association identity and current table/lease/guard ownership must
       still match. A fresh zeroed TX_STA is required for another association. */
    int (*Owns)(void *,RADIO_U64 run,RADIO_U64 association);
    /* Verify (and initialize WR while still cold) the owned, unaliased TCM
       flow-2 indices and the complete new offline plan before publishing. */
    int (*PrepareFlow)(void *,RADIO_U64,RADIO_U32 flowIova,RADIO_U32 payloadIova);
    int (*Peek)(void *,RADIO_U64,int control,struct TX_POSITION *);
    /* Atomic compare/reserve, bounded cache/release, post index, then notify.
       Return zero on ambiguous partial publication. */
    int (*Publish)(void *,RADIO_U64,int control,const struct TX_POSITION *,
                   const RADIO_U8 *,RADIO_U16);
    /* Copy only into the exclusive 2KiB bounce extent. Initialize the rest of
       the full page as guard/poison and issue DMA visibility barrier. */
    int (*WritePayload)(void *,RADIO_U64,const RADIO_U8 *,RADIO_U16);
    /* Actual source-qualified IRQ producer window, tentative consumer slot,
       and epoch. Never synthesize a receipt from timer/index polling. */
    int (*Source)(void *,RADIO_U64,const struct RX_RECEIPT *);
    int (*Commit)(void *,RADIO_U64,const struct RX_RECEIPT *);
    /* Has FW consumed through the submitted H2D sequence? 1 yes, 0 pending,
       negative on lost/faulted domain or impossible/foreign progress. */
    int (*Consumed)(void *,RADIO_U64,int control,RADIO_U64 end);
    /* Recheck table, association/lease and unmapped guards, validate bounce
      /descriptor integrity, and scrub private contents before credit reuse. */
    int (*Retire)(void *,RADIO_U64,RADIO_U16 payloadBytes);
};
struct TX_STA {
    struct TX_PORT Port;
    RADIO_U64 Run, Association, H2dEnd, IrqAtPost, LastMs, StartMs;
    RADIO_U32 FlowIova, PayloadIova, Serial, PacketId, Completed;
    RADIO_U16 PayloadBytes, LastWlanStatus;
    RADIO_I32 FirmwareStatus;
    enum TX_STA_STATE State;
    enum TX_REASON Reason;
    int Creating, HaveStatus;
};
/* No frame or key material is retained in TX_STA. The owner serializes all
   entry points with teardown. TxLost requires BME revoke, SysMMU containment,
   drain or pin; no immediate free/reuse. */
enum TX_OUTCOME TxStaOpen(struct TX_STA *,const struct TX_PORT *,RADIO_U64 run,
    RADIO_U64 association,RADIO_U32 flowIova,RADIO_U32 payloadIova,
    const RADIO_U8 mac[6],const RADIO_U8 peer[6],RADIO_U64 now);
enum TX_OUTCOME TxStaPost(struct TX_STA *,const RADIO_U8 *frame,RADIO_U16 bytes,RADIO_U64 now);
enum TX_OUTCOME TxStaReceive(struct TX_STA *,const struct RX_RECEIPT *,
    const RADIO_U8 *,RADIO_U16,RADIO_U64 now);
enum TX_OUTCOME TxStaProgress(struct TX_STA *,RADIO_U64 now);
void TxStaCancel(struct TX_STA *);
#endif
