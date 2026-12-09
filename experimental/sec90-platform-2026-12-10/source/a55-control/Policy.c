/* SPDX-License-Identifier: MIT */
#include "Policy.h"
#include <stddef.h>

/* CPUCL0 policy/FVMap intersection between the BOOST1 endpoints. */
static const uint32_t opp_mhz[] = {1053,1157,1300,1456,1586,1742,1846,1950};

bool A55ValidDemand(const A55Demand *d)
{
    return d && d->minimum >= A55_BASE_MHZ && d->maximum <= A55_MAX_MHZ &&
        d->minimum <= d->desired && d->desired <= d->maximum &&
        d->tolerance <= d->desired;
}

bool A55CoolEnough(const A55Temperature *s)
{
    if (!s || !s->thermal_retired || (s->thermal_word1 & 0xffffff) != 0x020002 ||
        (s->thermal_word2 & 0xff) || s->sampled_ms > s->now_ms ||
        s->now_ms - s->sampled_ms > 100)
        return false;
    unsigned celsius = s->thermal_word1 >> 24;
    return celsius >= 10 && celsius <= 65;
}

uint32_t A55DemandTargetMhz(const A55Demand *d)
{
    if (!A55ValidDemand(d)) return 0;
    uint32_t target = 0;
    /* Choose the closest attainable OPP within the OS limits, preferring
     * the lower OPP on ties. Never emit an out-of-interval set. */
    uint32_t distance = UINT32_MAX;
    for (size_t i = 0; i < sizeof(opp_mhz)/sizeof(opp_mhz[0]); ++i) {
        uint32_t rate = opp_mhz[i];
        if (rate < d->minimum || rate < d->tolerance || rate > d->maximum)
            continue;
        uint32_t delta = rate > d->desired ? rate-d->desired : d->desired-rate;
        if (delta < distance) {
            target = rate;
            distance = delta;
        }
    }
    return target;
}

A55Decision A55Select(const A55Demand *d, const A55Temperature *sample,
    bool owner, bool quarantined, bool stopping, uint32_t confirmed_khz)
{
    if (quarantined) return (A55Decision){A55Quarantine, 0};
    if (!owner) return (A55Decision){A55NoOwner, 0};
    uint32_t target = A55_BASE_MHZ;
    if (!stopping && A55ValidDemand(d) && A55CoolEnough(sample)) {
        target = A55DemandTargetMhz(d);
        if (!target) {
            uint32_t fallback = confirmed_khz > d->maximum * 1000 ? A55_BASE_MHZ * 1000 : 0;
            return (A55Decision){A55Unsatisfied, fallback};
        }
    }
    uint32_t khz = target * 1000;
    if (confirmed_khz == khz) return (A55Decision){A55AtTarget, khz};
    return (A55Decision){target == A55_BASE_MHZ ? A55ReturnToBase : A55Change, khz};
}

bool A55SupportedKhz(uint32_t khz)
{
    for (size_t i = 0; i < sizeof(opp_mhz)/sizeof(opp_mhz[0]); ++i)
        if (khz == opp_mhz[i]*1000) return true;
    return false;
}
