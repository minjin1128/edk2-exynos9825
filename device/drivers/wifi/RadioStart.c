// SPDX-License-Identifier: MIT
#include "RadioStart.h"

enum { WlcUp = 2, WlcGetUp = 162, WlcGetVar = 262, WlcSetVar = 263 };
static const RADIO_U8 StockClmSha[32] = {
    0x2a,0x5e,0xf7,0xb1,0x9a,0x97,0xd9,0x4a,0x0b,0x75,0xe5,0x1d,0xed,0xd5,0x19,0x53,
    0x36,0xe4,0xa5,0x44,0x1a,0xed,0x8d,0xf9,0xcb,0xcf,0x8b,0xb1,0x30,0xf6,0xaa,0xe1
};

static void Put16(RADIO_U8 *data, RADIO_U16 value)
{
    data[0] = (RADIO_U8)value;
    data[1] = (RADIO_U8)(value >> 8);
}

static void Fill(RADIO_U8 *data, RADIO_U32 bytes, RADIO_U8 value)
{
    while (bytes--) *data++ = value;
}

static void Copy(RADIO_U8 *out, const RADIO_U8 *in, RADIO_U32 bytes)
{
    while (bytes--) *out++ = *in++;
}

static enum RADIO_STATUS Exchange(struct RADIO_RUN *r, const struct RADIO_PORT *p,
                                  RADIO_U32 cmd, const RADIO_U8 *input, RADIO_U16 inBytes,
                                  RADIO_U8 *out, RADIO_U16 capacity, RADIO_U16 *actual)
{
    *actual = 0;
    r->LastCommand = cmd;
    r->FirmwareStatus = 0;
    if (p->Owns(p->Context, r->Run) != 1) return r->Status = RadioTransportLost;
    if (r->Stage >= RadioCredits && p->HasReceiveCredits(p->Context, r->Run) != 1)
        return r->Status = RadioCreditsMissing;
    if (p->Exchange(p->Context, r->Run, cmd, input, inBytes, out, capacity,
                    actual, &r->FirmwareStatus) != 1 || p->Owns(p->Context, r->Run) != 1)
        return r->Status = RadioTransportLost;
    if (*actual > capacity) return r->Status = RadioBadReply;
    return r->Status = r->FirmwareStatus == 0 ? RadioOk : RadioFirmwareError;
}

enum RADIO_STATUS RadioReadMac(struct RADIO_RUN *r, const struct RADIO_PORT *p,
                               RADIO_U64 run)
{
    static const RADIO_U8 name[] = "cur_etheraddr";
    RADIO_U8 address[sizeof(name)] = {0};
    RADIO_U16 actual = 0;
    if (!r || !p || !p->Owns || !p->Exchange || !run || r->Stage != RadioIdle)
        return RadioBadCall;
    r->Run = run;
    r->Stage = RadioMac;
    if (Exchange(r, p, WlcGetVar, name, sizeof(name), address, sizeof(address), &actual) != RadioOk)
        return r->Status;
    RADIO_U8 any = 0;
    for (unsigned i = 0; i < 6; ++i) any |= address[i];
    if (actual < 6 || !any || (address[0] & 1)) return r->Status = RadioBadReply;
    Copy(r->Mac, address, sizeof(r->Mac));
    r->Stage = RadioMacRead;
    return RadioOk;
}

static enum RADIO_STATUS LoadClm(struct RADIO_RUN *r, const struct RADIO_PORT *p,
                                const RADIO_U8 *clm, RADIO_U8 *workspace)
{
    static const RADIO_U8 name[] = "clmload";
    RADIO_U16 actual;
    r->Stage = RadioClm;
    Copy(workspace, name, sizeof(name));
    while (r->ClmAccepted < RadioStockClmBytes) {
        RADIO_U32 remaining = RadioStockClmBytes - r->ClmAccepted;
        RADIO_U16 bytes = (RADIO_U16)(remaining > RadioChunkBytes ? RadioChunkBytes : remaining);
        /* KOR12 dhd_download_2_dongle rounds the header + data, before
           prepending the IOVAR name. Len excludes the wire padding. */
        RADIO_U16 padded = (RADIO_U16)((12 + bytes + 7) & ~7u);
        RADIO_U8 *body = workspace + sizeof(name);
        RADIO_U16 flags = 0x1000u;
        if (r->ClmAccepted == 0) flags |= 2;
        if (bytes == remaining) flags |= 4;
        Fill(body, padded, 0);
        Put16(body, flags);
        Put16(body + 2, 2);
        Put16(body + 4, bytes);
        Copy(body + 12, clm + r->ClmAccepted, bytes);
        if (Exchange(r, p, WlcSetVar, workspace, (RADIO_U16)(sizeof(name) + padded),
                     0, 0, &actual) != RadioOk) return r->Status;
        r->ClmAccepted += bytes;
    }
    return RadioOk;
}

static enum RADIO_STATUS CheckCountry(struct RADIO_RUN *r, const struct RADIO_PORT *p)
{
    static const RADIO_U8 name[] = "country";
    RADIO_U16 actual;
    r->Stage = RadioCountry;
    if (Exchange(r, p, WlcGetVar, name, sizeof(name), r->Country, sizeof(r->Country),
                 &actual) != RadioOk) return r->Status;
    /* KOR12 dhd_check_current_clm_data tests the built-in ccode at +8.
       #n is Samsung's uninitialized country. Country abbrev/rev are telemetry. */
    if (actual != sizeof(r->Country)) return r->Status = RadioBadReply;
    if (!r->Country[8] || (r->Country[8] == '#' && r->Country[9] == 'n' && r->Country[10] == 0))
        return r->Status = RadioCountryUnavailable;
    return RadioOk;
}

static enum RADIO_STATUS SubscribeAndRaise(struct RADIO_RUN *r, const struct RADIO_PORT *p)
{
    static const RADIO_U8 eventName[] = "event_msgs", one[4] = {1}, zero[4] = {0};
    RADIO_U8 command[sizeof(eventName) + 16];
    RADIO_U8 up[4] = {0};
    RADIO_U16 actual;
    Copy(command, eventName, sizeof(eventName));
    r->Stage = RadioReadMask;
    if (Exchange(r, p, WlcGetVar, eventName, sizeof(eventName), command + sizeof(eventName),
                 16, &actual) != RadioOk) return r->Status;
    if (actual != 16) return r->Status = RadioBadReply;
    command[sizeof(eventName) + (69 / 8)] |= (1u << (69 % 8));
    r->Stage = RadioWriteMask;
    if (Exchange(r, p, WlcSetVar, command, sizeof(command), 0, 0, &actual) != RadioOk)
        return r->Status;
    r->Stage = RadioRaise;
    if (Exchange(r, p, WlcUp, one, sizeof(one), 0, 0, &actual) != RadioOk) return r->Status;
    r->Stage = RadioReadUp;
    if (Exchange(r, p, WlcGetUp, zero, sizeof(zero), up, sizeof(up), &actual) != RadioOk)
        return r->Status;
    if (actual != sizeof(up) || up[0] != 1 || up[1] || up[2] || up[3])
        return r->Status = RadioBadReply;
    r->UpConfirmed = 1;
    return RadioOk;
}

static enum RADIO_STATUS SubmitScan(struct RADIO_RUN *r, const struct RADIO_PORT *p,
                                    RADIO_U8 *workspace)
{
    static const RADIO_U8 format[] = "scan_ver", name[] = "escan";
    RADIO_U8 reply[64] = {0};
    RADIO_U16 actual, bytes;
    r->Stage = RadioScanFormat;
    enum RADIO_STATUS rc = Exchange(r, p, WlcGetVar, format, sizeof(format),
                                    reply, sizeof(reply), &actual);
    if (rc == RadioFirmwareError && r->FirmwareStatus == -23) {
        /* BCME_UNSUPPORTED is the legacy v1 ABI. A timeout is ambiguous. */
        r->ScanVersion = 1;
    } else if (rc != RadioOk) {
        return r->Status;
    } else {
        /* The pinned S10e firmware and brcmfmac use successful scan_ver as
           feature discovery; scan interface major is not the request version. */
        r->ScanVersion = 2;
    }

    bytes = r->ScanVersion == 2 ? 80 : 72;
    Copy(workspace, name, sizeof(name));
    RADIO_U8 *envelope = workspace + sizeof(name);
    RADIO_U8 *params = envelope + 8;
    Fill(envelope, bytes, 0);
    Put16(envelope, r->ScanVersion);
    Put16(envelope + 4, 1); /* WL_SCAN_ACTION_START */
    Put16(envelope + 6, r->SyncId);
    if (r->ScanVersion == 2) {
        Put16(params, 2);
        Put16(params + 2, 72);
        Fill(params + 40, 6, 0xff);
        params[46] = 2; /* DOT11_BSSTYPE_ANY */
        params[48] = 1; /* WL_SCANFLAGS_PASSIVE */
        Fill(params + 52, 16, 0xff); /* nprobes, active/passive/home defaults */
    } else {
        Fill(params + 36, 6, 0xff);
        params[42] = 2;
        params[43] = 1;
        Fill(params + 44, 16, 0xff);
    }
    r->Stage = RadioSubmitScan;
    if (Exchange(r, p, WlcSetVar, workspace, (RADIO_U16)(sizeof(name) + bytes),
                 0, 0, &actual) != RadioOk) return r->Status;
    r->Stage = RadioAwaitEvents;
    return RadioOk;
}

enum RADIO_STATUS WinRadioPrepare(struct RADIO_RUN *r, const struct RADIO_PORT *p,
                                       const RADIO_U8 *clm, RADIO_U32 clmBytes,
                                       RADIO_U16 syncId, RADIO_U8 workspace[RadioMaxControlBytes])
{
    if (!r || !p || !p->Owns || !p->Exchange || !p->HasReceiveCredits ||
        !p->VerifyStockClm || !workspace || !syncId || r->Stage != RadioMacRead ||
        r->Status != RadioOk || !r->Run) return RadioBadCall;
    r->Stage = RadioCredits;
    r->SyncId = syncId;
    if (p->Owns(p->Context, r->Run) != 1) return r->Status = RadioTransportLost;
    if (p->HasReceiveCredits(p->Context, r->Run) != 1) return r->Status = RadioCreditsMissing;
    if (!clm || clmBytes != RadioStockClmBytes ||
        p->VerifyStockClm(p->Context, r->Run, clm, clmBytes, StockClmSha) != 1)
        return r->Status = RadioWrongBlob;
    if (LoadClm(r, p, clm, workspace) != RadioOk ||
        CheckCountry(r, p) != RadioOk ||
        SubscribeAndRaise(r, p) != RadioOk) return r->Status;
    return RadioOk;
}

enum RADIO_STATUS WinRadioScan(struct RADIO_RUN *r,const struct RADIO_PORT *p,
                               RADIO_U16 sync,RADIO_U8 *workspace)
{
    if (!r || !p || !workspace || !r->Run || !r->UpConfirmed || !sync) return RadioBadCall;
    r->SyncId=sync;
    return SubmitScan(r,p,workspace);
}

enum RADIO_STATUS RadioStartPassiveScan(struct RADIO_RUN *r,const struct RADIO_PORT *p,
                                       const RADIO_U8 *clm,RADIO_U32 count,
                                       RADIO_U16 sync,RADIO_U8 *workspace)
{
    enum RADIO_STATUS status=WinRadioPrepare(r,p,clm,count,sync,workspace);
    return status==RadioOk ? WinRadioScan(r,p,sync,workspace) : status;
}
