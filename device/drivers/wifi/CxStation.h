#pragma once
#include <ntddk.h>
#include <wdf.h>
#include <netadaptercx.h>
#include <wificx.h>

// The one N97W0005 FDO owns the firmware run, interrupts and IOMMU domain.
// Prepare() acquires a run reference and supplies the real station MAC. Its
// Release() counterpart is called on every successful acquisition, including
// all failures between NetAdapterCreate and NetAdapterStart. Configure() sets
// the link/MTU and RX/TX capabilities of the implemented queues for that run.
struct N976N_CX_STATION_BACKEND {
    PVOID Context;
    NTSTATUS (*Prepare)(PVOID, ULONGLONG *, UCHAR (*)[6]);
    VOID (*Release)(PVOID, ULONGLONG);
    NTSTATUS (*Configure)(PVOID, ULONGLONG, NETADAPTER);
    PFN_NET_ADAPTER_CREATE_TXQUEUE CreateTx;
    PFN_NET_ADAPTER_CREATE_RXQUEUE CreateRx;
};

struct N976N_CX_STATION_DEVICE {
    N976N_CX_STATION_BACKEND Backend;
};
WDF_DECLARE_CONTEXT_TYPE_WITH_NAME(N976N_CX_STATION_DEVICE, N976nCxStationDevice)

// Call after WdfDeviceCreate and before returning from the net FDO's EvtDeviceAdd.
NTSTATUS N976nCxRegisterStation(WDFDEVICE Device, const N976N_CX_STATION_BACKEND *Backend,
                               PFN_WIFI_DEVICE_SEND_COMMAND SendCommand);
