// SPDX-License-Identifier: MIT
#pragma once
// All persistent fields are unsigned little-endian DWORDs. No raw handles.
typedef struct FIRST_PENDING {
    unsigned Serial, Msg, Tx, StartMs, Step;
} FIRST_PENDING;
typedef struct FIRST_EVENT {
    unsigned Ms, Step, Serial, Msg, Tx, Status;
} FIRST_EVENT;
typedef struct FIRST_LOSS {
    unsigned Magic, Version, Bytes, SeqLock, RunLow, RunHigh, Token, StartMs;
    unsigned Serial, Total, Stop, StopMs, WorkerPhase, WorkerMs, WorkerLoops, WorkerFlags;
    unsigned CtrlCmd, CtrlSite, CtrlStartMs, CtrlEndMs, CtrlPhase, CtrlFailure, CtrlFw, CtrlPending;
    unsigned WdiReceived, WdiEntered, WdiReturned, PendingOverflow, Unpaired, LastScan, LastScanMs, ActiveScan;
    FIRST_PENDING Pending[8];
    FIRST_EVENT Events[40];
} FIRST_LOSS;

enum LOSS_STEP {
    LossStart=1, LossReady, LossReceived, LossDispatch, LossM3Enter, LossM3Return,
    LossM4Enter, LossM4Return, LossWorkerGate, LossSurprise, LossPreExit,
    LossD0Exit, LossRelease, LossScanStart, LossScanResult, LossCtrlFail,
    LossCancel, LossPostFail, LossRadioBegin, LossRadioTerminal, LossRadioExpired,
    LossRadioCancelled, LossRadioRejected
};

#ifdef __cplusplus
extern "C" {
#endif
void FlCommand(void *dev, void *request, unsigned msg, unsigned tx);
unsigned FlRequest(void *request, unsigned step, unsigned status);
void FlReturned(unsigned serial, unsigned status);
void FlEvent(void *dev, unsigned step, unsigned msg, unsigned tx, unsigned status);
void FlWorker(ULONGLONG run, unsigned phase);
void FlControl(ULONGLONG run, unsigned cmd, unsigned site, unsigned phase,
               unsigned done, unsigned failure, unsigned fw);
void FlStop(void *dev, unsigned step, unsigned status, unsigned flags);
#ifdef __cplusplus
}
#endif
