// SPDX-License-Identifier: MIT
#pragma once
#include "Msg1.h"
#include "RingPlan.h"

// Software binding only. The owner serializes Start/Service/Cancel and D0 loss.
// All hooks succeed only on 1 and are nonblocking. Never supply dummy hooks to
// a hardware transport. Run is unique across cold boots, not just a D0 token.
struct CHANNEL_IO {
    void *Context;
    int (*Owns)(void *, MSG1_U64 run, const struct MSG1_BINDING *);
    int (*ReadIndex16)(void *, uint32_t tcm, MSG1_U16 *);
    int (*WriteIndex16)(void *, uint32_t tcm, MSG1_U16);
    int (*PreparePayload)(void *);  // zero input and poison response under lease
    int (*PutSubmit)(void *, MSG1_U16 slot, const uint8_t bytes[MSG1_SUBMIT_BYTES]);
    int (*GetCompletion)(void *, MSG1_U16 slot, uint8_t bytes[MSG1_COMPLETE_BYTES]);
    // The eventual transport must supply architecture/device visibility ordering.
    int (*Release)(void *);
    int (*Acquire)(void *);
    int (*Doorbell)(void *);
    // Verify mappings/guards/payload ownership and read four synchronized bytes.
    int (*VerifiedResult)(void *, uint8_t out[4]);
};

enum CHANNEL_FAULT {
    ChannelOk, ChannelStaleLease, ChannelIo, ChannelIndexRange,
    ChannelForeignProgress, ChannelPublication
};

struct CONTROL_CHANNEL {
    struct MSG1_TRANSACTION Tx;
    struct CHANNEL_IO Io;
    struct RING1_COMMON_RING Submit, Complete;
    MSG1_U64 Run;
    MSG1_U16 SubmitStart, CompletionStart;
    unsigned H2dSeen, D2hSeen, Committed;
    enum CHANNEL_FAULT Fault;
};

// Provenance contract: firmware-ready discovered layout, published ring zero
// and two, TCM (non-IDMA) indices exclusively owned in this cold session,
// matching posted-buffer ID/phase/epochs, and both control rings quiescent.
// Require the marker scheme advertised by the same firmware. For a zero sync
// flag Owns must additionally establish ordered producer visibility.
// Use one zero-initialized channel per fresh session. Failure never authorizes
// freeing a published buffer. Reclamation belongs to the port's verified drain.
int ChannelStart(struct CONTROL_CHANNEL *, const struct CHANNEL_IO *,
                 const struct RING1_LAYOUT *, const struct MSG1_BINDING *,
                 MSG1_U64 run, MSG1_U64 now);
// irq=0 permits timeout and retirement checks only. Otherwise supply a serial
// from an acknowledged, attributed device IRQ, never a debugger/timer tick.
// A saved, attributed IRQ may be retried for a partially visible D2H marker.
void ChannelService(struct CONTROL_CHANNEL *, MSG1_U64 run, MSG1_U64 irq, MSG1_U64 now);
