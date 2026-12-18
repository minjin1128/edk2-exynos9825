// SPDX-License-Identifier: MIT
#include "ControlChannel.h"

static unsigned Advance(unsigned start, unsigned n, unsigned depth)
{
    return (start + n) % depth;
}

static unsigned Distance(unsigned start, unsigned end, unsigned depth)
{
    return (end + depth - start) % depth;
}

static int Fault(struct CONTROL_CHANNEL *c, enum CHANNEL_FAULT f)
{
    if (c->Fault == ChannelOk) c->Fault = f;
    Msg1Cancel(&c->Tx);
    return 0;
}

static int Owns(void *context, const struct MSG1_BINDING *b)
{
    struct CONTROL_CHANNEL *c = context;
    return c->Fault == ChannelOk && c->Io.Owns(c->Io.Context, c->Run, b) == 1;
}

static int Index(struct CONTROL_CHANNEL *c, uint32_t addr, unsigned depth, MSG1_U16 *v)
{
    if (c->Io.ReadIndex16(c->Io.Context, addr, v) != 1) return Fault(c, ChannelIo);
    return *v < depth || Fault(c, ChannelIndexRange);
}

static int Publish(void *context, const uint8_t *post, const uint8_t *request)
{
    struct CONTROL_CHANNEL *c = context;
    const struct CHANNEL_IO *io = &c->Io;
    unsigned depth = c->Submit.Depth;
    MSG1_U16 first = c->SubmitStart;
    MSG1_U16 next = (MSG1_U16)Advance(first, 1, depth);
    MSG1_U16 end = (MSG1_U16)Advance(first, 2, depth);
    if (!Owns(c, &c->Tx.Binding)) return Fault(c, ChannelStaleLease);
    if (io->PreparePayload(io->Context) != 1 ||
        io->PutSubmit(io->Context, first, post) != 1 ||
        io->PutSubmit(io->Context, next, request) != 1 ||
        io->Release(io->Context) != 1 ||
        io->WriteIndex16(io->Context, c->Submit.Producer, end) != 1 ||
        io->Release(io->Context) != 1 ||
        io->Doorbell(io->Context) != 1)
        return Fault(c, ChannelPublication);
    return 1;
}

static int Sample(struct CONTROL_CHANNEL *c)
{
    MSG1_U16 hp, hc, dp, dc;
    if (!Index(c, c->Submit.Producer, c->Submit.Depth, &hp) ||
        !Index(c, c->Submit.Consumer, c->Submit.Depth, &hc) ||
        !Index(c, c->Complete.Consumer, c->Complete.Depth, &dc) ||
        !Index(c, c->Complete.Producer, c->Complete.Depth, &dp)) return 0;

    unsigned h = Distance(c->SubmitStart, hc, c->Submit.Depth);
    unsigned d = Distance(c->CompletionStart, dp, c->Complete.Depth);
    if (hp != Advance(c->SubmitStart, 2, c->Submit.Depth) ||
        dc != Advance(c->CompletionStart, c->Committed, c->Complete.Depth) ||
        h > 2 || h < c->H2dSeen || d > 2 || d < c->D2hSeen)
        return Fault(c, ChannelForeignProgress);
    c->H2dSeen = h;
    c->D2hSeen = d;
    return 1;
}

static int Retired(void *context, uint8_t out[4])
{
    struct CONTROL_CHANNEL *c = context;
    if (!Sample(c)) return -1;
    if (c->Committed != 2 || c->H2dSeen != 2 || c->D2hSeen != 2) return 0;
    if (c->Io.Acquire(c->Io.Context) != 1 ||
        c->Io.VerifiedResult(c->Io.Context, out) != 1) {
        Fault(c, ChannelIo);
        return -1;
    }
    return 1;
}

static const struct MSG1_PORT Port = {Owns, Publish, Retired};

static int ValidLayout(const struct RING1_LAYOUT *l, const struct MSG1_BINDING *b)
{
    if (l->Status != Ring1Ready || !l->Token || !l->Shared || !l->RingInfo ||
        l->Token != b->Generation || (l->Flags & 0xff) != 7 ||
        (l->Flags & 0x600u) ||
        l->IndexStride != ((l->Flags & 0x100000u) ? 2u : 4u)) return 0;
    switch (l->Flags & 0x60000u) {
    case 0x20000u: if (b->Sync != Msg1SequenceMarker) return 0; break;
    case 0x40000u: if (b->Sync != Msg1XorMarker) return 0; break;
    case 0: if (b->Sync != Msg1OrderedProducer) return 0; break;
    default: return 0;
    }
    const struct RING1_COMMON_RING *h = &l->Ring[0], *d = &l->Ring[2];
    if (h->Depth != 64 || h->Depth != b->SubmitDepth || h->ItemBytes != MSG1_SUBMIT_BYTES ||
        d->Depth != 64 || d->ItemBytes != MSG1_COMPLETE_BYTES) return 0;
    uint32_t idx[] = {h->Producer, h->Consumer, d->Producer, d->Consumer};
    for (unsigned i = 0; i < 4; ++i) {
        if (!idx[i] || idx[i] % l->IndexStride) return 0;
        for (unsigned j = 0; j < i; ++j) if (idx[i] == idx[j]) return 0;
    }
    return 1;
}

int ChannelStart(struct CONTROL_CHANNEL *c, const struct CHANNEL_IO *io,
                 const struct RING1_LAYOUT *l, const struct MSG1_BINDING *b,
                 MSG1_U64 run, MSG1_U64 now)
{
    if (!c || c->Run || !run || !b || !l || !io || !io->Owns ||
        !io->ReadIndex16 || !io->WriteIndex16 || !io->PreparePayload ||
        !io->PutSubmit || !io->GetCompletion || !io->Release || !io->Acquire ||
        !io->Doorbell || !io->VerifiedResult || !ValidLayout(l, b)) return 0;

    c->Run = run;
    c->Io = *io;
    c->Submit = l->Ring[0];
    c->Complete = l->Ring[2];
    if (!Owns(c, b)) return Fault(c, ChannelStaleLease);
    MSG1_U16 hp, hc, dp, dc;
    if (!Index(c, c->Submit.Producer, c->Submit.Depth, &hp) ||
        !Index(c, c->Submit.Consumer, c->Submit.Depth, &hc) ||
        !Index(c, c->Complete.Producer, c->Complete.Depth, &dp) ||
        !Index(c, c->Complete.Consumer, c->Complete.Depth, &dc)) return 0;
    if (hp != hc || dp != dc || hp != b->FirstSlot)
        return Fault(c, ChannelForeignProgress);
    if (c->Io.Acquire(c->Io.Context) != 1) return Fault(c, ChannelIo);
    c->SubmitStart = hp;
    c->CompletionStart = dc;
    return Msg1Begin(&c->Tx, b, &Port, c, now);
}

void ChannelService(struct CONTROL_CHANNEL *c, MSG1_U64 run, MSG1_U64 irq, MSG1_U64 now)
{
    if (!c || !run || c->Run != run || c->Tx.State < Msg1AwaitAck ||
        c->Tx.State > Msg1AwaitRetire) return;
    Msg1Progress(&c->Tx, now);
    if (c->Tx.State != Msg1AwaitAck && c->Tx.State != Msg1AwaitCompletion) return;
    if (!irq || irq <= c->Tx.Binding.IrqAtStart || irq < c->Tx.LastIrq || !Sample(c)) return;
    // Never consume more than the two receipts of this single isolated request.
    while (c->Committed < c->D2hSeen) {
        uint8_t slot[MSG1_COMPLETE_BYTES];
        MSG1_U16 pos = (MSG1_U16)Advance(c->CompletionStart, c->Committed, c->Complete.Depth);
        if (c->Io.Acquire(c->Io.Context) != 1 || c->Io.GetCompletion(c->Io.Context, pos, slot) != 1) {
            Fault(c, ChannelIo);
            return;
        }
        if (!Msg1Receive(&c->Tx, now, irq, slot, sizeof(slot))) return;
        MSG1_U16 next = (MSG1_U16)Advance(pos, 1, c->Complete.Depth);
        if (c->Io.Release(c->Io.Context) != 1 ||
            c->Io.WriteIndex16(c->Io.Context, c->Complete.Consumer, next) != 1) {
            Fault(c, ChannelPublication);
            return;
        }
        ++c->Committed;
    }
    Msg1Progress(&c->Tx, now);
}
