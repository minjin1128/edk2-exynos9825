// SPDX-License-Identifier: MIT
// Called after event bounds, version, interface and peer validation. Preserve
// association evidence through locally generated DISASSOC and flow teardown.
static void RecordJoinEvent(struct WIN_LINK *link, unsigned type, unsigned status,
                            unsigned reason, unsigned flags, int named)
{
    enum WIN_JOIN_EVENT_SLOT slot;
    if (link->State == WinLinkLeaving) return;
    switch (type) {
    case 0:  slot = WinJoinSetEvent; break;   // WLC_E_SET_SSID
    case 3:  slot = WinJoinAuthEvent; break;  // WLC_E_AUTH
    case 7:  slot = WinJoinAssocEvent; break; // WLC_E_ASSOC
    case 16: slot = WinJoinLinkEvent; break;  // WLC_E_LINK
    default: return;
    }

    WIN_JOIN_EVENT *event = &link->Progress.Events[slot];
    ++event->Count;
    event->Status = status;
    event->Reason = reason;
    event->Flags = flags;
    event->Named = (unsigned)named;
}

int WinLinkReadProgress(const struct WIN_LINK *link, RADIO_U64 run, RADIO_U64 assoc,
                        WIN_JOIN_PROGRESS *out)
{
    if (!link || !out || !run || !assoc || link->Run != run || link->Association != assoc ||
        link->Progress.Phase == WinJoinNone) return 0;
    *out = link->Progress;
    memcpy(out->TargetBssid,link->Peer,6);
    return 1;
}
