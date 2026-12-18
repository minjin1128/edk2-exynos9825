// SPDX-License-Identifier: MIT
#pragma once
// Shared by the .4.11 driver and the no-KD reader. No addresses or WLAN payload.
enum { WdiLifeMagic=0x31494457, WdiLifeVersion=1, WdiLifeSlots=48 };
enum WDI_LIFE_STEP {
    LifeReady=1, LifeReceived, LifeQueued, LifeDispatch, LifeM3Enter, LifeM3Returned,
    LifeM4Enter, LifeM4Returned, LifeAssocResult, LifeDisassocResult,
    LifeIdle, LifeBlocked, LifeSurprise, LifeGate, LifeFenced, LifeFrontClosed,
    LifeWorkerExit, LifeAdapterCleanup, LifeJoinOwner, LifeD0Exit, LifeD0Returned,
    LifeRelease, LifeReleaseReturned
};
typedef struct WDI_LIFE_EVENT {
    unsigned Step, Message, Port, Transaction, Status, UptimeMs;
    unsigned long long Association; // zero until the task has a confirmed local owner
} WDI_LIFE_EVENT;
typedef struct WDI_LIFE_RECORD {
    unsigned Magic, Version, Size, Count;
    unsigned long long Run, Association;
    WDI_LIFE_EVENT Events[WdiLifeSlots];
} WDI_LIFE_RECORD;
