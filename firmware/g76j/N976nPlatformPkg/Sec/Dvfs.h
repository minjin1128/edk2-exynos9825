/* SPDX-License-Identifier: MIT */
#ifndef N976N_SEC90_DVFS_H
#define N976N_SEC90_DVFS_H
#include <Base.h>
typedef UINT32 uint32_t;
typedef _Bool bool;
#define true 1
#define false 0
#define UINT32_MAX MAX_UINT32

enum {
    DvfsRateChannel = 0, DvfsMifNotifyChannel = 5, DvfsCpuCl0 = 2,
    DvfsSramBytes = 0x30000, DvfsFramework = 0x7000,
    DvfsDescriptorBytes = 72, DvfsMaxApChannels = 16
};

/* The reader returns a host-order word from a bounded little-endian SRAM
 * view. The observer reads metadata only. It never follows queue pointers. */
typedef bool (*DvfsReadWord)(void *context, uint32_t offset, uint32_t *value);
typedef struct {
    uint32_t type, slots, element_bytes, polling;
} DvfsChannel;
typedef struct {
    uint32_t ap_count;
    DvfsChannel rate, mif_notify;
} DvfsTopology;
typedef enum {
    DvfsOk, DvfsBadInput, DvfsBadLayout, DvfsMissingChannel,
    DvfsWrongChannelType, DvfsUnstable, DvfsWrongSequence,
    DvfsNoRate, DvfsUnsupportedRate, DvfsPllMismatch
} DvfsStatus;

/* Static table inspection is also useful on the HXJ2 bootloader template.
 * Neither entry point acquires ownership or authorizes an IPC transaction. */
DvfsStatus DvfsDescribeApTable(DvfsReadWord read, void *context,
    uint32_t table_offset, uint32_t ap_count, DvfsTopology *result);
DvfsStatus DvfsObserveSram(DvfsReadWord read, void *context, DvfsTopology *result);

/* Codec for an ALREADY correlated single A55 query on the rate channel.
 * Sequence allocation, queue ownership, timeout and retirement belong to
 * the transport. No setter, doorbell or memory-mapped write is exposed. */
typedef struct {
    uint32_t channel, words[4];
} DvfsMessage;
DvfsStatus DvfsMakeGet(uint32_t sequence, DvfsMessage *request);
DvfsStatus DvfsCheckGet(const DvfsMessage *reply, uint32_t sequence,
    uint32_t fresh_pll_khz, uint32_t *confirmed_khz);
#endif
