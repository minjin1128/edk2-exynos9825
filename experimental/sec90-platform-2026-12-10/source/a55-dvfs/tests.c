/* SPDX-License-Identifier: MIT */
#include "Dvfs.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

enum { Table = 0x7200, Count = 3 };
typedef struct {
    uint32_t words[DvfsSramBytes / 4], reads, fault_at, change_on_read, change_offset;
} Fixture;
static Fixture f;

static void descriptor(unsigned i, uint32_t id, bool notify)
{
    uint32_t *d = &f.words[(Table + i * DvfsDescriptorBytes) / 4];
    d[0] = id; d[1] = 1u << id; d[3] = notify ? 2 : 1;
    d[13] = notify ? 1 : 15; d[14] = 16; d[17] = !notify;
    /* Poison every queue pointer. A passive inspector must not follow one. */
    d[4] = d[5] = d[6] = d[10] = d[11] = d[12] = UINT32_MAX;
}
static void reset(void)
{
    memset(&f, 0, sizeof f);
    f.words[DvfsFramework / 4 + 2] = Table;
    f.words[DvfsFramework / 4 + 3] = Count;
    f.words[DvfsFramework / 4 + 6] = Count;
    descriptor(0, 5, true); descriptor(1, 2, false); descriptor(2, 0, false);
}
static bool read_fixture(void *ctx, uint32_t offset, uint32_t *value)
{
    Fixture *state = ctx;
    assert(!(offset & 3) && offset <= DvfsSramBytes - 4);
    assert(offset == DvfsFramework + 8 || offset == DvfsFramework + 12 ||
           offset == DvfsFramework + 24 || (offset >= Table && offset < Table + Count * 72));
    if (offset >= Table && offset < Table + Count * 72) {
        unsigned word = ((offset - Table) % 72) / 4;
        assert(word == 0 || word == 1 || word == 3 || word == 13 || word == 14 || word == 17);
    }
    if (++state->reads == state->fault_at) return false;
    if (state->reads == state->change_on_read) state->words[state->change_offset / 4]++;
    *value = state->words[offset / 4];
    return true;
}
static void expect(DvfsStatus wanted)
{
    DvfsTopology t = {.ap_count = 255};
    assert(DvfsObserveSram(read_fixture, &f, &t) == wanted);
    if (wanted == DvfsOk) {
        assert(t.ap_count == Count && t.rate.slots == 15 && t.mif_notify.slots == 1);
    } else assert(!t.ap_count && !t.rate.slots && !t.mif_notify.slots);
}
static void geometry(void)
{
    reset(); expect(DvfsOk);
    unsigned reads = f.reads;
    for (unsigned i = 1; i <= reads; ++i) {
        reset(); f.fault_at = i;
        DvfsTopology t;
        assert(DvfsObserveSram(read_fixture, &f, &t) != DvfsOk && !t.ap_count);
    }
    reset(); descriptor(2, 2, false); expect(DvfsBadLayout);
    reset(); descriptor(2, 4, false); expect(DvfsMissingChannel);
    reset(); f.words[Table / 4 + 1] = 1; expect(DvfsBadLayout);
    reset(); f.words[Table / 4 + 17] = 1; expect(DvfsWrongChannelType);
    reset(); f.words[Table / 4 + 2 * 18 + 3] = 2; expect(DvfsWrongChannelType);
    reset(); f.words[Table / 4 + 2 * 18 + 13] = 1; expect(DvfsWrongChannelType);
    reset(); f.words[DvfsFramework / 4 + 2] = DvfsFramework; expect(DvfsBadLayout);
    reset(); f.words[DvfsFramework / 4 + 2] = 0xffffffc0u; expect(DvfsBadLayout);
    reset(); f.words[DvfsFramework / 4 + 3] = 2; expect(DvfsBadLayout);
    reset(); f.change_on_read = reads; f.change_offset = DvfsFramework + 24; expect(DvfsUnstable);
    reset(); f.change_on_read = 18; f.change_offset = Table + 2 * 72 + 52; expect(DvfsUnstable);
}
static void codec(void)
{
    DvfsMessage req;
    assert(DvfsMakeGet(0, &req) == DvfsBadInput && DvfsMakeGet(64, &req) == DvfsBadInput);
    for (uint32_t seq = 1; seq <= 63; ++seq) {
        assert(DvfsMakeGet(seq, &req) == DvfsOk && req.channel == 0);
        assert(req.words[0] == (2u | (seq << 16)) && req.words[1] == 0 &&
               req.words[2] == 1 && req.words[3] == 0);
        uint32_t confirmed = 123;
        DvfsMessage reply = {0,{seq << 16,1950000,0,0}};
        assert(DvfsCheckGet(&reply, seq, 1950000, &confirmed) == DvfsOk && confirmed == 1950000);
        reply.channel = 5;
        assert(DvfsCheckGet(&reply, seq, 1950000, &confirmed) == DvfsBadInput && !confirmed);
        reply.channel = 0;
        assert(DvfsCheckGet(&reply, seq == 63 ? 1 : seq+1, 1950000, &confirmed) == DvfsWrongSequence);
        assert(DvfsCheckGet(&reply, seq, 1053000, &confirmed) == DvfsPllMismatch && !confirmed);
        assert(DvfsCheckGet(&reply, seq, 0, &confirmed) == DvfsNoRate);
        reply.words[1] = 2106000;
        assert(DvfsCheckGet(&reply, seq, 2106000, &confirmed) == DvfsUnsupportedRate);
        reply.words[1] = 0;
        assert(DvfsCheckGet(&reply, seq, 1053000, &confirmed) == DvfsNoRate && !confirmed);
    }
}
int main(void)
{
    geometry(); codec();
    puts("PASS metadata bounds, read faults, role identity, stability and A55 GET codec");
    return 0;
}
