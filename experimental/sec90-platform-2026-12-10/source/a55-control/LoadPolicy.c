/* SPDX-License-Identifier: MIT */
#include "LoadPolicy.h"

void A55LoadReset(A55LoadState *s)
{
    *s = (A55LoadState){0};
    s->target_mhz = A55_BASE_MHZ;
}

static bool valid_packet(const A55LoadSample *p)
{
    return p && p->version == 1 && p->group_count == 1 &&
        p->active_count == A55_MEMBERS && p->idle <= p->kernel && p->max_percent <= 100;
}

static uint32_t demand_mhz(uint32_t busy, uint32_t maximum_percent)
{
    /* Initial development policy; each demand is a validated CPUCL0 OPP. */
    uint32_t target = A55_BASE_MHZ;
    if (busy >= 65) target = A55_MAX_MHZ;
    else if (busy >= 40) target = 1742;
    else if (busy >= 20) target = 1456;
    else if (busy >= 15) target = 1300;

    const uint32_t limit = A55_MAX_MHZ * maximum_percent / 100U;
    if (target <= limit) return target;
    /* Use the same validated OPP set as the control and transport checks. */
    A55Demand capped = { A55_BASE_MHZ, limit, limit, 0 };
    uint32_t allowed = A55DemandTargetMhz(&capped);
    return allowed ? allowed : A55_BASE_MHZ;
}

uint32_t A55LoadTarget(const A55LoadState *s, uint64_t now_ms)
{
    if (!s || !s->valid || now_ms < s->valid_ms || now_ms - s->valid_ms > A55_LOAD_MAX_MS)
        return A55_BASE_MHZ;
    return s->target_mhz;
}

uint32_t A55LoadUpdate(A55LoadState *s, const A55LoadSample *sample, uint64_t now_ms)
{
    if (!valid_packet(sample)) {
        A55LoadReset(s);
        return s->target_mhz;
    }

    A55LoadSample prev = s->previous;
    uint64_t last_ms = s->previous_ms;
    bool primed = s->primed;
    s->previous = *sample;
    s->previous_ms = now_ms;
    s->primed = true;
    if (!primed || now_ms < last_ms) goto rebaseline;
    uint64_t elapsed = now_ms - last_ms;
    if (elapsed < A55_LOAD_MIN_MS || elapsed > A55_LOAD_MAX_MS ||
        sample->kernel < prev.kernel || sample->user < prev.user || sample->idle < prev.idle)
        goto rebaseline;

    uint64_t dk = sample->kernel - prev.kernel, du = sample->user - prev.user;
    uint64_t di = sample->idle - prev.idle;
    /* GetSystemTimes sums four CPUs in 100 ns units. The wide admissible
     * interval permits clock-tick rounding and transport/scheduling jitter. */
    uint64_t expected = elapsed * 10000U * A55_MEMBERS;
    if (dk > 2 * expected || du > 2 * expected || di > dk) goto rebaseline;
    uint64_t total = dk + du;
    if (total < expected / 2 || total > 2 * expected) goto rebaseline;

    s->busy_percent = (uint32_t)((100 * (total - di)) / total);
    s->valid_ms = now_ms;
    s->valid = true;
    uint32_t request = demand_mhz(s->busy_percent, (uint32_t)sample->max_percent);
    if (request <= s->target_mhz) {
        s->target_mhz = request;
        s->pending_mhz = 0;
    } else if (!s->pending_mhz) {
        s->pending_mhz = request;
    } else {
        /* Two consecutive eligible intervals; only publish the level supported by both. */
        s->target_mhz = request < s->pending_mhz ? request : s->pending_mhz;
        s->pending_mhz = 0;
    }
    return s->target_mhz;

rebaseline:
    s->pending_mhz = 0;
    s->valid = false;
    s->busy_percent = 0;
    s->target_mhz = A55_BASE_MHZ;
    return s->target_mhz;
}
