// SPDX-License-Identifier: MIT
// One initial fill on the sole PASSIVE RX owner. Stage cannot publish the producer.
struct RX_BATCH_RECEIPT {
    RADIO_U32 Target, Staged, ProducerAttempts, DoorbellAttempts, Committed;
};

struct RX_BATCH_PORT {
    int (*Reserve)(void *, RADIO_U64, RADIO_U16 count, struct RX_POST_POSITION *first);
    int (*Stage)(void *, RADIO_U64, RADIO_U16 slot, const RADIO_U8 item[32]);
    // A producer attempt may have reached firmware even if readback fails.
    int (*Commit)(void *, RADIO_U64, const struct RX_POST_POSITION *first,
                  struct RX_BATCH_RECEIPT *, RADIO_U64 *irqAtPost);
};

struct RX_POOL;
enum RX_STATUS RxCreditsPrime(struct RX_POOL *pool, const struct RX_BATCH_PORT *batch);
