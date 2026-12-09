/* SPDX-License-Identifier: MIT */
#include "Pin.h"

/* Exclusive resources cover precisely the shared mask word and W1C word, and the
 * firmware has yielded their access. The only bit this client changes is bit 0. */
static bool set_mask(const PinIo *io, bool masked)
{
    uint32_t prior = io->read(io->context, PinMask);
    if (prior == UINT32_MAX) return false;
    uint32_t next = masked ? (prior | 1u) : (prior & ~1u);
    if (next == prior) return true;
    io->write(io->context, PinMask, next);
    return io->read(io->context, PinMask) == next;
}

static bool pin_mode(const PinIo *io, PinSnapshot *s)
{
    s->con = io->read(io->context, PinCon);
    s->data = io->read(io->context, PinData);
    s->pull = io->read(io->context, PinPull);
    s->mask = io->read(io->context, PinMask);
    uint32_t trigger = io->read(io->context, PinTrigger);
    uint32_t pull = s->pull & 15u;
    return s->con != UINT32_MAX && s->data != UINT32_MAX && s->pull != UINT32_MAX &&
           s->mask != UINT32_MAX && (s->con & 15u) == 15u &&
           pull == 0 && (trigger & 15u) == 0;
}

static bool allowed(const PinState *s)
{
    return s->powered && s->connected && !s->clxMasked && s->consumerArmed && !s->fault;
}

static bool inhibit(PinState *s, const PinIo *io)
{
    s->fault = true;
    s->consumerArmed = false;
    (void)set_mask(io, true);
    return false;
}

static bool sync_mask(PinState *s, const PinIo *io)
{
    if (!allowed(s)) {
        if (set_mask(io, true)) return true;
        s->fault = true;
        s->consumerArmed = false;
        return false;
    }
    PinSnapshot snap;
    if (!pin_mode(io, &snap)) return inhibit(s, io);
    if (!(snap.mask & 1u)) return true;
    /* Samsung level EINT sequence: clear only this pending latch immediately
     * before unmask. A held LOW reasserts. This path only opens the physical line for an armed consumer. */
    io->write(io->context, PinPending, 1u);
    return set_mask(io, false) || inhibit(s, io);
}

bool PinStart(PinState *s, const PinIo *io, bool restore)
{
    PinSnapshot snap;
    if (s->powered || s->fault || s->generation == UINT64_MAX ||
        !pin_mode(io, &snap) || !(snap.mask & 1u)) return false;
    s->generation++;
    s->powered = true;
    s->consumerArmed = false;
    if (!restore) {
        s->connected = false;
        s->clxMasked = true;
    }
    return true;
}

bool PinStop(PinState *s, const PinIo *io)
{
    if (!s->powered) return true;
    s->consumerArmed = false;
    bool ok = set_mask(io, true);
    if (!ok) s->fault = true;
    s->powered = false;
    return ok;
}

bool PinConnect(PinState *s, const PinIo *io, bool enable)
{
    if (!s->powered || (enable && s->fault)) return false;
    s->connected = enable;
    s->clxMasked = !enable;
    return sync_mask(s, io);
}

bool PinClxMask(PinState *s, const PinIo *io, bool mask)
{
    if (!s->powered || (!mask && !s->connected)) return false;
    s->clxMasked = mask;
    return sync_mask(s, io);
}

bool PinSetGate(PinState *s, const PinIo *io, uint64_t gen, bool arm, bool fault)
{
    if (!s->powered || !gen || s->generation != gen || (arm && (fault || s->fault))) return false;
    if (fault) s->fault = true;
    s->consumerArmed = arm;
    return sync_mask(s, io);
}

bool PinReadState(PinState *s, const PinIo *io, uint64_t gen, PinSnapshot *snap)
{
    if (!s->powered || s->fault || (gen && s->generation != gen)) return false;
    if (!pin_mode(io, snap) || ((snap->mask & 1u) != (allowed(s) ? 0u : 1u)))
        return inhibit(s, io);
    return true;
}

bool PinReadInterrupt(PinState *s, const PinIo *io, bool *enabled, bool *pending)
{
    *enabled = *pending = false;
    if (!s->powered || !allowed(s)) return true;
    uint32_t mask = io->read(io->context, PinMask);
    uint32_t latch = io->read(io->context, PinPending);
    if (mask == UINT32_MAX || latch == UINT32_MAX || (mask & 1u))
        return inhibit(s, io);
    *enabled = !(mask & 1u);
    *pending = *enabled && (latch & 1u) != 0;
    return true;
}

bool PinClear(PinState *s, const PinIo *io)
{
    if (!s->powered || !s->connected) return false;
    /* GpioClx may finish a passive interrupt after the HID consumer disarms.
     * The D0 controller still owns GPA1.0. Confirm confinement before its
     * pending latch is serviced. A quarantined consumer stays masked when
     * GpioClx subsequently releases its own logical mask. */
    if (!s->consumerArmed || s->fault) {
        PinSnapshot snap;
        if (!pin_mode(io, &snap) || !(snap.mask & 1u)) return inhibit(s, io);
        uint32_t pending = io->read(io->context, PinPending);
        if (pending == UINT32_MAX) return inhibit(s, io);
        if (!(pending & 1u)) return true;
    }
    io->write(io->context, PinPending, 1u);
    /* A level still asserted may relatch immediately; do not require zero. */
    return io->read(io->context, PinPending) != UINT32_MAX || inhibit(s, io);
}
