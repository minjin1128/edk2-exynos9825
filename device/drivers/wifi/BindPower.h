// SPDX-License-Identifier: MIT
#pragma once
enum BIND_PHASE { BindPrepare=1, BindEntry, BindPost };
enum { BindPowerMagic=0x31524250, BindPowerVersion=4, BindJournalMagic=0x3431524A };
typedef struct BIND_JOURNAL {
    unsigned Magic, Size, Token, OldOp, OldToken, OldReply, OldStateBefore, OldStateAfter;
    unsigned OldOwnerBefore, OldOwnerAfter, OldHighBefore, OldHighAfter, OldError;
    unsigned OldFwOwner, OldTrainingOwner, EnterHigh, EnterOwner, EnterState, EnterFwOwner;
    unsigned EnterTrainingOwner, Refusal, EnterReply, FinalState, FinalError;
} BIND_JOURNAL;
typedef struct FIRST_QUARANTINE {
    unsigned Magic, Size, Token, PriorSite, Site, Operation, Argument, High;
    unsigned Owner, PreviousState, TrainingOwner, TrainingStage, MasterOn, IrqEnabled, FwOwner, Error;
} FIRST_QUARANTINE;
enum { FirstQuarantineMagic=0x35314a51 };
enum { ControlHistoryMagic=0x36315451 };
typedef struct {
    unsigned Magic, Size, Token, Owner, Site, OpenCalls, OpenReply, EnableCalls;
    unsigned EnableReply, DisableCalls, DisableReply, OffCalls, OffReply, CloseCalls, CloseReply, Reserved;
} CONTROL_HISTORY;
typedef struct BIND_POWER {
    unsigned Magic, Version, Size, Seen, Returned, LastStep, FirstFailed, FirstStatus;
    unsigned long long Nonce;
    unsigned Status[3];
    unsigned HighValid, HighBefore, EnterCalled, Token, EnterIoStatus, EnterReply;
    unsigned CheckRequested, CheckStatus, HighAfter;
    unsigned LeaseStatus, CancelStatus, LeaseQuarantined, Acquired;
    unsigned FirmwareStage, FirmwareFailure, PostStage;
    unsigned JournalRequested, JournalStatus;
    BIND_JOURNAL Journal;
    unsigned FirstRequested, FirstReadStatus;
    FIRST_QUARANTINE First;
    unsigned ControlHistoryStatus;
    CONTROL_HISTORY ControlHistory;
} BIND_POWER;
