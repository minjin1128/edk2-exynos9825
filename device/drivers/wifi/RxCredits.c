// SPDX-License-Identifier: MIT
#include "RxCredits.h"

enum { CtrlSubmit = 0, DataSubmit = 1, CtrlComplete = 2, DataComplete = 4 };
enum { EventPost = 0x0d, EventComplete = 0x0e, DataPost = 0x11, DataDone = 0x12 };

static RADIO_U16 U16(const RADIO_U8 *p)
{
    return (RADIO_U16)(p[0] | ((RADIO_U16)p[1] << 8));
}
static RADIO_U32 U32(const RADIO_U8 *p)
{
    return U16(p) | ((RADIO_U32)U16(p + 2) << 16);
}
static void W16(RADIO_U8 *p, RADIO_U16 x)
{
    p[0] = (RADIO_U8)x;
    p[1] = (RADIO_U8)(x >> 8);
}
static void W32(RADIO_U8 *p, RADIO_U32 x)
{
    W16(p, (RADIO_U16)x);
    W16(p + 2, (RADIO_U16)(x >> 16));
}

static struct RX_BUFFER *Buffer(struct RX_POOL *p, unsigned n)
{
    return n < RxEventCount ? &p->Event[n] : &p->Data[n - RxEventCount];
}
static enum RX_STATUS Pin(struct RX_POOL *p, enum RX_STATUS status)
{
    if (p->Fault == RxOk) p->Fault = status;
    return p->Fault;
}

enum RX_STATUS RxCreditsInit(struct RX_POOL *p, RADIO_U64 run,
                             const struct RX_CONFIG *cfg, const struct RX_PORT *port)
{
    if (!p || p->Run || !run || !cfg || !port || !port->DomainOwns ||
        !port->Prepare || !port->Peek || !port->Publish || !port->Source ||
        !port->Copy || !port->Commit || !port->Deliver ||
        cfg->FwEventBudget < RxEventCount || cfg->RxPostDepth < 2 ||
        !cfg->FwRxBudget || !cfg->DataBytes || cfg->DataBytes > RxBufferBytes ||
        cfg->RxOffset >= cfg->DataBytes || cfg->DataBytes - cfg->RxOffset < 14 ||
        cfg->DataReserved > RxDataMax) return RxInvalid;
    unsigned count = cfg->FwRxBudget;
    if (count >= cfg->RxPostDepth) count = cfg->RxPostDepth - 1u;
    if (count > RxDataMax) count = RxDataMax;
    if (cfg->DataReserved < count) return RxInvalid;

    /* Validate all slots first. There are no device writes before every
       reservation is shown distinct and within the protected domain. */
    for (unsigned i=0; i<RxEventCount+count; ++i) {
        enum RX_KIND kind = i < RxEventCount ? RxEvent : RxData;
        RADIO_U32 addr = kind == RxEvent ? cfg->EventIova[i] : cfg->DataIova[i-RxEventCount];
        if (!addr || (addr & (RxBufferBytes-1)) || addr > 0xffffffffu - (RxBufferBytes-1) ||
            port->DomainOwns(port->Context,run,kind,addr) != 1) return RxInvalid;
        for (unsigned j=0; j<i; ++j) {
            RADIO_U32 prior = j < RxEventCount ? cfg->EventIova[j] : cfg->DataIova[j-RxEventCount];
            if (prior == addr) return RxInvalid;
        }
    }
    p->Port = *port;
    p->Run = run;
    p->DataTarget = (RADIO_U16)count;
    p->RxPostDepth = cfg->RxPostDepth;
    p->RxOffset = cfg->RxOffset;
    for (unsigned i=0; i<RxEventCount+count; ++i) {
        struct RX_BUFFER *b = Buffer(p,i);
        b->Iova = i < RxEventCount ? cfg->EventIova[i] : cfg->DataIova[i-RxEventCount];
        b->PostedBytes = i < RxEventCount ? RxBufferBytes : cfg->DataBytes;
    }
    return RxOk;
}

static enum RX_STATUS PreparePost(struct RX_POOL *p, unsigned index,
                                  const struct RX_POST_POSITION *pos, RADIO_U8 item[40])
{
    struct RX_BUFFER *b = Buffer(p,index);
    enum RX_KIND kind = index < RxEventCount ? RxEvent : RxData;
    struct RX_PORT *port = &p->Port;
    /* Preserve the reserved upper nibble and the full 23-bit unique
       serial. Five low bits select at most seventeen candidate slots. */
    if (p->NextSerial >= 0x7fffffu) return Pin(p,RxIdExhausted);
    RADIO_U32 id = 0x50000000u | (++p->NextSerial << RxBucketBits) | (index & RxBucketMask);
    item[0] = kind == RxEvent ? EventPost : DataPost;
    item[2] = pos->Phase;
    item[3] = pos->Epoch;
    W32(item + 4,id);
    W16(item + (kind == RxEvent ? 8 : 10), b->PostedBytes);
    W32(item + (kind == RxEvent ? 16 : 24), b->Iova);
    if (port->Prepare(port->Context,p->Run,kind,b->Iova,b->PostedBytes) != 1 ||
        port->DomainOwns(port->Context,p->Run,kind,b->Iova) != 1)
        return Pin(p,RxWrongOwner);
    b->Id = id;
    b->IrqAtPost = pos->IrqSerial;
    return RxOk;
}

static enum RX_STATUS Post(struct RX_POOL *p, unsigned index)
{
    struct RX_BUFFER *b = Buffer(p,index);
    enum RX_KIND kind = index < RxEventCount ? RxEvent : RxData;
    RADIO_U8 ring = kind == RxEvent ? CtrlSubmit : DataSubmit;
    struct RX_POST_POSITION pos = {0};
    struct RX_PORT *port = &p->Port;
    if (b->Owner != RxHost || port->DomainOwns(port->Context,p->Run,kind,b->Iova) != 1)
        return Pin(p,RxWrongOwner);
    int available = port->Peek(port->Context,p->Run,ring,&pos);
    if (available == 0) return RxRingFull;
    if (available != 1 || pos.Slot >= (kind == RxEvent ? 64u : p->RxPostDepth) ||
        (pos.Phase != 0 && pos.Phase != 0x80) || pos.Epoch >= 253)
        return Pin(p,RxWrongOwner);
    RADIO_U8 item[40] = {0};
    enum RX_STATUS status = PreparePost(p, index, &pos, item);
    if (status != RxOk) return status;
    b->Owner = RxPublishing;
    if (port->Publish(port->Context,p->Run,ring,&pos,item,kind == RxEvent ? 40 : 32) != 1)
        return Pin(p,RxAmbiguous);
    b->Owner = RxPosted;
    if (kind == RxEvent) ++p->PostedEvents;
    else ++p->PostedData;
    return RxOk;
}

#include "RxPrime.inc"

enum RX_STATUS RxCreditsFill(struct RX_POOL *p)
{
    if (!p || !p->Run) return RxInvalid;
    if (p->Fault != RxOk) return p->Fault;
    for (unsigned i=0; i<(unsigned)RxEventCount+p->DataTarget; ++i) {
        struct RX_BUFFER *b = Buffer(p,i);
        if (b->Owner == RxPosted) continue;
        enum RX_STATUS status = Post(p,i);
        if (status != RxOk) return status;
    }
    return RxOk;
}

int RxCreditsReady(const struct RX_POOL *p)
{
    if (!p || !p->Run || p->Fault != RxOk || p->PostedEvents != RxEventCount ||
        !p->DataTarget || p->PostedData != p->DataTarget) return 0;
    /* Liveness may change after a fault/reset without touching software counts. */
    return p->Port.DomainOwns(p->Port.Context,p->Run,RxEvent,p->Event[0].Iova) == 1 &&
           p->Port.DomainOwns(p->Port.Context,p->Run,RxData,p->Data[0].Iova) == 1;
}

enum RX_STATUS RxCreditsReceive(struct RX_POOL *p, const struct RX_RECEIPT *r,
                               const RADIO_U8 *s, RADIO_U16 bytes,
                               RADIO_U8 scratch[RxBufferBytes])
{
    if (!p || !p->Run || !r || !s || !bytes || !scratch) return RxInvalid;
    if (p->Fault != RxOk) return p->Fault;
    // Ring 4 is dedicated to data. A posted producer index can be visible
    // before the first word of its DMA slot. Authenticate the source, epoch
    // and XOR marker before interpreting the opcode on this ring.
    if (r->Ring != DataComplete && s[0] != EventComplete && s[0] != DataDone) return RxNotMine;
    enum RX_KIND kind = r->Ring == DataComplete || s[0] == DataDone ? RxData : RxEvent;
    if (!r->IrqSerial || r->ExpectedEpoch >= 253 ||
        r->Ring != (kind == RxEvent ? CtrlComplete : DataComplete) ||
        bytes != (kind == RxEvent ? 24 : 40)) return Pin(p,RxBadCompletion);
    struct RX_PORT *port = &p->Port;
    if (port->Source(port->Context,p->Run,r) != 1) return Pin(p,RxWrongOwner);
    RADIO_U32 checksum = 0;
    for (unsigned i=0; i<bytes; i+=4) checksum ^= U32(s+i);
    /* Caller retries under a finite deadline with this same attributed IRQ;
       an invisible slot does not transfer ownership or advance the consumer. */
    if (s[3] != r->ExpectedEpoch || checksum != 0) return RxMarkerPending;
    if (r->Ring == DataComplete && s[0] != DataDone) return Pin(p,RxBadCompletion);
    RADIO_U32 id = U32(s+4);
    unsigned index = id & RxBucketMask;
    unsigned end = (unsigned)RxEventCount + p->DataTarget;
    if (index >= end) return Pin(p,RxBadCompletion);
    while (index < end && Buffer(p,index)->Id != id) index += RxBucketCount;
    if (index >= end) return Pin(p,RxWrongOwner);
    if ((kind == RxEvent) != (index < RxEventCount)) return Pin(p,RxBadCompletion);
    struct RX_BUFFER *b = Buffer(p,index);
    if (b->Owner != RxPosted || id != b->Id || r->IrqSerial <= b->IrqAtPost ||
        port->DomainOwns(port->Context,p->Run,kind,b->Iova) != 1) return Pin(p,RxWrongOwner);
    struct RX_FRAME frame = {kind,id,0,0,s[1]};
    RADIO_U16 offset = p->RxOffset;
    if (U16(s+8) != 0) return Pin(p,RxBadCompletion);
    if (kind == RxEvent) {
        frame.Bytes = U16(s+12);
    } else {
        if (U16(s+12) != 0) return Pin(p,RxBadCompletion); /* no metadata posted */
        frame.Bytes = U16(s+14);
        if (U16(s+16)) offset = U16(s+16);
        frame.Flags = U16(s+18);
    }
    if (offset >= b->PostedBytes || !frame.Bytes || frame.Bytes > b->PostedBytes-offset)
        return Pin(p,RxBadCompletion);
    b->Owner = RxRetiring;
    if (port->Copy(port->Context,p->Run,kind,b->Iova,b->PostedBytes,offset,frame.Bytes,scratch) != 1 ||
        port->DomainOwns(port->Context,p->Run,kind,b->Iova) != 1 ||
        port->Commit(port->Context,p->Run,r) != 1) return Pin(p,RxAmbiguous);
    if (kind == RxEvent) { --p->PostedEvents; ++p->EventCompletions; }
    else { --p->PostedData; ++p->DataCompletions; }
    b->Owner = RxHost;
    port->Deliver(port->Context,p->Run,&frame,scratch);
    return Post(p,index);
}
