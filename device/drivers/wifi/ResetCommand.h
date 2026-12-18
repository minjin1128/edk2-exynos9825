#pragma once
#include "ResetTrace.h"

struct RESET_STAMP {
    unsigned Port, Transaction;
};

inline RESET_STAMP ResetStamp(const WDI_MESSAGE_HEADER *h)
{
    return h ? RESET_STAMP{h->PortId, h->TransactionId} : RESET_STAMP{~0u, 0};
}

inline void ResetEvent(RESET_STEP step, RESET_STAMP stamp, NTSTATUS status)
{
    ResetNote(step, stamp.Port, stamp.Transaction, static_cast<unsigned>(status));
}

// Take the correlation fields before returning the request to WiFiCx.
inline void ResetReply(WIFIREQUEST req, NTSTATUS status)
{
    UINT in=0, out=0;
    auto h=static_cast<WDI_MESSAGE_HEADER *>(WifiRequestGetInOutBuffer(req,&in,&out));
    const auto stamp=ResetStamp(h && in>=sizeof(*h) ? h : nullptr);
    const bool writable=h && in>=sizeof(*h) && out>=sizeof(*h);
    if (writable) h->Status=status;
    ResetEvent(ResetM3Enter,stamp,status);
    WifiRequestComplete(req,status,writable ? sizeof(*h) : 0);
    ResetEvent(ResetM3Returned,stamp,status);
}
