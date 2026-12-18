// SPDX-License-Identifier: MIT
#pragma once
#include "RadioStart.h"
#include "JoinProgress.h"
#ifdef __cplusplus
extern "C" {
#endif

enum WIN_LINK_PROFILE { WinLinkUnsupportedProfile=0, WinLinkOpen=1, WinLinkPskCcmp=2 };
enum WIN_LINK_STATE { WinLinkIdle, WinLinkSetup, WinLinkJoining, WinLinkStartingPath,
                     WinLinkEapol, WinLinkOnline, WinLinkLeaving, WinLinkBlocked };
enum WIN_LINK_RESULT { WinLinkOk=1, WinLinkInvalid=-1, WinLinkUnsupported=-2, WinLinkBusy=-3,
                      WinLinkNoReply=-4, WinLinkRefused=-5, WinLinkTimedOut=-6, WinLinkLost=-7,
                      WinLinkCanceled=-8, WinLinkDataFailed=-9 };
enum WIN_LINK_PATH { WinPathStartEapol, WinPathStartOpen, WinPathAuthorize, WinPathClose, WinPathGate };
enum WIN_LINK_NOTICE { WinAssociation, WinAssociationFailed, WinDisconnected, WinPortAuthorized };
enum { WinAssocMaxBody=RadioMaxControlBytes };
struct WIN_LINK_TARGET {
    // OS-selected protocol, corroborated by current firmware scan cache. All
    // selection inputs are borrowed for Connect only; there is no key input.
    enum WIN_LINK_PROFILE Profile;
    RADIO_U8 Ssid[32], SsidLength, Bssid[6], IfId, BssCfg, RequirePmf;
    RADIO_U16 Chanspec, Capability;
    const RADIO_U8 *BeaconIes;
    RADIO_U16 BeaconBytes;
};
struct WIN_LINK_ASSOC {
    RADIO_U8 Request[WinAssocMaxBody], Response[WinAssocMaxBody];
    RADIO_U16 RequestBytes, ResponseBytes;
    RADIO_U8 Reassociation;
};
struct WIN_LINK_IO {
    void *Context;
    int (*Exchange)(void *, RADIO_U64, RADIO_U32, const RADIO_U8 *, RADIO_U16,
                    RADIO_U8 *, RADIO_U16, RADIO_U16 *, RADIO_I32 *);
    // Return 1 ready, 0 pending, -1 failed. Start is idempotent per association;
    // success means peer RX is bound and the actual FW TX flow-create completed.
    // Authorize requires OS key/port proof AND an ingress credit fence.
    int (*Path)(void *,RADIO_U64,RADIO_U64,const RADIO_U8[6],enum WIN_LINK_PATH);
    // Called only on serial worker, without locks. Bodies are borrowed only for
    // this call; consuming code must never print/store raw packet/key bytes.
    void (*Notice)(void *,RADIO_U64,RADIO_U64,enum WIN_LINK_NOTICE,enum WIN_LINK_RESULT,
                   const RADIO_U8[6],const struct WIN_LINK_ASSOC *);
};
struct WIN_LINK {
    struct WIN_LINK_IO Io;
    enum WIN_LINK_STATE State;
    enum WIN_LINK_PROFILE Profile;
    enum WIN_LINK_RESULT Reason;
    RADIO_U64 Run, Association, StartMs, DeadlineMs, ProbeMs;
    RADIO_U8 Peer[6], IfId, BssCfg, Armed, LinkUp, JoinDone, Rejected, Lost,
             LinkAnnounced, ScopedLinkUp, SentLeave, PathClosed, PortRequested, TransportLost;
    WIN_JOIN_PROGRESS Progress;
    struct WIN_LINK_ASSOC Bodies;
};
int WinLinkReadProgress(const struct WIN_LINK *,RADIO_U64 run,RADIO_U64 assoc,WIN_JOIN_PROGRESS *out);
enum WIN_LINK_PROFILE WinLinkAdvertisedProfile(RADIO_U16 capability,const RADIO_U8 *ies,RADIO_U16 bytes);
int WinLinkTargetAllowed(const struct WIN_LINK_TARGET *);
enum WIN_LINK_RESULT WinLinkConnect(struct WIN_LINK *,const struct WIN_LINK_IO *,RADIO_U64 run,
            RADIO_U64 association,const struct WIN_LINK_TARGET *,RADIO_U64 nowMs);
void WinLinkEvent(struct WIN_LINK *,RADIO_U64 run,const RADIO_U8 *cpuBytes,RADIO_U16 byteCount);
void WinLinkTick(struct WIN_LINK *,RADIO_U64 run,RADIO_U64 nowMs);
void WinLinkDisconnect(struct WIN_LINK *,RADIO_U64 run,RADIO_U64 association,RADIO_U64 nowMs);
int WinLinkAuthorize(struct WIN_LINK *,RADIO_U64 run,RADIO_U64 association);
void WinLinkRevoke(struct WIN_LINK *,RADIO_U64 run);
#ifdef __cplusplus
}
#endif
