// SPDX-License-Identifier: MIT
// Exynos9820 WlanMsg.c RxFill/H2dCommit: all descriptor stores precede one
// producer update and DB0. Keep the N976N private page map and existing gates.
static int RxBatchReserve(void *context, RADIO_U64 run, RADIO_U16 count,
                          struct RX_POST_POSITION *first)
{
    RADIO_SESSION *s = context;
    int available = RxPeek(context, run, 1, first);
    if (available != 1) return available;
    RX_LIVE *x = s->RxContext;
    if (!count || count > x->Pool.DataTarget || !TableIntact(s->Transport)) return -1;
    return count <= 511u - (x->Rput - x->Rgot);
}

static int RxBatchStage(void *context, RADIO_U64 run, RADIO_U16 slot, const RADIO_U8 item[32])
{
    RADIO_SESSION *s = context;
    if (slot >= 512 || !RadioRingOwns(context, run)) return 0;
    CTRL_TRANSPORT *t = s->Transport;
    ULONG address = t->R.Domain->Plan.Control.RingIova[1] + slot * 32u;
    PULONG dest = (PULONG)PayloadAt(t, address, 32);
    if (!dest) return 0;
    ULONG words[8];
    RtlCopyMemory(words, item, sizeof(words));
    WRITE_REGISTER_BUFFER_ULONG(dest, words, 8);
    return 1;
}

static int RxBatchCommit(void *context, RADIO_U64 run, const struct RX_POST_POSITION *first,
                         struct RX_BATCH_RECEIPT *record, RADIO_U64 *irqAtPost)
{
    RADIO_SESSION *s = context;
    CTRL_TRANSPORT *t = s->Transport;
    struct RX_POST_POSITION now;
    if (record->Staged != record->Target ||
        RxBatchReserve(context, run, (RADIO_U16)record->Target, &now) != 1 ||
        now.Slot != first->Slot || now.Phase != first->Phase || now.Epoch != first->Epoch ||
        !ChBarrier(t)) return 0;
    *irqAtPost = now.IrqSerial;
    USHORT next = (USHORT)((first->Slot + record->Target) % 512u);
    ++record->ProducerAttempts;
    if (!Set16(t, t->Layout.Ring[1].Producer, next, CtrlMaster) || !ChBarrier(t)) return 0;
    ++record->DoorbellAttempts;
    if (!ChDoorbell(t)) return 0;
    RX_LIVE *x = s->RxContext;
    x->Rput += record->Target;
    return 1;
}

static const struct RX_BATCH_PORT RxInitialData = { RxBatchReserve, RxBatchStage, RxBatchCommit };
