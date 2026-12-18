/* SPDX-License-Identifier: MIT */
#include <ntddk.h>
#include "N976nPinClient.h"
#include "IrqServicePolicy.h"

static EVT_WDF_IO_TARGET_QUERY_REMOVE PinQueryRemove;
static EVT_WDF_IO_TARGET_REMOVE_COMPLETE PinRemoveComplete;
static NTSTATUS PinQueryRemove(WDFIOTARGET Target)
{
    UNREFERENCED_PARAMETER(Target);
    /* First stop this dependent endpoint and release its kernel interface. */
    return STATUS_DEVICE_BUSY;
}
static VOID PinRemoveComplete(WDFIOTARGET Target)
{
    WdfIoTargetClose(Target);
}
NTSTATUS N976nPinBegin(N976N_PIN_CLIENT *Pin)
{
    N976N_TOUCH_PIN_STATE state={0};
    NTSTATUS status=Pin->Api.Snapshot(Pin->Api.Interface.Context,0,&state);
    if(!NT_SUCCESS(status))return status;
    if(!state.Generation || state.Armed || state.Faulted || !(state.Mask&1) ||
       state.Mask==MAXULONG)return STATUS_DEVICE_CONFIGURATION_ERROR;
    Pin->Generation=state.Generation;
    return STATUS_SUCCESS;
}
NTSTATUS N976nPinOpen(WDFDEVICE Device,N976N_PIN_CLIENT *Pin)
{
    PWSTR names=NULL;
    UNICODE_STRING name;
    WDF_IO_TARGET_OPEN_PARAMS options;
    NTSTATUS status;
    if(Pin->Target || Pin->Api.Interface.Context)return STATUS_DEVICE_BUSY;
    status=IoGetDeviceInterfaces(&N976nTouchPinDeviceGuid,NULL,0,&names);
    if(!NT_SUCCESS(status))return status;
    RtlInitUnicodeString(&name,names);
    if(!name.Length || names[name.Length/sizeof(WCHAR)+1]) {
        ExFreePool(names);
        return STATUS_DEVICE_CONFIGURATION_ERROR;
    }
    status=WdfIoTargetCreate(Device,WDF_NO_OBJECT_ATTRIBUTES,&Pin->Target);
    if(NT_SUCCESS(status)) {
        WDF_IO_TARGET_OPEN_PARAMS_INIT_OPEN_BY_NAME(&options,&name,GENERIC_READ);
        options.ShareAccess=FILE_SHARE_READ|FILE_SHARE_WRITE;
        options.EvtIoTargetQueryRemove=PinQueryRemove;
        options.EvtIoTargetRemoveComplete=PinRemoveComplete;
        status=WdfIoTargetOpen(Pin->Target,&options);
    }
    ExFreePool(names);
    if(NT_SUCCESS(status)) {
        status=WdfIoTargetQueryForInterface(Pin->Target,&N976nTouchPinQueryGuid,
                    &Pin->Api.Interface,sizeof(Pin->Api),N976N_TOUCH_PIN_VERSION,NULL);
        if(!NT_SUCCESS(status))RtlZeroMemory(&Pin->Api,sizeof(Pin->Api));
        else if(Pin->Api.Interface.Size!=sizeof(Pin->Api) ||
                Pin->Api.Interface.Version!=N976N_TOUCH_PIN_VERSION ||
                !Pin->Api.Interface.Context || !Pin->Api.Interface.InterfaceReference ||
                !Pin->Api.Interface.InterfaceDereference || !Pin->Api.Snapshot || !Pin->Api.SetGate)
            status=STATUS_DEVICE_PROTOCOL_ERROR;
    }
    if(NT_SUCCESS(status))status=N976nPinBegin(Pin);
    if(!NT_SUCCESS(status))N976nPinClose(Pin);
    return status;
}
NTSTATUS N976nPinSetGate(N976N_PIN_CLIENT *Pin,N976N_TOUCH_PIN_GATE Gate)
{
    if(!Pin->Generation || !Pin->Api.SetGate)return STATUS_DEVICE_NOT_READY;
    return Pin->Api.SetGate(Pin->Api.Interface.Context,Pin->Generation,Gate);
}
int N976nPinRead(N976N_PIN_CLIENT *Pin,ULONG Offset,ULONG *Value)
{
    N976N_TOUCH_PIN_STATE state={0};
    if(!Pin->Generation || !Pin->Api.Snapshot ||
       !NT_SUCCESS(Pin->Api.Snapshot(Pin->Api.Interface.Context,Pin->Generation,&state)) ||
       state.Generation!=Pin->Generation ||
       !N976nPinMaskMatches(state.Armed,state.OsEnabled,state.OsMasked,state.Faulted,state.Mask))return 0;
    switch(Offset) {
    case 0x20:*Value=state.Con;break;
    case 0x24:*Value=state.Dat;break;
    case 0x28:*Value=state.Pull;break;
    case 0x904:*Value=state.Mask;break;
    default:return 0;
    }
    return *Value!=MAXULONG;
}
VOID N976nPinClose(N976N_PIN_CLIENT *Pin)
{
    if(Pin->Api.Interface.InterfaceDereference)
        Pin->Api.Interface.InterfaceDereference(Pin->Api.Interface.Context);
    if(Pin->Target)WdfObjectDelete(Pin->Target);
    RtlZeroMemory(Pin,sizeof(*Pin));
}
