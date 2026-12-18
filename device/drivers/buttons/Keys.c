/* SPDX-License-Identifier: MIT */
#include "Keys.h"

/* One GpioClx logical bank (pin 0) for each physical parent IRQ. */
typedef struct { unsigned group, pin; } Wire;
static const Wire wires[KeyCount] = {{1, 4}, {0, 3}, {0, 4}};

static bool field(const KeyIo *io, unsigned bank, KeyRegister reg,
                  uint32_t selection, uint32_t value)
{
    unsigned group = wires[bank].group;
    uint32_t old = io->read(io->context, group, reg);
    if (old == UINT32_MAX) return false;
    uint32_t next = (old & ~selection) | (value & selection);
    /* An all-ones mux readback cannot confirm which pins were changed. */
    if (reg == KeyMux && next == UINT32_MAX) return false;
    if (next == old) return true;
    io->write(io->context, group, reg, next);
    return io->read(io->context, group, reg) == next;
}

static bool setMask(const KeyIo *io, unsigned bank, bool mask)
{
    uint32_t bit = 1u << wires[bank].pin;
    return field(io, bank, KeyMask, bit, mask ? bit : 0);
}

static bool setNibble(const KeyIo *io, unsigned bank, KeyRegister reg, unsigned value)
{
    unsigned shift = 4 * wires[bank].pin;
    return field(io, bank, reg, 15u << shift, value << shift);
}

static bool clearLatch(const KeyIo *io, unsigned bank)
{
    /* W1C is never a read-modify-write. An asserted level may immediately relatch. */
    io->write(io->context, wires[bank].group, KeyPending, 1u << wires[bank].pin);
    return io->read(io->context, wires[bank].group, KeyPending) != UINT32_MAX;
}

static bool inhibit(KeyController *c, const KeyIo *io)
{
    c->fault = true;
    for (unsigned bank = 0; bank < KeyCount; ++bank)
        (void)setMask(io, bank, true);
    return false;
}

static bool configure(const KeyIo *io, unsigned bank, bool high, bool masked)
{
    return setMask(io, bank, true) &&
           setNibble(io, bank, KeyTrigger, high ? 1u : 0u) &&
           setNibble(io, bank, KeyMux, 15u) &&
           clearLatch(io, bank) && (masked || setMask(io, bank, false));
}

bool KeysStart(KeyController *c, const KeyIo *io, bool restore)
{
    if (c->powered || c->fault || (restore && !c->saved)) return false;
    unsigned mux[KeyCount], trigger[KeyCount];
    for (unsigned bank = 0; bank < KeyCount; ++bank) {
        const Wire wire = wires[bank];
        unsigned shift = 4 * wire.pin;
        uint32_t con = io->read(io->context, wire.group, KeyMux);
        if (con == UINT32_MAX) return false;
        mux[bank] = (con >> shift) & 15u;
        trigger[bank] = (io->read(io->context, wire.group, KeyTrigger) >> shift) & 15u;
        uint32_t mask = io->read(io->context, wire.group, KeyMask);
        if ((mux[bank] != 0u && mux[bank] != 15u) || trigger[bank] > 4u ||
            mask == UINT32_MAX || !(mask & (1u << wire.pin))) return false;
        if (restore && (mux[bank] != c->line[bank].originalMux ||
                        trigger[bank] != c->line[bank].originalTrigger)) return false;
    }
    c->powered = true;
    c->saved = false;
    for (unsigned bank = 0; bank < KeyCount; ++bank) {
        KeyLine *line = &c->line[bank];
        if (!restore) {
            *line = (KeyLine){.originalMux=mux[bank], .originalTrigger=trigger[bank], .masked=true};
        } else if (line->connected && !configure(io, bank, line->high, line->masked)) {
            return inhibit(c, io);
        }
    }
    return true;
}

static bool restoreLine(KeyController *c, const KeyIo *io, unsigned bank)
{
    KeyLine *line = &c->line[bank];
    return setMask(io, bank, true) &&
           setNibble(io, bank, KeyMux, line->originalMux) &&
           setNibble(io, bank, KeyTrigger, line->originalTrigger) &&
           clearLatch(io, bank);
}

bool KeysStop(KeyController *c, const KeyIo *io, bool save)
{
    if (!c->powered) return !c->fault;
    bool ok = true;
    for (unsigned bank = 0; bank < KeyCount; ++bank) {
        if (c->line[bank].connected && !restoreLine(c, io, bank)) ok = false;
    }
    if (!ok) (void)inhibit(c, io);
    c->powered = false;
    c->saved = save && !c->fault;
    return ok && !c->fault;
}

static bool ready(const KeyController *c, unsigned bank)
{
    return bank < KeyCount && c->powered && !c->fault;
}

bool KeyConnect(KeyController *c, const KeyIo *io, unsigned bank, bool high)
{
    if (!ready(c, bank) || c->line[bank].connected) return false;
    KeyLine *line = &c->line[bank];
    line->connected = true; /* Stop can restore even after partial programming. */
    if (!configure(io, bank, high, false)) return inhibit(c, io);
    line->masked = false;
    line->high = high;
    return true;
}

bool KeyDisconnect(KeyController *c, const KeyIo *io, unsigned bank)
{
    if (!ready(c, bank)) return false;
    if (!c->line[bank].connected) return true;
    if (!restoreLine(c, io, bank)) return inhibit(c, io);
    c->line[bank].connected = false;
    c->line[bank].masked = true;
    return true;
}

bool KeySetMask(KeyController *c, const KeyIo *io, unsigned bank, bool mask)
{
    if (!ready(c, bank) || !c->line[bank].connected) return false;
    if (!setMask(io, bank, mask)) return inhibit(c, io);
    c->line[bank].masked = mask;
    return true;
}

bool KeyConfigure(KeyController *c, const KeyIo *io, unsigned bank, bool high)
{
    if (!ready(c, bank) || !c->line[bank].connected) return false;
    if (!configure(io, bank, high, c->line[bank].masked)) return inhibit(c, io);
    c->line[bank].high = high;
    return true;
}

bool KeyStatus(KeyController *c, const KeyIo *io, unsigned bank, bool *enabled, bool *pending)
{
    *enabled = *pending = false;
    if (!ready(c, bank)) return false;
    Wire wire = wires[bank];
    uint32_t bit = 1u << wire.pin;
    uint32_t mask = io->read(io->context, wire.group, KeyMask);
    uint32_t latch = io->read(io->context, wire.group, KeyPending);
    bool masked = (mask & bit) != 0;
    bool expected = !c->line[bank].connected || c->line[bank].masked;
    if (mask == UINT32_MAX || latch == UINT32_MAX || masked != expected) return inhibit(c, io);
    *enabled = !masked;
    *pending = *enabled && (latch & bit) != 0;
    return true;
}

bool KeyClear(KeyController *c, const KeyIo *io, unsigned bank)
{
    if (!ready(c, bank) || !c->line[bank].connected) return false;
    return clearLatch(io, bank) || inhibit(c, io);
}
