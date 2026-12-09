/* SPDX-License-Identifier: MIT */
#ifndef N976N_WIN_A55_POLICY_H
#define N976N_WIN_A55_POLICY_H
#include <stdbool.h>
#ifdef _KERNEL_MODE
#include <ntddk.h>
typedef UINT8 uint8_t;
typedef UINT16 uint16_t;
typedef UINT32 uint32_t;
typedef UINT64 uint64_t;
#ifndef UINT32_MAX
#define UINT32_MAX MAXULONG
#endif
#else
#include <stdint.h>
#endif

/* Windows values are negotiated MHz; ACPM uses kHz. The initial runtime
 * range ends at the same handback OPP used by BOOST1 on the low side. */
enum { A55_BASE_MHZ = 1053, A55_MAX_MHZ = 1950, A55_MEMBERS = 4 };
typedef struct {
    uint32_t minimum, maximum, desired, tolerance;
} A55Demand;

typedef struct {
    uint32_t thermal_word1, thermal_word2;
    uint64_t sampled_ms, now_ms;
    bool thermal_retired;
} A55Temperature;

typedef enum {
    A55NoOwner, A55Quarantine, A55ReturnToBase, A55AtTarget, A55Change, A55RetryBase, A55Unsatisfied
} A55Disposition;

typedef struct {
    A55Disposition disposition;
    uint32_t target_khz;
} A55Decision;

bool A55SupportedKhz(uint32_t khz);
bool A55ValidDemand(const A55Demand *demand);
uint32_t A55DemandTargetMhz(const A55Demand *demand);
bool A55CoolEnough(const A55Temperature *sample);
A55Decision A55Select(const A55Demand *demand, const A55Temperature *sample,
    bool owner, bool quarantined, bool stopping, uint32_t confirmed_khz);
#endif
