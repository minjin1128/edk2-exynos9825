// SPDX-License-Identifier: MIT
#include "Msg1.h"

// bcmmsgbuf.h (N976N KOR12 bcmdhd_101_16), native little-endian wire layout.
// Fixed offset encoding avoids compiler packing or unaligned DMA access.
enum { Request = 0x09, Ack = 0x0a, Post = 0x0b, Completion = 0x0c,
       GetVersion = 1, RequestId = 0xfffe, EpochModulo = 253 };

static MSG1_U16 Read16(const MSG1_U8 *p)
{
    return (MSG1_U16)(p[0] | ((MSG1_U16)p[1] << 8));
}

static MSG1_U32 Read32(const MSG1_U8 *p)
{
    return (MSG1_U32)Read16(p) | ((MSG1_U32)Read16(p + 2) << 16);
}

static void Write16(MSG1_U8 *p, MSG1_U16 value)
{
    p[0] = (MSG1_U8)value;
    p[1] = (MSG1_U8)(value >> 8);
}

static void Write32(MSG1_U8 *p, MSG1_U32 value)
{
    Write16(p, (MSG1_U16)value);
    Write16(p + 2, (MSG1_U16)(value >> 16));
}

static MSG1_U8 NextEpoch(MSG1_U8 epoch)
{
    return (MSG1_U8)((epoch + 1u) % EpochModulo);
}

static int BindingValid(const struct MSG1_BINDING *b)
{
    return b->Generation && b->IrqAtStart != (MSG1_U64)-1 &&
           b->PrivateIovaBase && (b->PrivateIovaBase & 0xfffu) == 0 &&
           b->PrivateBytes == MSG1_ARENA_BYTES &&
           b->PrivateIovaBase <= (MSG1_U32)-1 - (MSG1_ARENA_BYTES - 1u) &&
           b->PostedBufferId && b->PostedBufferId != RequestId &&
           b->PostedBufferId != 0xface && b->PostedBufferId != (MSG1_U32)-1 &&
           b->TransactionId && (b->SubmitDepth == 64 || b->SubmitDepth == 128) &&
           b->FirstSlot < b->SubmitDepth &&
           (b->FirstPhase == 0 || b->FirstPhase == 0x80) &&
           b->SubmitEpoch < EpochModulo && b->CompleteEpoch < EpochModulo &&
           b->Sync >= Msg1SequenceMarker && b->Sync <= Msg1OrderedProducer;
}

static int Quarantine(struct MSG1_TRANSACTION *t, enum MSG1_REASON why)
{
    t->Reason = why;
    t->State = Msg1Quarantined;
    return 0;
}

int Msg1Begin(struct MSG1_TRANSACTION *t, const struct MSG1_BINDING *b,
              const struct MSG1_PORT *port, void *context, MSG1_U64 nowMs)
{
    MSG1_U8 post[MSG1_SUBMIT_BYTES] = { 0 }, request[MSG1_SUBMIT_BYTES] = { 0 };
    if (!t || t->State != Msg1Idle || !b || !port || !port->Owns ||
        !port->Publish || !port->ReadRetiredVersion || !BindingValid(b) ||
        port->Owns(context, b) != 1)
        return 0;

    post[0] = Post;
    post[2] = b->FirstPhase;
    post[3] = b->SubmitEpoch;
    Write32(post + 4, b->PostedBufferId);
    Write16(post + 8, MSG1_CREDIT_RESPONSE_BYTES);
    Write32(post + 16, b->PrivateIovaBase + MSG1_RESPONSE_OFFSET);

    request[0] = Request;
    request[2] = post[2];
    if (b->FirstSlot + 1u == b->SubmitDepth)
        request[2] ^= 0x80;
    request[3] = NextEpoch(post[3]);
    Write32(request + 4, RequestId);
    Write32(request + 8, GetVersion);
    Write16(request + 12, b->TransactionId);
    Write16(request + 14, 4);
    Write16(request + 16, 4);
    Write32(request + 24, b->PrivateIovaBase + MSG1_INPUT_OFFSET);

    t->Binding = *b;
    t->Port = port;
    t->Context = context;
    t->StartMs = t->LastMs = nowMs;
    t->LastIrq = b->IrqAtStart;
    t->ExpectedEpoch = b->CompleteEpoch;
    t->State = Msg1AwaitAck;
    if (port->Publish(context, post, request) != 1)
        return Quarantine(t, Msg1PublishUncertain);
    return 1;
}

static int StillActive(struct MSG1_TRANSACTION *t, MSG1_U64 nowMs)
{
    if (!t || t->State < Msg1AwaitAck || t->State > Msg1AwaitRetire)
        return 0;
    if (nowMs < t->LastMs || nowMs - t->StartMs >= MSG1_DEADLINE_MS)
        return Quarantine(t, Msg1Timeout);
    t->LastMs = nowMs;
    if (t->Port->Owns(t->Context, &t->Binding) != 1)
        return Quarantine(t, Msg1LostLease);
    return 1;
}

static int Visible(const struct MSG1_TRANSACTION *t, const MSG1_U8 *s)
{
    MSG1_U32 sum = 0;
    unsigned int pos;
    if (t->Binding.Sync == Msg1SequenceMarker)
        return Read32(s + 20) == t->ExpectedEpoch;
    if (t->Binding.Sync == Msg1OrderedProducer)
        return 1;
    for (pos = 0; pos < MSG1_COMPLETE_BYTES; pos += 4)
        sum ^= Read32(s + pos);
    return s[3] == t->ExpectedEpoch && sum == 0;
}

int Msg1Receive(struct MSG1_TRANSACTION *t, MSG1_U64 nowMs, MSG1_U64 irqSerial,
                const MSG1_U8 *s, unsigned int bytes)
{
    if (!StillActive(t, nowMs))
        return 0;
    if (!s || bytes != MSG1_COMPLETE_BYTES)
        return Quarantine(t, Msg1BadReceipt);
    if (irqSerial <= t->Binding.IrqAtStart || irqSerial < t->LastIrq)
        return 0;
    if (!Visible(t, s))
        return 0;
    // The control-completion ring is selected by ChannelService and ChGet.
    // BCM4375 reports flow_ring_id=1 on a successful GET_VERSION completion.
    // In this protocol the ioctl result is correlated by its own IDs below.
    if (s[1] != 0 || Read16(s + 8) != 0 ||
        (s[0] == Ack && Read16(s + 10) != 0))
        return Quarantine(t, Msg1BadReceipt);
    if (t->State == Msg1AwaitAck && s[0] == Ack &&
        Read32(s + 4) == RequestId && Read32(s + 12) == GetVersion) {
        t->State = Msg1AwaitCompletion;
    } else if (t->State == Msg1AwaitCompletion && s[0] == Completion &&
               Read32(s + 4) == t->Binding.PostedBufferId &&
               Read16(s + 12) == 4 && Read16(s + 14) == t->Binding.TransactionId &&
               Read32(s + 16) == GetVersion) {
        t->State = Msg1AwaitRetire;
    } else {
        return Quarantine(t, Msg1BadReceipt);
    }
    t->ExpectedEpoch = NextEpoch(t->ExpectedEpoch);
    t->LastIrq = irqSerial;
    return 1;
}

void Msg1Progress(struct MSG1_TRANSACTION *t, MSG1_U64 nowMs)
{
    MSG1_U8 out[4] = { 0 };
    MSG1_U32 version;
    int retired;
    if (!StillActive(t, nowMs) || t->State != Msg1AwaitRetire)
        return;
    retired = t->Port->ReadRetiredVersion(t->Context, out);
    if (retired == 0)
        return;
    if (retired != 1) {
        Quarantine(t, Msg1LostLease);
        return;
    }
    version = Read32(out);
    if (version != 1 && version != 2) {
        Quarantine(t, Msg1BadVersion);
        return;
    }
    t->Version = version;
    t->State = Msg1Complete;
}

void Msg1Cancel(struct MSG1_TRANSACTION *t)
{
    if (t && t->State >= Msg1AwaitAck && t->State <= Msg1AwaitRetire)
        Quarantine(t, Msg1Canceled);
}
