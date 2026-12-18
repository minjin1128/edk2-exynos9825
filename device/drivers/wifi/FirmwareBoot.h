// SPDX-License-Identifier: MIT
#ifndef N976N_WIFI_FIRMWARE_BOOT_H
#define N976N_WIFI_FIRMWARE_BOOT_H

#include "WireTypes.h"

enum FW_BOOT_STAGE {
    FwCold, FwRefused, FwHalting, FwWriteImage, FwWriteVariables,
    FwResetVector, FwStarting, FwWaitShared, FwReadShared, FwReady
};

/* One zero-initialized receipt per cold power generation. The first modifying
 * call consumes it, including failed calls. Retain uncertain power/lease and
 * abort on error; only a confirmed new cold generation can start over. */
struct FW_RECEIPT {
    enum FW_BOOT_STAGE Stage;
    uint32_t Token, ImageVerified, Shared, Flags, Fwid, RingInfo;
    uint32_t MaxFlowRings, SubmissionQueues, CompletionRings;
    uint32_t SharedPublished, Polls, WaitMs;
    /* SharedPublished requires a new, aligned pointer inside observed chip RAM.
     * FwReady also requires a readable, supported header and valid ring counts. */
};

/* The D0 adapter serializes these operations against exit and removal. Every
 * callback returns 1 only on success. Check binds the live D0 token, BARs,
 * MSE-only RC/endpoint and cancellation; it also confirms a held CR4 when
 * requested. Each access must stay inside its owned mapping. WriteVerify
 * requires an ordered PIO transfer and full readback. Vector operations are
 * restricted to the single reset-alias word at address zero.
 * Identity/certificate and per-module calibration validation precede this API.
 * WaitSlice sleeps at most 1 ms. The timer is a monotonic millisecond clock. */
struct FW_BOOT_PORT {
    void *Context;
    int (*Check)(void *, uint32_t token, int halted);
    int (*HaltCr4)(void *);
    int (*WriteVerify)(void *, uint32_t, const uint8_t *, uint32_t);
    int (*Read32)(void *, uint32_t, uint32_t *);
    int (*StartCr4)(void *);
    unsigned long long (*NowMs)(void *);
    void (*WaitSlice)(void *);
};

struct FW_IMAGE {
    uint32_t RamBase, RamBytes, Bar2Bytes;
    const uint8_t *Program, *PackedVars, *RandomSeed;
    uint32_t ProgramBytes, PackedBytes; /* Includes the packed NVRAM length token. */
};

/* RandomSeed is 128 fresh bytes from the OS. CLM is sent by the control
 * transport after firmware boot; it has no place in this TCM image. */
int N976nBootFirmware(const struct FW_BOOT_PORT *, uint32_t token,
                      const struct FW_IMAGE *, struct FW_RECEIPT *);
#endif
