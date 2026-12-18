// SPDX-License-Identifier: MIT
#pragma once
#include "AttemptFacts.h"
#include "RxFilter.h"
enum { RxRetiredFrame, RxAcceptedFrame, RxOsRingFrame, RxPathStages };
enum { RxSavedEnd=1, RxSavedLate, RxSavedClose };
typedef struct RX_PATH_COUNTS {
    unsigned Eapol[RxPathStages], M1[RxPathStages];
    unsigned Facts;
} RX_PATH_COUNTS;

// The caller already has a bounded Ethernet or Native 802.11+SNAP frame.
// Count EAPOL even when the key body is too short to classify as M1.
static inline unsigned RxPathClassify(const unsigned char *frame, unsigned size, unsigned typeAt)
{
    if (!frame || size < typeAt + 2 || frame[typeAt] != 0x88 || frame[typeAt+1] != 0x8e) return 0;
    const unsigned char *e = frame + typeAt + 2;
    unsigned available = size - typeAt - 2;
    if (available < 99 || e[0] < 1 || e[0] > 3 || e[1] != 3) return 1;
    unsigned body = ((unsigned)e[2] << 8) | e[3];
    if (body < 95 || body > available-4 || (e[4] != 2 && e[4] != 254)) return 1;
    unsigned info = ((unsigned)e[5] << 8) | e[6];
    return (info & 0x3fc8u) == 0x0088u ? 2u : 1u;
}
#ifdef __cplusplus
extern "C" {
#endif
void RxPathFact(unsigned long long run, unsigned long long assoc, unsigned facts);
void RxPathMark(unsigned long long run, unsigned long long assoc, unsigned stage, unsigned kind);
void RxPathBegin(unsigned long long run, unsigned long long assoc);
void RxPathRead(unsigned long long run, unsigned long long assoc, RX_PATH_COUNTS *counts);
#ifdef __cplusplus
}
#endif
