// SPDX-License-Identifier: MIT
#ifndef N976N_WIFI_MSG1_H
#define N976N_WIFI_MSG1_H

#if defined(_KERNEL_MODE)
#include <ntdef.h>
typedef UINT8 MSG1_U8;
typedef UINT16 MSG1_U16;
typedef UINT32 MSG1_U32;
typedef UINT64 MSG1_U64;
#else
#include <stddef.h>
#include <stdint.h>
typedef uint8_t MSG1_U8;
typedef uint16_t MSG1_U16;
typedef uint32_t MSG1_U32;
typedef uint64_t MSG1_U64;
#endif

#define MSG1_SUBMIT_BYTES 40u
#define MSG1_COMPLETE_BYTES 24u
#define MSG1_CREDIT_RESPONSE_BYTES 8192u
#define MSG1_ARENA_BYTES 0x6000u
#define MSG1_RESPONSE_OFFSET 0x3000u
#define MSG1_INPUT_OFFSET 0x1000u
#define MSG1_DEADLINE_MS 2000u

enum MSG1_SYNC {
    Msg1SequenceMarker = 1,
    Msg1XorMarker,
    // Only for firmware with no D2H sync flags and transport-verified producer
    // ordering. The port must acquire the producer index before copying slots.
    Msg1OrderedProducer
};

enum MSG1_STATE {
    Msg1Idle = 0,
    Msg1AwaitAck,
    Msg1AwaitCompletion,
    Msg1AwaitRetire,
    Msg1Complete,
    Msg1Quarantined
};

enum MSG1_REASON {
    Msg1NoFault = 0, Msg1Timeout, Msg1LostLease, Msg1PublishUncertain,
    Msg1BadReceipt, Msg1BadVersion, Msg1Canceled
};

// Describes two reserved, still-unpublished H2D slots in producer order.
// source phase is the wire phase of FirstSlot, including the slot-zero toggle.
struct MSG1_BINDING {
    MSG1_U64 Generation, IrqAtStart;
    MSG1_U32 PrivateIovaBase, PrivateBytes, PostedBufferId;
    MSG1_U16 TransactionId, FirstSlot, SubmitDepth;
    MSG1_U8 FirstPhase, SubmitEpoch, CompleteEpoch;
    enum MSG1_SYNC Sync;
};

// Owns/Publish succeed only on 1. Negative errno or NTSTATUS must be
// translated by the platform binding. None of these callbacks may block.
struct MSG1_PORT {
    // Recheck the actual device lease: firmware READY/profile and shared ABI,
    // D0/link/BARs, source-qualified IRQ, private SysMMU translations/guards,
    // ring bounds, outstanding credit ownership and coherency. Input is one
    // mapped page; response is two; arena pages 0, 2 and 5 are not mapped.
    int (*Owns)(void *, const struct MSG1_BINDING *);
    // Populate the exclusive, reserved H2D slots in order and publish. Caller
    // must already have zeroed input and poisoned output, synced payloads,
    // and reserved the nonaliasing posted ID. Port issues release + doorbell.
    // Failure is ambiguous; engine quarantines both buffers.
    int (*Publish)(void *, const MSG1_U8 post[MSG1_SUBMIT_BYTES],
                   const MSG1_U8 request[MSG1_SUBMIT_BYTES]);
    // Poll-free final retirement after D2H consumer index and both H2D
    // consumptions were confirmed. Validate guards, payload visibility and
    // ownership, and copy exactly four output bytes. Return 1 on success, 0 while pending,
    // and a negative value on irreversible ownership or integrity failure.
    int (*ReadRetiredVersion)(void *, MSG1_U8 result[4]);
};

struct MSG1_TRANSACTION {
    enum MSG1_STATE State;
    enum MSG1_REASON Reason;
    MSG1_U32 Version;
    MSG1_U64 StartMs, LastMs, LastIrq;
    MSG1_U8 ExpectedEpoch;
    struct MSG1_BINDING Binding;
    const struct MSG1_PORT *Port;
    void *Context;
};

// One zero-initialized transaction per fresh device/firmware lease. Serialize
// all calls on the transport lock, including timeout, DPC, D0 exit and cancel.
// On failed Begin while Idle, the port can release its unpublished reservation.
// No transaction memory, mapping or ID may be recycled after quarantine until
// bus mastering is stopped and outstanding DMA and IRQ/DPC are drained.
int Msg1Begin(struct MSG1_TRANSACTION *, const struct MSG1_BINDING *,
              const struct MSG1_PORT *, void *context, MSG1_U64 nowMs);

// Consume only a copy of a complete, synchronized slot of the control-completion
// ring under its consumer lock. The serial must be stamped by the device's
// acknowledged IRQ, after submission. Same serial may deliver ACK and completion.
// Return 1 when caller may commit this D2H consumer slot. 0 leaves slot intact,
// including a not-yet-visible DMA marker, for bounded retry through the caller.
int Msg1Receive(struct MSG1_TRANSACTION *, MSG1_U64 nowMs, MSG1_U64 irqSerial,
                const MSG1_U8 *slot, unsigned int bytes);

// Call from the bounded transport timer and after advancing the D2H read index.
void Msg1Progress(struct MSG1_TRANSACTION *, MSG1_U64 nowMs);
void Msg1Cancel(struct MSG1_TRANSACTION *);
#endif
