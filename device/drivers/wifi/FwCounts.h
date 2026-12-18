// SPDX-License-Identifier: MIT
#pragma once
enum FW_FIELD { FwRxFrame, FwRxNoBuf, FwRxFilter, FwRxUcast, FwRxFifoOverflow,
                FwRxNoScb, FwRxBadProto, FwRxBadSrc, FwRxBadDa, FwRxOverflow, FwFieldCount };
enum FW_SAMPLE_STATUS { FwNotSampled, FwParsed, FwRejected, FwTransport, FwMalformed,
                        FwUnknownVersion, FwUnavailable };
typedef struct FW_RX_COUNTERS {
    unsigned Status, WireVersion, UcodeType, Valid, Millis;
    int FirmwareStatus;
    unsigned Values[FwFieldCount];
} FW_RX_COUNTERS;
