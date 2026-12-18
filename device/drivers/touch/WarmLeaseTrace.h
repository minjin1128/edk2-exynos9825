/* SPDX-License-Identifier: GPL-2.0-only
 * Last successful D0 entry in this driver load. The normal PnP path publishes
 * after it has started sensing and enabled sensor IRQ delivery. No HW access.
 */
#pragma once
typedef struct {
    ULONG Signature, Version, Bytes;
    volatile LONG Revision;
    ULONG CounterLow, CounterHigh, HandoffCrc, LdoBefore, LdoEnabled;
    ULONG PowerRequests, PowerResponses, PowerRetired;
} TOUCH_START_RECEIPT;
C_ASSERT(sizeof(TOUCH_START_RECEIPT)==48);
volatile TOUCH_START_RECEIPT N976nTouchStart = {0x32535457,1,sizeof(TOUCH_START_RECEIPT)};

static VOID RecordSuccessfulTouchStart(const N976N_TOUCH_HANDOFF *lease)
{
    InterlockedIncrement(&N976nTouchStart.Revision);
    N976nTouchStart.CounterLow = (ULONG)lease->BootCounter;
    N976nTouchStart.CounterHigh = (ULONG)(lease->BootCounter >> 32);
    N976nTouchStart.HandoffCrc = lease->Crc32;
    N976nTouchStart.LdoBefore = lease->LdoBefore;
    N976nTouchStart.LdoEnabled = lease->LdoEnabled;
    N976nTouchStart.PowerRequests = lease->PowerRequests;
    N976nTouchStart.PowerResponses = lease->PowerResponses;
    N976nTouchStart.PowerRetired = lease->PowerRetired;
    InterlockedIncrement(&N976nTouchStart.Revision);
}
