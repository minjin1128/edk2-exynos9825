// SPDX-License-Identifier: MIT
#ifndef N976N_RX_CREDITS_H
#define N976N_RX_CREDITS_H
#include "RadioStart.h"

enum { RxEventCount = 8, RxDataMax = 511, RxBufferBytes = 2048,
       RxBucketBits = 5, RxBucketCount = 1u << RxBucketBits,
       RxBucketMask = RxBucketCount - 1u };
enum RX_KIND { RxEvent, RxData };
enum RX_OWNER { RxHost, RxPublishing, RxPosted, RxRetiring };
enum RX_STATUS { RxOk, RxInvalid, RxRingFull, RxNotMine, RxMarkerPending,
                 RxWrongOwner, RxBadCompletion, RxAmbiguous, RxIdExhausted };

struct RX_BUFFER {
    RADIO_U32 Iova, Id;
    RADIO_U16 PostedBytes;
    enum RX_OWNER Owner;
    RADIO_U64 IrqAtPost;
};
struct RX_CONFIG {
    RADIO_U32 EventIova[RxEventCount], DataIova[RxDataMax];
    RADIO_U16 DataReserved, FwRxBudget, FwEventBudget, RxPostDepth;
    RADIO_U16 DataBytes, RxOffset;
};
struct RX_POST_POSITION {
    RADIO_U16 Slot;
    RADIO_U8 Phase, Epoch;
    RADIO_U64 IrqSerial;
};
struct RX_RECEIPT {
    RADIO_U64 IrqSerial;
    RADIO_U16 Slot;
    RADIO_U8 Ring, ExpectedEpoch;
};
struct RX_FRAME {
    enum RX_KIND Kind;
    RADIO_U32 Id;
    RADIO_U16 Bytes, Flags;
    RADIO_U8 IfId;
};
struct RX_PORT {
    void *Context;
    /* The sole PASSIVE ring owner serializes all calls, including cancel/drain.
       DomainOwns checks same generation/token, unchanged private table, exact
       2048-byte buffer reservation/guard, no alias with IOCTL/other objects.
       Post also requires live master, link, and non-quarantined domain. */
    int (*DomainOwns)(void *, RADIO_U64, enum RX_KIND, RADIO_U32 iova);
    /* Reset/clean the exclusive CPU-owned reservation before firmware owns it. */
    int (*Prepare)(void *, RADIO_U64, enum RX_KIND, RADIO_U32 iova, RADIO_U16 bytes);
    /* Peek is side effect free. 1 slot available; 0 full; negative on error.
       The shared control producer also serves IOCTL. No competing producer
       may move it between Peek and Publish, e.g. hold the same ring lock. */
    int (*Peek)(void *, RADIO_U64, RADIO_U8 ring, struct RX_POST_POSITION *);
    /* Compare the exact still-reserved slot, release/sync descriptor and data,
       commit the producer, then notify. A failed Publish may have reached HW. */
    int (*Publish)(void *, RADIO_U64, RADIO_U8 ring, const struct RX_POST_POSITION *,
                   const RADIO_U8 *workItem, RADIO_U16 bytes);
    /* Prove the actual current consumer slot and that the acknowledged source
       IRQ covered it; applies to the immutable acquired slot passed to Receive.
       Common-ring owner supplies the negotiated XOR epoch (mod 253). */
    int (*Source)(void *, RADIO_U64, const struct RX_RECEIPT *);
    /* Acquire/sync and validate DMA mapping and guards while copying just the
       CPU-owned extent. Once Commit returns 1 old D2H consumer is retired. */
    int (*Copy)(void *, RADIO_U64, enum RX_KIND, RADIO_U32 iova, RADIO_U16 posted,
                RADIO_U16 offset, RADIO_U16 bytes, RADIO_U8 *out);
    int (*Commit)(void *, RADIO_U64, const struct RX_RECEIPT *);
    /* Synchronous CPU-owned bytes, valid only during callback. For events,
       dispatch N976nDecodeEscanEvent using the same scan epoch/sync ID. */
    void (*Deliver)(void *, RADIO_U64, const struct RX_FRAME *, const RADIO_U8 *);
};
#include "RxBatch.h"

struct RX_POOL {
    struct RX_PORT Port;
    struct RX_BATCH_RECEIPT InitialBatch;
    RADIO_U64 Run;
    enum RX_STATUS Fault;
    struct RX_BUFFER Event[RxEventCount], Data[RxDataMax];
    RADIO_U32 NextSerial, EventCompletions, DataCompletions;
    RADIO_U16 DataTarget, RxPostDepth, RxOffset, PostedEvents, PostedData;
};

/* Exactly one fresh zeroed RX_POOL per protected firmware session. It never
   frees or unmaps a published credit. A sticky fault requires driver fencing
   and proven drain (or preserving pinned memory). RingFull is re-drivable
   from the single consumer; RxCreditsReady requires all targets outstanding. */
enum RX_STATUS RxCreditsInit(struct RX_POOL *, RADIO_U64 run,
                             const struct RX_CONFIG *, const struct RX_PORT *);
enum RX_STATUS RxCreditsFill(struct RX_POOL *);
int RxCreditsReady(const struct RX_POOL *);
enum RX_STATUS RxCreditsReceive(struct RX_POOL *, const struct RX_RECEIPT *,
                               const RADIO_U8 *slot, RADIO_U16 slotBytes,
                               RADIO_U8 scratch[RxBufferBytes]);
#endif
