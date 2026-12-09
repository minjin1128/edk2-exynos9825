/* SPDX-License-Identifier: MIT */
#ifndef N976N_WIN2_LOAD_POLICY_H
#define N976N_WIN2_LOAD_POLICY_H
#include "Policy.h"

/* Fixed little-endian Windows ARM64 input, seven naturally aligned 64-bit words. */
typedef struct {
    uint64_t version, group_count, active_count, idle, kernel, user, max_percent;
} A55LoadSample;
typedef struct {
    A55LoadSample previous;
    uint64_t previous_ms, valid_ms;
    uint32_t busy_percent, target_mhz, pending_mhz;
    bool primed, valid;
} A55LoadState;
enum { A55_LOAD_MIN_MS = 200, A55_LOAD_MAX_MS = 1250 };

void A55LoadReset(A55LoadState *s);
uint32_t A55LoadUpdate(A55LoadState *s, const A55LoadSample *sample, uint64_t now_ms);
uint32_t A55LoadTarget(const A55LoadState *s, uint64_t now_ms);
#endif
