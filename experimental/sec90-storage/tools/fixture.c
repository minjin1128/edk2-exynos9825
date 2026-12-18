// SPDX-License-Identifier: MIT
// Host memory only. Ten synthetic 4 Kn metadata blocks arrive on stdin.
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "N976nGptVolumeView.h"
#include "N976nUfsLease.h"
#include "N976nUfsScsi.h"

#if !defined(HIDDEN1_HOST_ONLY) || defined(NDEBUG) || defined(_KERNEL_MODE)
#error This fixture is only for a user-mode host build with assertions enabled.
#endif

enum { BLOCK = 4096, LAST = 0x3fffff };
static U8 raw[10][BLOCK], out[10][BLOCK];
static NUV_VIEW view;
static NUV_POLICY policy = {
    .Start = NUF_WRITE_REGION_FIRST, .RawBlocks = 0x20000, .ViewBlocks = NUF_WRITE_REGION_BLOCKS
};

static U64 address(unsigned i) {
    return i < 5 ? 1 + i : LAST - 9 + i;
}

static void capture(void) {
    NuvViewReset(&view);
    for (unsigned i = 0; i < 10; ++i)
        assert(NuvViewCapture(&view, LAST, address(i), raw[i], BLOCK));
}

static void validate_view(void) {
    // A corrupt backup must invalidate the entire pair.
    raw[9][16] ^= 1;
    capture();
    assert(!NuvViewSeal(&view, &policy));
    raw[9][16] ^= 1;
    capture();
    assert(NuvViewSeal(&view, &policy));
    assert(view.TargetIndex == 33);
    assert(!NuvViewCapture(&view, LAST, 1, raw[0], BLOCK));

    // A later block changed after capture. Even the first header must stay raw.
    NUV_SPAN_RESULT bits;
    memcpy(out, raw, sizeof(raw));
    out[4][BLOCK - 1] ^= 1;
    assert(!NuvViewApplySpan(&view, 1, out, 5 * BLOCK, &bits));
    out[4][BLOCK - 1] ^= 1;
    assert(!memcmp(out, raw, sizeof(raw)));
    assert(!NuvViewApplySpan(&view, 1, out, BLOCK - 1, &bits));
    assert(!NuvViewApplySpan(&view, LAST, out, 2 * BLOCK, &bits));

    for (unsigned side = 0; side < 2; ++side) {
        unsigned start = 5 * side;
        assert(NuvViewApplySpan(&view, address(start), out[start], 5 * BLOCK, &bits));
        assert(bits.Candidates == 31 && bits.Changed == (side ? 19U : 7U));
    }
    for (unsigned i = 0; i < 10; ++i) {
        U8 block[BLOCK];
        U32 changed;
        memcpy(block, raw[i], BLOCK);
        assert(NuvViewApply(&view, address(i), block, BLOCK, &changed));
        assert(!memcmp(out[i], block, BLOCK));
        assert(changed == (memcmp(raw[i], block, BLOCK) != 0));
    }
}

static void check_plans(void) {
    const U32 bases[] = {NUF_SYSTEM_PARTITION_START, NUF_WRITE_REGION_FIRST};
    const U32 counts[] = {NUF_SYSTEM_VOLUME_BLOCKS, NUF_WRITE_REGION_BLOCKS};
    U8 data[2 * BLOCK] = {0};
    for (unsigned i = 0; i < 2; ++i) {
        U32 last = bases[i] + counts[i] - 1;
        U8 write10[10] = {0x2a, 8, last >> 24, last >> 16, last >> 8, last, 0, 0, 1, 0};
        NUF_SCSI_RESULT p = NufScsiPlan(write10, 10, NufDirectionOut, data, BLOCK, LAST);
        assert(p.Disposition == NufScsiWrite && p.Flags == NUF_SCSI_FUA);
        write10[8] = 2;
        p = NufScsiPlan(write10, 10, NufDirectionOut, data, sizeof(data), LAST);
        assert(p.Disposition == NufScsiCheck && p.WriteDenied);
    }
    U8 sync[10] = {0x35};
    NUF_SCSI_RESULT p = NufScsiPlan(sync, 10, NufDirectionNone, NULL, 0, LAST);
    assert(p.Disposition == NufScsiFlush);
    assert(NufResourceAllowed(4, 0x93005000, NUF_MAX_TRANSFER, 1));
    assert(!NufResourceAllowed(4, 0x93005000, NUF_MAX_TRANSFER + BLOCK, 1));
    assert(!NufResourceAllowed(4, 0x93005001, NUF_MAX_TRANSFER, 1));
}

static void check_payload(void) {
    static U8 src[NUF_MAX_TRANSFER + 8], dst[NUF_MAX_TRANSFER + 24];
    const unsigned lengths[] = {0, 1, 7, 8, 31, 32, 4095, 4096, 4097, 131071, 131072};
    for (unsigned i = 0; i < sizeof(src); ++i) src[i] = (U8)(i * 17 + 3);
    for (unsigned i = 0; i < sizeof(lengths)/sizeof(*lengths); ++i)
        for (unsigned a = 0; a < 8; ++a)
            for (unsigned b = 1; b <= 8; ++b) {
                unsigned n = lengths[i];
                memset(dst, 0x5a, sizeof(dst));
                NufCopyReadPayload(dst+b, src+a, n);
                assert(!memcmp(dst+b, src+a, n));
                assert(dst[b-1] == 0x5a && dst[b+n] == 0x5a);
            }
}

int main(void) {
    assert(fread(raw, 1, sizeof(raw), stdin) == sizeof(raw));
    memcpy(policy.DiskGuid, "ANDROID MMC DISK", sizeof(policy.DiskGuid));
    memcpy(policy.PartitionGuid, "TEST-USER-VOLUME", sizeof(policy.PartitionGuid));
    validate_view();
    check_plans();
    check_payload();
    assert(fwrite(out, 1, sizeof(out), stdout) == sizeof(out));
    return 0;
}
