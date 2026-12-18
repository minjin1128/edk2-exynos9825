// SPDX-License-Identifier: MIT
#include "RingCtl.h"

enum { RctlRequest = 9, RctlAckType = 10, RctlPost = 11, RctlCompletion = 12,
       RctlRequestId = 0xfffe, RctlEpochs = 253 };

static MSG1_U16 Le16(const MSG1_U8 *p)
{
    return (MSG1_U16)(p[0] | (p[1] << 8));
}

static MSG1_U32 Le32(const MSG1_U8 *p)
{
    return (MSG1_U32)Le16(p) | ((MSG1_U32)Le16(p + 2) << 16);
}

static void Put16(MSG1_U8 *p, MSG1_U16 value)
{
    p[0] = (MSG1_U8)value;
    p[1] = (MSG1_U8)(value >> 8);
}

static void Put32(MSG1_U8 *p, MSG1_U32 value)
{
    Put16(p, (MSG1_U16)value);
    Put16(p + 2, (MSG1_U16)(value >> 16));
}

static int ValidTx(const struct RCTL_TX *tx)
{
    return tx && tx->Transaction && tx->ResponseId && tx->ResponseId != RctlRequestId &&
           tx->ResponseId != 0xface && tx->ResponseId != (MSG1_U32)-1 &&
           tx->InputBytes <= RctlMaxInput && tx->OutputBytes <= RctlMaxOutput;
}

static MSG1_U16 BufferLength(const struct RCTL_TX *tx)
{
    return tx->InputBytes > tx->OutputBytes ? tx->InputBytes : tx->OutputBytes;
}

int RingCtlEncode(const struct RCTL_TX *tx, const struct MSG1_BINDING *b,
                  MSG1_U8 post[MSG1_SUBMIT_BYTES], MSG1_U8 request[MSG1_SUBMIT_BYTES])
{
    unsigned i;
    MSG1_U16 length;
    if (!ValidTx(tx) || !b || !post || !request || post == request ||
        !b->Generation || b->TransactionId != tx->Transaction || b->PostedBufferId != tx->ResponseId ||
        !b->PrivateIovaBase || (b->PrivateIovaBase & 0xfff) || b->PrivateBytes != MSG1_ARENA_BYTES ||
        b->PrivateIovaBase > (MSG1_U32)-1 - (MSG1_ARENA_BYTES - 1) ||
        (b->SubmitDepth != 64 && b->SubmitDepth != 128) || b->FirstSlot >= b->SubmitDepth ||
        (b->FirstPhase != 0 && b->FirstPhase != 0x80) || b->SubmitEpoch >= RctlEpochs)
        return 0;
    length = BufferLength(tx);
    for (i = 0; i < MSG1_SUBMIT_BYTES; ++i)
        post[i] = request[i] = 0;
    post[0] = RctlPost;
    post[2] = b->FirstPhase;
    post[3] = b->SubmitEpoch;
    Put32(post + 4, tx->ResponseId);
    Put16(post + 8, MSG1_CREDIT_RESPONSE_BYTES);
    Put32(post + 16, b->PrivateIovaBase + MSG1_RESPONSE_OFFSET);
    request[0] = RctlRequest;
    request[2] = (MSG1_U8)(b->FirstPhase ^ (b->FirstSlot + 1 == b->SubmitDepth ? 0x80 : 0));
    request[3] = (MSG1_U8)((b->SubmitEpoch + 1) % RctlEpochs);
    Put32(request + 4, RctlRequestId);
    Put32(request + 8, tx->Command);
    Put16(request + 12, tx->Transaction);
    Put16(request + 14, length > RctlMaxInput ? RctlMaxInput : length);
    Put16(request + 16, length);
    Put32(request + 24, b->PrivateIovaBase + MSG1_INPUT_OFFSET);
    return 1;
}

int RingCtlReceive(const struct RCTL_TX *tx, enum MSG1_SYNC sync, MSG1_U8 epoch, int haveAck,
                   const MSG1_U8 s[MSG1_COMPLETE_BYTES], MSG1_U16 *bytes, int *fwStatus)
{
    unsigned i;
    MSG1_U32 checksum = 0;
    MSG1_U16 n, status;
    if (!ValidTx(tx) || !s || !bytes || !fwStatus || epoch >= RctlEpochs ||
        (haveAck != 0 && haveAck != 1) || sync < Msg1SequenceMarker || sync > Msg1OrderedProducer)
        return RctlBad;
    if (sync == Msg1SequenceMarker && Le32(s + 20) != epoch)
        return RctlPending;
    if (sync == Msg1XorMarker) {
        for (i = 0; i < MSG1_COMPLETE_BYTES; i += 4)
            checksum ^= Le32(s + i);
        if (checksum || s[3] != epoch)
            return RctlPending;
    }
    if (s[1] != 0)
        return RctlBad;
    status = Le16(s + 8);
    if (!haveAck)
        return s[0] == RctlAckType && !status && Le16(s + 10) == 0 &&
               Le32(s + 4) == RctlRequestId && Le32(s + 12) == tx->Command ? RctlAck : RctlBad;
    n = Le16(s + 12);
    if (s[0] != RctlCompletion || Le32(s + 4) != tx->ResponseId ||
        Le16(s + 14) != tx->Transaction || Le32(s + 16) != tx->Command || n > BufferLength(tx))
        return RctlBad;
    *bytes = n;
    *fwStatus = status < 0x8000 ? (int)status : (int)status - 0x10000;
    return RctlDone;
}
