// SPDX-License-Identifier: MIT
#include "ScanCommon.h"

static unsigned Delta(RADIO_U16 start, RADIO_U16 end) { return (end + 64u - start) % 64u; }
static RADIO_U16 Slot(RADIO_U64 n) { return (RADIO_U16)(n % 64u); }
static RADIO_U8 Epoch(RADIO_U64 n) { return (RADIO_U8)((n + 1u) % 253u); }
static int Fault(struct SCAN_COMMON *c)
{
    if (c) c->Fault = 1;
    return ScanBad;
}
int ScanCommonInit(struct SCAN_COMMON *c, RADIO_U64 run)
{
    if (!c || c->Run || !run) return ScanBad;
    /* Version exchanged and retired exactly one post/request/ack/result. */
    c->Run = run;
    c->Hput = c->Hgot = c->Dgot = c->Dvisible = 2;
    return ScanOk;
}
int ScanPosition(struct SCAN_COMMON *c, RADIO_U16 hp, RADIO_U16 hc, unsigned count,
                 RADIO_U64 serial, struct RX_POST_POSITION *pos)
{
    if (!c || !c->Run || c->Fault || !pos || count > 2 || hp >= 64 || hc >= 64 ||
        hp != Slot(c->Hput) || c->Hgot > c->Hput || c->Hput - c->Hgot >= 64 ||
        c->Hput > (RADIO_U64)-1 - 64u) return Fault(c);
    unsigned consumed = Delta(Slot(c->Hgot),hc);
    if (consumed > c->Hput - c->Hgot) return Fault(c);
    c->Hgot += consumed;
    if (c->Hput - c->Hgot + count >= 64) return ScanWait;
    pos->Slot = hp;
    pos->Phase = (RADIO_U8)((c->Hput / 64u) % 2u ? 0 : 0x80u);
    pos->Epoch = Epoch(c->Hput);
    pos->IrqSerial = serial;
    return ScanOk;
}

int ScanPublished(struct SCAN_COMMON *c, const struct RX_POST_POSITION *p, unsigned count)
{
    if (!c || c->Fault || !c->Run || !p || (count != 1 && count != 2) ||
        p->Slot != Slot(c->Hput) || p->Phase != ((c->Hput / 64u) % 2u ? 0u : 0x80u) ||
        p->Epoch != Epoch(c->Hput) || c->Hput < c->Hgot || c->Hput - c->Hgot + count >= 64 ||
        c->Hput > (RADIO_U64)-1 - count) return Fault(c);
    c->Hput += count;
    return ScanOk;
}

int ScanIrqWindow(struct SCAN_COMMON *c, RADIO_U64 serial, RADIO_U16 atIrq,
                  RADIO_U16 producer, RADIO_U16 consumer)
{
    if (!c || c->Fault || !c->Run || consumer != Slot(c->Dgot) ||
        atIrq >= 64 || producer >= 64 || serial < c->Irq ||
        c->Dgot > (RADIO_U64)-1 - 64u) return Fault(c);
    RADIO_U64 written = c->Dgot + Delta(consumer,producer);
    if (written < c->Dvisible) return Fault(c);
    if (serial == 0) return ScanWait;
    if (serial == c->Irq)
        return atIrq == Slot(c->Dvisible) ? ScanOk : Fault(c);
    RADIO_U64 visible = c->Dgot + Delta(consumer,atIrq);
    if (visible < c->Dvisible || visible > written) return Fault(c);
    c->Irq = serial;
    c->Dvisible = visible;
    return ScanOk;
}

int ScanBeginIoctl(struct SCAN_COMMON *c, const struct RCTL_TX *tx, RADIO_U64 serial)
{
    if (!c || !tx || c->Fault || !c->Run || c->Active || serial < c->Irq ||
        c->Hput > (RADIO_U64)-1 - 2u) return Fault(c);
    c->Active = 1;
    c->HaveAck = c->HaveDone = 0;
    c->Bytes = 0;
    c->Status = 0;
    c->Tx = *tx;
    c->IrqAtSubmit = serial;
    c->TxEnd = c->Hput + 2u;
    return ScanOk;
}

static int Visible(const RADIO_U8 *slot, RADIO_U8 epoch)
{
    RADIO_U8 part[4] = {0};
    for (unsigned i = 0; i < 24; i++) part[i % 4] ^= slot[i];
    return slot[3] == epoch && !(part[0] | part[1] | part[2] | part[3]);
}

int ScanService(struct SCAN_COMMON *c, const struct SCAN_SLOTS *io, struct RX_POOL *rx,
                RADIO_U8 scratch[RxBufferBytes])
{
    return ScanServiceWithRoom(c,io,rx,scratch,0);
}

int ScanServiceWithRoom(struct SCAN_COMMON *c, const struct SCAN_SLOTS *io, struct RX_POOL *rx,
                        RADIO_U8 scratch[RxBufferBytes], int (*room)(void *,RADIO_U64,int))
{
    if (!c || c->Fault || !c->Run || !io || !io->Owns || !io->Get || !io->Commit ||
        io->Owns(io->Context,c->Run) != 1) return Fault(c);
    /* Consume only the prefix known to be published when IRQ was attributed.
       Timer retries may reveal its XOR marker, never a further physical slot. */
    while (c->Dgot < c->Dvisible) {
        RADIO_U16 slot = Slot(c->Dgot);
        RADIO_U8 epoch = Epoch(c->Dgot), item[24];
        if (io->Owns(io->Context,c->Run) != 1 || io->Get(io->Context,c->Run,slot,item) != 1)
            return Fault(c);
        if (!Visible(item,epoch)) return ScanWait;
        if ((item[0]==4 || item[0]==6) && io->FlowReceive && io->FlowContext) {
            struct RX_RECEIPT r={c->Irq,slot,2,epoch};
            int rc=io->FlowReceive(io->FlowContext,c->Run,&r,item);
            if (rc==ScanWait) return ScanWait;
            if (rc!=ScanOk) return Fault(c);
        } else if (item[0] == 0x0e) {
            if (!rx || !scratch || rx->Run != c->Run || rx->Fault != RxOk) return Fault(c);
            struct RX_RECEIPT receipt = {c->Irq,slot,2,epoch};
            int allowed = room ? room(io->Context,c->Run,1) : 1;
            if (allowed==0) return ScanWait;
            if (allowed!=1) return Fault(c);
            RADIO_U32 before = rx->EventCompletions;
            enum RX_STATUS r = RxCreditsReceive(rx,&receipt,item,24,scratch);
            /* POST may report a full submission ring after payload delivery
               and D2H consumption. The credit is then host-owned; RxCreditsFill
               retries it. No second D2H write or duplicate Deliver is allowed. */
            if (r == RxMarkerPending && rx->EventCompletions == before) return ScanWait;
            if ((r != RxOk && r != RxRingFull) || rx->Fault != RxOk ||
                rx->EventCompletions != before + 1u) return Fault(c);
        } else {
            if (!c->Active || c->HaveDone || c->Irq <= c->IrqAtSubmit) return Fault(c);
            RADIO_U16 bytes = 0;
            int status = 0;
            int r = RingCtlReceive(&c->Tx,Msg1XorMarker,epoch,c->HaveAck != 0,item,&bytes,&status);
            if (r != (c->HaveAck ? RctlDone : RctlAck) ||
                io->Owns(io->Context,c->Run) != 1 || io->Commit(io->Context,c->Run,slot) != 1)
                return Fault(c);
            if (c->HaveAck) {
                c->HaveDone = 1;
                c->Bytes = bytes;
                c->Status = status;
            } else c->HaveAck = 1;
        }
        ++c->Dgot;
    }
    return ScanOk;
}

int ScanIoctlRetired(const struct SCAN_COMMON *c)
{
    return c && !c->Fault && c->Active && c->HaveAck && c->HaveDone &&
        c->Hgot >= c->TxEnd && c->Hput >= c->TxEnd;
}

int ScanRetireIoctl(struct SCAN_COMMON *c)
{
    if (!ScanIoctlRetired(c)) return Fault(c);
    c->Active = 0;
    return ScanOk;
}
