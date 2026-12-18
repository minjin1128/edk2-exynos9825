#pragma once

/* No pointers or radio payloads. Preserve the most recent events even after the
   worker exits. Sequence is odd only while the lock owner edits the journal. */
enum RESET_STEP {
    ResetReady=1, ResetReceived, ResetQueueReturned, ResetDispatch, ResetDrain,
    ResetM3Enter, ResetM3Returned, ResetM4Enter, ResetM4Returned,
    ResetSurprise, ResetWorkerGate, ResetAfterFence, ResetFrontClosed,
    ResetWorkerExit, ResetAdapterCleanup
};
typedef struct RESET_EVENT {
    unsigned Step, Port, Transaction, Status;
} RESET_EVENT;
typedef struct RESET_JOURNAL {
    unsigned Sequence, Count;
    RESET_EVENT Events[32];
} RESET_JOURNAL;
#ifdef __cplusplus
extern "C" {
#endif
void ResetNote(unsigned step, unsigned port, unsigned transaction, unsigned status);
#ifdef __cplusplus
}
#endif
/* Lifecycle events have no WDI owner. */
#define ResetLifecycle(step) ResetNote(step, ~0u, 0, 0)
