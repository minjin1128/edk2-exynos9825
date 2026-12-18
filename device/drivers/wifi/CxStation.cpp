#include "CxStation.h"

static EVT_WIFI_DEVICE_CREATE_ADAPTER CreateStation;
static EVT_WIFI_DEVICE_CREATE_WIFIDIRECTDEVICE CreateDirect;

_Use_decl_annotations_
static NTSTATUS
CreateStation(WDFDEVICE device, NETADAPTER_INIT *init)
{
    if (WifiAdapterInitGetType(init) != WIFI_ADAPTER_EXTENSIBLE_STATION)
        return STATUS_NOT_SUPPORTED;
    auto backend = &N976nCxStationDevice(device)->Backend;
    UCHAR mac[6]{};
    ULONGLONG run = 0;
    NTSTATUS status = backend->Prepare(backend->Context, &run, &mac);
    if (!NT_SUCCESS(status)) return status;

    if (!run || (mac[0] & 1) || !(mac[0]|mac[1]|mac[2]|mac[3]|mac[4]|mac[5])) {
        status = STATUS_INVALID_DEVICE_STATE;
    } else {
        NET_ADAPTER_DATAPATH_CALLBACKS callbacks;
        NET_ADAPTER_DATAPATH_CALLBACKS_INIT(&callbacks, backend->CreateTx, backend->CreateRx);
        NetAdapterInitSetDatapathCallbacks(init, &callbacks);
        NETADAPTER adapter;
        status = NetAdapterCreate(init, WDF_NO_OBJECT_ATTRIBUTES, &adapter);
        if (NT_SUCCESS(status)) status = WifiAdapterInitialize(adapter);
        if (NT_SUCCESS(status)) status = backend->Configure(backend->Context, run, adapter);
        if (NT_SUCCESS(status)) {
            NET_ADAPTER_LINK_LAYER_ADDRESS address;
            NET_ADAPTER_LINK_LAYER_ADDRESS_INIT(&address, sizeof(mac), mac);
            NetAdapterSetPermanentLinkLayerAddress(adapter, &address);
            NetAdapterSetCurrentLinkLayerAddress(adapter, &address);
            status = NetAdapterStart(adapter);
        }
    }
    backend->Release(backend->Context, run);
    return status;
}

_Use_decl_annotations_
static NTSTATUS
CreateDirect(WDFDEVICE device, WIFIDIRECT_DEVICE_INIT *init)
{
    UNREFERENCED_PARAMETER(device);
    UNREFERENCED_PARAMETER(init);
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
N976nCxRegisterStation(WDFDEVICE device, const N976N_CX_STATION_BACKEND *backend,
                       PFN_WIFI_DEVICE_SEND_COMMAND sendCommand)
{
    if (!backend || !backend->Prepare || !backend->Release || !backend->Configure ||
        !backend->CreateTx || !backend->CreateRx || !sendCommand)
        return STATUS_INVALID_PARAMETER;
    WDF_OBJECT_ATTRIBUTES attributes;
    WDF_OBJECT_ATTRIBUTES_INIT_CONTEXT_TYPE(&attributes, N976N_CX_STATION_DEVICE);
    PVOID ctx;
    NTSTATUS status = WdfObjectAllocateContext(device, &attributes, &ctx);
    if (status != STATUS_SUCCESS) return status == STATUS_OBJECT_NAME_EXISTS ? STATUS_ALREADY_REGISTERED : status;
    static_cast<N976N_CX_STATION_DEVICE *>(ctx)->Backend = *backend;
    WIFI_DEVICE_CONFIG config;
    WIFI_DEVICE_CONFIG_INIT(&config, WDI_VERSION_LATEST, sendCommand, CreateStation, CreateDirect);
    return WifiDeviceInitialize(device, &config);
}
