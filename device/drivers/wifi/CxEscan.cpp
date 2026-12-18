/* WiFiCx BSS conversion based on exynos-woa, copyright (c) 2026,
   exynos9810-woa contributors. See LICENSE-9820.txt. */
#include "CxEscan.h"

static constexpr ULONG ScanPoolTag = 'sB9N';
static constexpr ULONG FrameFixedBytes = 12;

_Use_decl_annotations_
NTSTATUS
N976nCxBuildBss(WDFDEVICE Device, WDI_PORT_ID Port, TLV_CONTEXT *Tlv,
                ULONGLONG ScanRun, ULONGLONG EventRun, USHORT SyncId,
                const UCHAR *Frame, SIZE_T FrameBytes,
                N976N_ESCAN_RESULT *Decoded, N976N_CX_BSS_REPORT *Out)
{
    if (!Decoded || !Out) return STATUS_INVALID_PARAMETER;
    if (Out->Memory) return STATUS_DEVICE_BUSY;
    *Out = {};
    *Decoded = N976nEscanInvalid;
    if (!Device || !Tlv || !Frame) return STATUS_INVALID_PARAMETER;
    if (!ScanRun || ScanRun != EventRun) return STATUS_CANCELLED;

    N976N_ESCAN_EVENT event{};
    *Decoded = N976nDecodeEscanEvent(Frame, FrameBytes, SyncId, &event);
    if (*Decoded != N976nEscanOk) return STATUS_SUCCESS;
    const N976N_ESCAN_BSS &bss = event.Bss;

    // The logical channel must be available for the required WDI channel TLV.
    // Only a 20 MHz chanspec's center channel is also its control channel.
    UCHAR channel = bss.ControlChannel;
    if (!channel && (bss.Chanspec & 0x3800) == 0x1000)
        channel = static_cast<UCHAR>(bss.Chanspec & 0xFF);
    const USHORT band = static_cast<USHORT>(bss.Chanspec & 0xC000);
    if (!channel || (band != 0 && band != 0xC000)) return STATUS_NOT_SUPPORTED;
    if (bss.IesLength > MAXUSHORT - FrameFixedBytes) return STATUS_INVALID_BUFFER_SIZE;

    WDI_BSS_ENTRY_CONTAINER entry{};
    WDI_INDICATION_BSS_ENTRY_LIST_PARAMETERS indication{};
    RtlCopyMemory(entry.BSSID.Address, bss.Bssid, sizeof(entry.BSSID.Address));
    entry.ChannelInfo.ChannelNumber = channel;
    entry.ChannelInfo.BandId = band ? WDI_BAND_ID_5000 : WDI_BAND_ID_2400;
    const LONG rssi = bss.RssiDbm;
    entry.SignalInfo.RSSI = rssi;
    entry.SignalInfo.LinkQuality = rssi <= -100 ? 0 : (rssi >= -50 ? 100 : 2 * (rssi + 100));

    UCHAR *body = nullptr;
    if (!bss.IesMalformed && bss.IesLength) {
        const ULONG bodyBytes = FrameFixedBytes + bss.IesLength;
        body = static_cast<UCHAR *>(ExAllocatePool2(POOL_FLAG_NON_PAGED, bodyBytes, ScanPoolTag));
        if (!body) return STATUS_INSUFFICIENT_RESOURCES;
        // A v109 BSS has no beacon TSF. Pool zero-initialization leaves TSF zero.
        body[8] = static_cast<UCHAR>(bss.BeaconPeriod);
        body[9] = static_cast<UCHAR>(bss.BeaconPeriod >> 8);
        body[10] = static_cast<UCHAR>(bss.Capability);
        body[11] = static_cast<UCHAR>(bss.Capability >> 8);
        RtlCopyMemory(body + FrameFixedBytes, bss.Ies, bss.IesLength);
        if (bss.Flags & 0x01) {
            entry.Optional.BeaconFrame_IsPresent = 1;
            entry.BeaconFrame.SimpleAssign(body, bodyBytes);
        } else {
            entry.Optional.ProbeResponseFrame_IsPresent = 1;
            entry.ProbeResponseFrame.SimpleAssign(body, bodyBytes);
        }
    }
    indication.Optional.DeviceDescriptor_IsPresent = 1;
    indication.DeviceDescriptor.SimpleAssign(&entry, 1);
    UCHAR *encoded = nullptr;
    ULONG bytes = 0;
    const NDIS_STATUS generated = GenerateWdiIndicationBssEntryList(
        &indication, sizeof(WDI_MESSAGE_HEADER), Tlv, &bytes, &encoded);
    if (body) ExFreePoolWithTag(body, ScanPoolTag);
    if (generated != NDIS_STATUS_SUCCESS) return STATUS_DATA_ERROR;
    if (!encoded || bytes < sizeof(WDI_MESSAGE_HEADER)) {
        if (encoded) FreeGenerated(encoded);
        return STATUS_INVALID_BUFFER_SIZE;
    }

    WDF_OBJECT_ATTRIBUTES attr;
    WDF_OBJECT_ATTRIBUTES_INIT(&attr);
    attr.ParentObject = Device;
    PVOID dest;
    WDFMEMORY memory;
    NTSTATUS status = WdfMemoryCreate(&attr, NonPagedPoolNx, ScanPoolTag, bytes, &memory, &dest);
    if (NT_SUCCESS(status)) {
        auto header = static_cast<WDI_MESSAGE_HEADER *>(dest);
        RtlZeroMemory(header, sizeof(*header));
        Out->Memory = memory;
        Out->Device = Device;
        Out->Run = ScanRun;
        Out->SyncId = SyncId;
        header->PortId = Port;
        header->Status = NDIS_STATUS_SUCCESS;
        RtlCopyMemory(header + 1, encoded + sizeof(*header), bytes - sizeof(*header));
    }
    FreeGenerated(encoded);
    return status;
}

_Use_decl_annotations_
VOID
N976nCxPublishBss(WDFDEVICE Device, ULONGLONG ScanRun, USHORT SyncId, N976N_CX_BSS_REPORT *Pending)
{
    if (!Pending || !Pending->Memory) return;
    const auto report = *Pending;
    *Pending = {};
    if (Device && Device == report.Device && ScanRun && ScanRun == report.Run && SyncId == report.SyncId)
        WifiDeviceReceiveIndication(Device, WDI_INDICATION_BSS_ENTRY_LIST, report.Memory);
    WdfObjectDelete(report.Memory);
}
