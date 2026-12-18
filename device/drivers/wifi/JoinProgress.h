// SPDX-License-Identifier: MIT
#pragma once
#include "RadioStart.h"

enum WIN_JOIN_PHASE {
    WinJoinNone, WinJoinConfigure, WinJoinSetSsid, WinJoinWaitEvent,
    WinJoinVerifyPeer, WinJoinVerifyBodies, WinJoinStartPath, WinJoinAssociated, WinJoinOnline
};

enum WIN_JOIN_EVENT_SLOT {
    WinJoinSetEvent, WinJoinAuthEvent, WinJoinAssocEvent, WinJoinLinkEvent, WinJoinEventSlots
};

typedef struct {
    unsigned Count, Status, Reason, Flags, Named;
} WIN_JOIN_EVENT;

typedef struct {
    unsigned char TargetBssid[6];
    unsigned Phase, ControlReturned;
    int ControlStatus;
    unsigned PeerChecks;
    int PeerResult;
    unsigned FlowChecks;
    int FlowResult;
    WIN_JOIN_EVENT Events[WinJoinEventSlots];
} WIN_JOIN_PROGRESS;

#ifdef __cplusplus
extern "C" {
#endif
// Called only by the serialized station worker. The caller supplies zeroed output.
int WinJoinProgressRead(void *device, RADIO_U64 run, RADIO_U64 assoc, WIN_JOIN_PROGRESS *out);
#ifdef __cplusplus
}
#endif
