/* SPDX-License-Identifier: MIT. Same DPLL method and decoder as the WIN1 physical observer. */
#include <ntddk.h>
#include <wdf.h>
#include <acpiioct.h>
ULONG A55ReadPll(WDFDEVICE device, ULONG *raw)
{
    *raw=0;
    ACPI_EVAL_INPUT_BUFFER in={0};
    union { ULONGLONG align; UCHAR bytes[256]; } buffer={0};
    PACPI_EVAL_OUTPUT_BUFFER out=(PACPI_EVAL_OUTPUT_BUFFER)buffer.bytes;
    in.Signature=ACPI_EVAL_INPUT_BUFFER_SIGNATURE;
    RtlCopyMemory(in.MethodName,"DPLL",4);
    WDF_MEMORY_DESCRIPTOR input,output;
    WDF_MEMORY_DESCRIPTOR_INIT_BUFFER(&input,&in,sizeof(in));
    WDF_MEMORY_DESCRIPTOR_INIT_BUFFER(&output,&buffer,sizeof(buffer));
    WDF_REQUEST_SEND_OPTIONS options;
    WDF_REQUEST_SEND_OPTIONS_INIT(&options,WDF_REQUEST_SEND_OPTION_TIMEOUT);
    options.Timeout=WDF_REL_TIMEOUT_IN_MS(500);
    ULONG_PTR got=0;
    NTSTATUS status=WdfIoTargetSendIoctlSynchronously(WdfDeviceGetIoTarget(device),NULL,
                            IOCTL_ACPI_EVAL_METHOD,&input,&output,&options,&got);
    const size_t prefix=FIELD_OFFSET(ACPI_EVAL_OUTPUT_BUFFER,Argument)+FIELD_OFFSET(ACPI_METHOD_ARGUMENT,Data);
    if (!NT_SUCCESS(status) || got<prefix+0x90 || got>sizeof(buffer) ||
        out->Length<prefix+0x90 || out->Length>got || out->Signature!=ACPI_EVAL_OUTPUT_BUFFER_SIGNATURE ||
        out->Count!=1 || out->Argument[0].Type!=ACPI_METHOD_ARGUMENT_BUFFER ||
        out->Argument[0].DataLength!=0x90) return 0;
    ULONG words[0x90/4];
    RtlCopyMemory(words,out->Argument[0].Data,sizeof(words));
    if (words[0]!=0x314b434e || words[1]!=1) return 0;
    ULONG *a=words+2,*b=words+19;
    if (a[0]!=b[0] || a[1]!=b[1] || ((a[0]|a[1])&0x10000) || (a[0]&1) ||
        a[1]==MAXULONG) return 0;
    ULONG src=(a[1]&1)?2:3, v=a[src];
    if (v!=b[src] || v==MAXULONG || (v&0xa0000090)!=0xa0000010) return 0;
    *raw=v;
    ULONG m=(v>>16)&1023,p=(v>>8)&63,s=v&7;
    if (!m || !p) return 0;
    ULONG divisor=p<<s;
    return (26000*m)%divisor ? 0 : (26000*m)/divisor;
}

