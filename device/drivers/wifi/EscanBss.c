/* BCM4375 scan result parsing adapted from exynos-woa; see LICENSE-9820.txt.
 * Copyright (c) 2026, exynos9810-woa contributors. */
#include "EscanBss.h"

/* Numeric wire fields follow BCM4375 wl_escan_result / wl_bss_info v109.
 * The LE fields can begin at unaligned addresses in an event buffer. */
enum {
    EscanHeader = 12,
    BssMinimum = 128,
    BssLength = 4,
    BssBssid = 8,
    BssBeaconPeriod = 14,
    BssCapability = 16,
    BssSsidLength = 18,
    BssSsid = 19,
    BssChanspec = 72,
    BssRssi = 78,
    BssControlChannel = 88,
    BssFlags = 96,
    BssIeOffset = 116,
    BssIeLength = 120
};

static uint16_t
ReadLe16(const uint8_t *Data)
{
    return (uint16_t)(Data[0] | ((uint16_t)Data[1] << 8));
}

static uint32_t
ReadLe32(const uint8_t *Data)
{
    return (uint32_t)ReadLe16(Data) | ((uint32_t)ReadLe16(Data + 2) << 16);
}

static int
CompleteIes(const uint8_t *Data, uint32_t Bytes)
{
    while (Bytes != 0) {
        uint32_t ElementBytes;
        if (Bytes < 2) {
            return 0;
        }
        ElementBytes = 2U + Data[1];
        if (ElementBytes > Bytes) {
            return 0;
        }
        Data += ElementBytes;
        Bytes -= ElementBytes;
    }
    return 1;
}

N976N_ESCAN_RESULT
N976nDecodePartialEscan(const uint8_t *Data, size_t DataLength,
                        uint16_t ExpectedSyncId, N976N_ESCAN_BSS *Bss)
{
    const N976N_ESCAN_BSS Empty = {0};
    const uint8_t *Record;
    uint32_t Bytes, RecordBytes, IeOffset, IeBytes;
    uint16_t Rssi;

    if (Bss == NULL) {
        return N976nEscanInvalid;
    }
    *Bss = Empty;
    if (Data == NULL || DataLength < EscanHeader) {
        return N976nEscanInvalid;
    }
    Bytes = ReadLe32(Data);
    if (Bytes > DataLength || Bytes < EscanHeader + BssMinimum ||
        ReadLe16(Data + 10) != 1) {
        return N976nEscanInvalid;
    }
    if (ReadLe16(Data + 8) != ExpectedSyncId) {
        return N976nEscanDifferentScan;
    }
    Record = Data + EscanHeader;
    RecordBytes = Bytes - EscanHeader;
    if (ReadLe32(Record + BssLength) != RecordBytes) {
        return N976nEscanInvalid;
    }
    if (ReadLe32(Record) != 109) {
        return N976nEscanUnknownBssVersion;
    }
    if (Record[BssSsidLength] > 32) {
        return N976nEscanInvalid;
    }

    Bss->EnvelopeVersion = ReadLe32(Data + 4);
    Bss->Bssid = Record + BssBssid;
    Bss->Ssid = Record + BssSsid;
    Bss->SsidLength = Record[BssSsidLength];
    Bss->BeaconPeriod = ReadLe16(Record + BssBeaconPeriod);
    Bss->Capability = ReadLe16(Record + BssCapability);
    Bss->Chanspec = ReadLe16(Record + BssChanspec);
    Bss->ControlChannel = Record[BssControlChannel];
    Bss->Flags = Record[BssFlags];
    Rssi = ReadLe16(Record + BssRssi);
    Bss->RssiDbm = Rssi <= 32767 ? (int16_t)Rssi : (int16_t)((int32_t)Rssi - 65536);

    IeOffset = ReadLe16(Record + BssIeOffset);
    IeBytes = ReadLe32(Record + BssIeLength);
    if (IeBytes != 0) {
        if (IeOffset < BssMinimum || IeOffset > RecordBytes ||
            IeBytes > RecordBytes - IeOffset || !CompleteIes(Record + IeOffset, IeBytes)) {
            Bss->IesMalformed = 1;
        } else {
            Bss->Ies = Record + IeOffset;
            Bss->IesLength = IeBytes;
        }
    }
    return N976nEscanOk;
}

static uint16_t
ReadBe16(const uint8_t *Data)
{
    return (uint16_t)(((uint16_t)Data[0] << 8) | Data[1]);
}

static uint32_t
ReadBe32(const uint8_t *Data)
{
    return ((uint32_t)ReadBe16(Data) << 16) | ReadBe16(Data + 2);
}

N976N_ESCAN_RESULT
N976nDecodeEscanEvent(const uint8_t *Frame, size_t FrameBytes,
                      uint16_t ExpectedSyncId, N976N_ESCAN_EVENT *Event)
{
    const N976N_ESCAN_EVENT Empty = {0};
    const uint8_t *Payload;
    size_t HeaderBytes, Available;
    uint32_t DataBytes, ResultBytes;
    uint16_t EventVersion;

    if (Event == NULL) {
        return N976nEscanInvalid;
    }
    *Event = Empty;
    if (Frame == NULL || FrameBytes < 14) {
        return N976nEscanInvalid;
    }
    if (ReadBe16(Frame + 12) != 0x886c) {
        return N976nEscanUnrelatedEvent;
    }
    if (FrameBytes < 24) {
        return N976nEscanInvalid;
    }
    if (ReadBe16(Frame + 14) != 0x8001 || Frame[19] != 0x00 ||
        Frame[20] != 0x10 || Frame[21] != 0x18 || ReadBe16(Frame + 22) != 1) {
        return N976nEscanUnrelatedEvent;
    }
    if (FrameBytes < 26) {
        return N976nEscanInvalid;
    }
    EventVersion = ReadBe16(Frame + 24);
    if (EventVersion == 2) {
        HeaderBytes = 72;
    } else if (EventVersion == 1) {
        HeaderBytes = 70;  /* wl_event_msg_v1_t lacks ifidx and bsscfgidx */
    } else {
        return N976nEscanUnknownEventVersion;
    }
    if (FrameBytes < HeaderBytes) {
        return N976nEscanInvalid;
    }
    /* Stock DHD documents that bcmeth.length is not always set properly.
     * Use the completion extent and the inner message's BE data length. */
    DataBytes = ReadBe32(Frame + 44);
    Available = FrameBytes - HeaderBytes;
    if (DataBytes > Available || (Available != DataBytes && Available - DataBytes != 2)) {
        return N976nEscanInvalid;
    }
    if (ReadBe32(Frame + 28) != 69) {
        return N976nEscanUnrelatedEvent;
    }
    Event->Status = ReadBe32(Frame + 32);
    Event->Reason = ReadBe32(Frame + 36);
    Payload = Frame + HeaderBytes;
    if (Event->Status == 8) {
        return N976nDecodePartialEscan(Payload, DataBytes, ExpectedSyncId, &Event->Bss);
    }
    if (DataBytes == 0) {
        return N976nEscanUncorrelatedStatus;
    }
    if (DataBytes < EscanHeader) {
        return N976nEscanInvalid;
    }
    ResultBytes = ReadLe32(Payload);
    if (ResultBytes < EscanHeader || ResultBytes > DataBytes) {
        return N976nEscanInvalid;
    }
    if (ReadLe16(Payload + 8) != ExpectedSyncId) {
        return N976nEscanDifferentScan;
    }
    return Event->Status == 0 ? N976nEscanCompleted : N976nEscanFirmwareStatus;
}
