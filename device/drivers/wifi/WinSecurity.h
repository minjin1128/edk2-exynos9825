// SPDX-License-Identifier: MIT
#pragma once
#include "RadioStart.h"
#ifdef __cplusplus
extern "C" {
#endif

// All operations are called by the serialized per-port PASSIVE owner.
// Exchange owns completion, DMA retirement and any required containment.
typedef int (*WIN_SEC_EXCHANGE)(void *,RADIO_U64,RADIO_U32,const RADIO_U8 *,RADIO_U16,
                                RADIO_U8 *,RADIO_U16,RADIO_U16 *,RADIO_I32 *);
typedef struct {
    void *Context;
    WIN_SEC_EXCHANGE Exchange, Secret;
    int (*Owns)(void *,RADIO_U64,RADIO_U64);
    int (*KeyDigest)(void *,const RADIO_U8 key[16],RADIO_U8 hash[32]);
    // Drain preceding EAPOL TX before changing chip keys.
    int (*ExchangeReady)(void *,RADIO_U64,RADIO_U64);
    // Discard already queued RX frames before publishing each new permission.
    int (*CutRx)(void *,RADIO_U64,RADIO_U64);
} WIN_SEC_IO;

typedef struct {
    RADIO_U8 Installed, Seen, Digest[32];
} WIN_SEC_SLOT;
typedef struct {
    WIN_SEC_IO Io;
    RADIO_U64 Run, Association;
    RADIO_U8 Peer[6], PrivacyConfirmed, OsAuthorized, Faulted;
    WIN_SEC_SLOT Pairwise, Group[4];
    RADIO_U8 Replay[8], HaveM3, HaveM4, KeyForM3;
} WIN_SEC_STATE;

int WinSecBind(WIN_SEC_STATE *,const WIN_SEC_IO *,RADIO_U64,RADIO_U64,const RADIO_U8 peer[6]);
int WinSecKey(WIN_SEC_STATE *,RADIO_U64,RADIO_U64,const RADIO_U8 peer[6],
              int pairwise,RADIO_U8 index,const RADIO_U8 *key16,const RADIO_U8 *rsc6);
// Accept only the selected peer/association, real received M3 and the matching
// Windows M4 after acknowledged hardware transmission. The EAPOL body is borrowed.
int WinSecObserveEapolRx(WIN_SEC_STATE *,RADIO_U64,RADIO_U64,const RADIO_U8 *,RADIO_U16);
int WinSecObserveEapolTxDone(WIN_SEC_STATE *,RADIO_U64,RADIO_U64,const RADIO_U8 *,RADIO_U16);
int WinSecPort(WIN_SEC_STATE *,RADIO_U64,RADIO_U64,const RADIO_U8 peer[6],int authorized);
int WinSecCanData(const WIN_SEC_STATE *,RADIO_U64,RADIO_U64,int group);
// Close on live owner; on uncertain firmware state the caller fences the link.
// Forget is used only after disconnect/fence and never grants a new generation.
int WinSecClose(WIN_SEC_STATE *,RADIO_U64,RADIO_U64);
void WinSecForget(WIN_SEC_STATE *);
#ifdef __cplusplus
}
#endif
