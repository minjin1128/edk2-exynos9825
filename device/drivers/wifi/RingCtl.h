// SPDX-License-Identifier: MIT
#ifndef N976N_WIFI_RING_CTL_H
#define N976N_WIFI_RING_CTL_H
#include "Msg1.h"

enum { RctlMaxInput = 2008, RctlMaxOutput = 4096 };
struct RCTL_TX {
    MSG1_U32 Command, ResponseId;
    MSG1_U16 Transaction, InputBytes, OutputBytes;
};
enum RCTL_RX { RctlBad = -1, RctlPending = 0, RctlAck = 1, RctlDone = 2 };

/* Encode only. The port owns the generation, reserves both H2D slots, zeros
   input padding, maintains the caches and publishes the completed pair. */
int RingCtlEncode(const struct RCTL_TX *, const struct MSG1_BINDING *,
                  MSG1_U8 post[MSG1_SUBMIT_BYTES], MSG1_U8 request[MSG1_SUBMIT_BYTES]);

/* The port supplies one synchronized, copied control-completion-ring slot.
   Only RctlDone sets bytes/fwStatus. The payload stays device-owned until
   the port observes retirement of both H2D slots and the D2H credit. */
int RingCtlReceive(const struct RCTL_TX *, enum MSG1_SYNC, MSG1_U8 epoch, int haveAck,
                   const MSG1_U8 slot[MSG1_COMPLETE_BYTES], MSG1_U16 *bytes, int *fwStatus);
#endif
