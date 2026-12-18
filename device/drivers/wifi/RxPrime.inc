// SPDX-License-Identifier: MIT
enum RX_STATUS RxCreditsPrime(struct RX_POOL *p, const struct RX_BATCH_PORT *batch)
{
    if (!p || !p->Run || !batch || !batch->Reserve || !batch->Stage || !batch->Commit)
        return RxInvalid;
    if (p->Fault != RxOk) return p->Fault;
    if (!p->DataTarget || p->DataTarget > RxDataMax || p->DataTarget >= p->RxPostDepth ||
        p->PostedData || p->InitialBatch.Staged) return RxInvalid;

    struct RX_BATCH_RECEIPT *record = &p->InitialBatch;
    record->Target = p->DataTarget;
    for (unsigned i = 0; i < RxEventCount; ++i) {
        if (p->Event[i].Owner == RxPosted) continue;
        enum RX_STATUS status = Post(p, i);
        if (status != RxOk) return status;
    }

    struct RX_POST_POSITION first = {0};
    int available = batch->Reserve(p->Port.Context, p->Run, p->DataTarget, &first);
    if (available == 0) return RxRingFull;
    if (available != 1 || first.Slot >= p->RxPostDepth || first.Epoch >= 253 ||
        (first.Phase != 0 && first.Phase != 0x80)) return Pin(p, RxWrongOwner);

    for (unsigned i = 0; i < p->DataTarget; ++i) {
        struct RX_BUFFER *b = &p->Data[i];
        if (b->Owner != RxHost || p->Port.DomainOwns(p->Port.Context,p->Run,RxData,b->Iova) != 1)
            return Pin(p, RxWrongOwner);
        struct RX_POST_POSITION pos = first;
        unsigned ordinal = first.Slot + i;
        if (ordinal >= p->RxPostDepth) {
            ordinal -= p->RxPostDepth;
            pos.Phase ^= 0x80;
        }
        pos.Slot = (RADIO_U16)ordinal;
        pos.Epoch = (RADIO_U8)((first.Epoch + i) % 253);
        RADIO_U8 item[40] = {0};
        enum RX_STATUS status = PreparePost(p, RxEventCount+i, &pos, item);
        if (status != RxOk) return status;
        if (batch->Stage(p->Port.Context, p->Run, pos.Slot, item) != 1)
            return Pin(p, RxWrongOwner);
        ++record->Staged;
    }

    // The producer is still unchanged. Exclude host reuse of every descriptor
    // before the single index write can transfer ownership to the endpoint.
    for (unsigned i = 0; i < p->DataTarget; ++i) p->Data[i].Owner = RxPublishing;
    RADIO_U64 irqAtPost = 0;
    if (batch->Commit(p->Port.Context, p->Run, &first, record, &irqAtPost) != 1) {
        if (record->ProducerAttempts) return Pin(p, RxAmbiguous);
        for (unsigned i = 0; i < p->DataTarget; ++i) p->Data[i].Owner = RxHost;
        return Pin(p, RxWrongOwner);
    }
    for (unsigned i = 0; i < p->DataTarget; ++i) {
        p->Data[i].IrqAtPost = irqAtPost;
        p->Data[i].Owner = RxPosted;
    }
    p->PostedData = p->DataTarget;
    record->Committed = p->DataTarget;
    return RxOk;
}
