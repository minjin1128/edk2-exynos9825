// SPDX-License-Identifier: MIT
// BIND arms only this ACPI instance. Its volatile subkey expires on reboot.
// Registry failures are diagnostic only. PnP serializes these PASSIVE callbacks.
static ULONGLONG BindNonce(WDFDEVICE device)
{
    DECLARE_CONST_UNICODE_STRING(sub,L"WifiBind416");
    DECLARE_CONST_UNICODE_STRING(name,L"Nonce");
    WDFKEY hardware, arm;
    ULONGLONG nonce=0;
    ULONG length=0, type=0;
    if (NT_SUCCESS(WdfDeviceOpenRegistryKey(device,PLUGPLAY_REGKEY_DEVICE,
            KEY_READ,WDF_NO_OBJECT_ATTRIBUTES,&hardware))) {
        if (NT_SUCCESS(WdfRegistryOpenKey(hardware,&sub,KEY_QUERY_VALUE,WDF_NO_OBJECT_ATTRIBUTES,&arm))) {
            NTSTATUS s=WdfRegistryQueryValue(arm,&name,sizeof(nonce),&nonce,&length,&type);
            if (!NT_SUCCESS(s) || length!=sizeof(nonce) || type!=REG_QWORD) nonce=0;
            WdfRegistryClose(arm);
        }
        WdfRegistryClose(hardware);
    }
    return nonce;
}
static void BindSave(WDFDEVICE device,const BIND_POWER *r)
{
    DECLARE_CONST_UNICODE_STRING(name,L"PowerPath416");
    WDFKEY key;
    if (NT_SUCCESS(WdfDeviceOpenRegistryKey(device,PLUGPLAY_REGKEY_DEVICE,KEY_QUERY_VALUE|KEY_SET_VALUE,
                                           WDF_NO_OBJECT_ATTRIBUTES,&key))) {
        BIND_POWER previous;
        ULONG length=0, type=0;
        NTSTATUS read=WdfRegistryQueryValue(key,&name,sizeof(previous),&previous,&length,&type);
        if (!NT_SUCCESS(read) || type!=REG_BINARY || length!=sizeof(previous) ||
            previous.Magic!=BindPowerMagic || previous.Version!=BindPowerVersion || previous.Size!=sizeof(previous) ||
            previous.Nonce!=r->Nonce || !previous.FirstFailed)
            (void)WdfRegistryAssignValue(key,&name,REG_BINARY,sizeof(*r),(PVOID)r);
        WdfRegistryClose(key);
    }
}
static void BindStep(WDFDEVICE d,unsigned step,BOOLEAN returned,NTSTATUS status)
{
    BIND_POWER *r=&PortContext(d)->BindPower;
    if (!r->Nonce || r->FirstFailed) return;
    r->LastStep=step;
    r->Seen|=1u<<(step-1);
    if (returned) {
        r->Returned|=1u<<(step-1);
        r->Status[step-1]=(unsigned)status;
        if (!NT_SUCCESS(status)) {
            r->FirstFailed=step;
            r->FirstStatus=(unsigned)status;
        }
    }
    BindSave(d,r);
}
