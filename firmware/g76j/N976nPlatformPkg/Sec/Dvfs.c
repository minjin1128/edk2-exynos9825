/* SPDX-License-Identifier: MIT */
#include "Dvfs.h"

enum { FrameworkBytes = 188, MaxChannels = 32 };

static bool bounded(uint32_t offset, uint32_t bytes)
{
    return (offset & 3u) == 0 && bytes <= DvfsSramBytes &&
           offset <= DvfsSramBytes - bytes;
}

static bool read_channel(DvfsReadWord read, void *ctx, uint32_t base,
                         DvfsChannel *channel)
{
    return read(ctx, base + 12, &channel->type) &&
           read(ctx, base + 52, &channel->slots) &&
           read(ctx, base + 56, &channel->element_bytes) &&
           read(ctx, base + 68, &channel->polling);
}

DvfsStatus DvfsDescribeApTable(DvfsReadWord read, void *ctx,
    uint32_t base, uint32_t count, DvfsTopology *result)
{
    if (!result) return DvfsBadInput;
    *result = (DvfsTopology){0};
    if (!read || !count || count > DvfsMaxApChannels ||
        !bounded(base, count * DvfsDescriptorBytes)) return DvfsBadLayout;
    DvfsTopology data = {.ap_count = count};
    uint32_t seen = 0;
    for (uint32_t i = 0; i < count; ++i) {
        uint32_t at = base + i * DvfsDescriptorBytes, id, mask;
        if (!read(ctx, at, &id) || id >= DvfsMaxApChannels ||
            (seen & (1u << id)) || !read(ctx, at + 4, &mask) ||
            mask != (1u << id)) return DvfsBadLayout;
        seen |= mask;
        if (id == DvfsRateChannel || id == DvfsMifNotifyChannel) {
            DvfsChannel *channel = id == DvfsRateChannel ? &data.rate : &data.mif_notify;
            if (!read_channel(read, ctx, at, channel)) return DvfsBadLayout;
        }
    }
    uint32_t required = (1u << DvfsRateChannel) | (1u << DvfsMifNotifyChannel);
    if ((seen & required) != required) return DvfsMissingChannel;
    /* The observed HXJ2 profile is a polling QUEUE and a notification BUFFER.
     * Do not infer write eligibility from matching descriptor geometry. */
    if (data.rate.type != 1 || data.rate.polling != 1 ||
        data.rate.element_bytes != 16 || data.rate.slots < 2 || data.rate.slots > 64 ||
        data.mif_notify.type != 2 || data.mif_notify.polling != 0 ||
        data.mif_notify.element_bytes != 16 || data.mif_notify.slots != 1)
        return DvfsWrongChannelType;
    *result = data;
    return DvfsOk;
}

typedef struct { uint32_t base, total, ap; } TableLocation;

static bool read_location(DvfsReadWord read, void *ctx, TableLocation *t)
{
    if (!read(ctx, DvfsFramework + 8, &t->base) ||
        !read(ctx, DvfsFramework + 12, &t->total) ||
        !read(ctx, DvfsFramework + 24, &t->ap) ||
        !t->total || t->total > MaxChannels || !t->ap ||
        t->ap > t->total || t->ap > DvfsMaxApChannels) return false;
    uint32_t bytes = t->total * DvfsDescriptorBytes;
    return bounded(t->base, bytes) &&
           (t->base >= DvfsFramework + FrameworkBytes || t->base + bytes <= DvfsFramework);
}

static bool same_location(TableLocation a, TableLocation b)
{
    return a.base == b.base && a.total == b.total && a.ap == b.ap;
}

static bool same_channel(DvfsChannel a, DvfsChannel b)
{
    return a.type == b.type && a.slots == b.slots &&
           a.element_bytes == b.element_bytes && a.polling == b.polling;
}

DvfsStatus DvfsObserveSram(DvfsReadWord read, void *ctx, DvfsTopology *result)
{
    if (!result) return DvfsBadInput;
    *result = (DvfsTopology){0};
    TableLocation start, next;
    if (!read || !read_location(read, ctx, &start)) return DvfsBadLayout;
    DvfsTopology first, second;
    DvfsStatus status = DvfsDescribeApTable(read, ctx, start.base, start.ap, &first);
    if (status != DvfsOk) return status;
    if (!read_location(read, ctx, &next) || !same_location(start, next))
        return DvfsUnstable;
    status = DvfsDescribeApTable(read, ctx, start.base, start.ap, &second);
    if (status != DvfsOk || !read_location(read, ctx, &next) ||
        !same_location(start, next) || !same_channel(first.rate, second.rate) ||
        !same_channel(first.mif_notify, second.mif_notify)) return DvfsUnstable;
    *result = second;
    return DvfsOk;
}

DvfsStatus DvfsMakeGet(uint32_t seq, DvfsMessage *request)
{
    if (!request) return DvfsBadInput;
    /* An invalid result must not look like FREQ_REQ (opcode zero). */
    *request = (DvfsMessage){UINT32_MAX, {0, 0, UINT32_MAX, 0}};
    if (!seq || seq > 63) return DvfsBadInput;
    *request = (DvfsMessage){DvfsRateChannel, {DvfsCpuCl0 | (seq << 16), 0, 1, 0}};
    return DvfsOk;
}

DvfsStatus DvfsCheckGet(const DvfsMessage *reply, uint32_t seq,
    uint32_t pll, uint32_t *confirmed)
{
    /* Supported policy0 frequencies from the N976N TWRP boot, not all
     * nineteen raw FVMap rows. A fresh valid PLL result is an input. */
    static const uint32_t rates[] = {442000,546000,650000,806000,949000,1053000,
        1157000,1300000,1456000,1586000,1742000,1846000,1950000};
    if (!confirmed) return DvfsBadInput;
    *confirmed = 0;
    if (!reply || !seq || seq > 63 || reply->channel != DvfsRateChannel)
        return DvfsBadInput;
    if (((reply->words[0] >> 16) & 63u) != seq) return DvfsWrongSequence;
    uint32_t rate = reply->words[1];
    if (!rate || !pll) return DvfsNoRate;
    for (unsigned i = 0; i < sizeof rates / sizeof rates[0]; ++i) {
        if (rates[i] != rate) continue;
        if (pll != rate) return DvfsPllMismatch;
        *confirmed = rate;
        return DvfsOk;
    }
    return DvfsUnsupportedRate;
}
