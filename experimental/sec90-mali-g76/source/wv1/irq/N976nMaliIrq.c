/* SPDX-License-Identifier: GPL-2.0
 * N976N diagnostic KMDF binding. Adapted from MaliG76Probe.c by the
 * exynos-woa contributors and gahingwoo, see NOTICE. WV1 single fixed job.
 */
#include <ntddk.h>
#include <wdf.h>
#include "Probe.h"
#include "ClockShare.h"

#include "WvEngine.h"

typedef struct {
    PHYSICAL_ADDRESS Base[G76_WINDOWS];
    PVOID Mapping[G76_WINDOWS];
    BOOLEAN Prepared, Attempted, Active;
    WDFINTERRUPT Interrupt, MmuInterrupt, JobInterrupt;
    volatile LONG Unexpected;
    ULONG Vector, Irql, MemoryCount;
    G76ExtraIrq Extra[2];
    NTSTATUS Outcome, DmaStatus;
    WDFDMAENABLER Dma;
    WDFCOMMONBUFFER Block;
    PUCHAR Va;
    G76Address Bus;
    unsigned Started, Published;
    G76Io Power;
    unsigned Prior[486];
    WvReport Last;
} MP_DEVICE;
WDF_DECLARE_CONTEXT_TYPE_WITH_NAME(MP_DEVICE, MpContext)

DRIVER_INITIALIZE DriverEntry;
EVT_WDF_DRIVER_DEVICE_ADD MpEvtDeviceAdd;
EVT_WDF_DEVICE_PREPARE_HARDWARE MpEvtPrepareHardware;
EVT_WDF_DEVICE_RELEASE_HARDWARE MpEvtReleaseHardware;
EVT_WDF_DEVICE_D0_ENTRY_POST_INTERRUPTS_ENABLED MpEvtD0Entry;
static EVT_WDF_INTERRUPT_ISR MpIsr;
static EVT_WDF_DEVICE_QUERY_REMOVE MpQueryRemove;
static EVT_WDF_DEVICE_QUERY_STOP MpQueryStop;

static int MapPage(void *ctx, unsigned index)
{
    MP_DEVICE *c = (MP_DEVICE *)ctx;
    if (index >= G76_WINDOWS || !c->Prepared || c->Mapping[index] ||
        (G76Address)c->Base[index].QuadPart != G76Pa[index]) return 0;
    c->Mapping[index] = MmMapIoSpaceEx(c->Base[index], G76Len[index],
        ((index == G76_GPU || index == G76_MMU || index == G76_JOB) ? PAGE_READWRITE : PAGE_READONLY) | PAGE_NOCACHE);
    return c->Mapping[index] != NULL;
}

static G76Word ReadWord(void *ctx, unsigned index, unsigned offset)
{
    MP_DEVICE *c = (MP_DEVICE *)ctx;
    if (index >= G76_WINDOWS || !c->Mapping[index] ||
        (index == G76_MMU && !WvReadable(0x2000u+offset)) ||
        (index == G76_JOB && !WvReadable(0x1000u+offset)) ||
        (index == G76_TOP && offset != 0x140 && offset != 0x148) ||
        (offset & 3u) || offset > G76Len[index] - sizeof(ULONG)) return 0xffffffffu;
    return READ_REGISTER_ULONG((PULONG)((PUCHAR)c->Mapping[index] + offset));
}

static void UnmapPage(void *ctx, unsigned index)
{
    MP_DEVICE *c = (MP_DEVICE *)ctx;
    MmUnmapIoSpace(c->Mapping[index], G76Len[index]);
    c->Mapping[index] = NULL;
}

/* Defense in depth: no untyped write interface outside this translation unit. */
static int WriteGpu(void *ctx, unsigned offset, G76Word value)
{
    MP_DEVICE *c = (MP_DEVICE *)ctx;
    if (!c->Prepared || !c->Active || c->Unexpected || !c->Mapping[G76_GPU] || !G76Permitted(offset, value)) return 0;
    if (!G76Clock(&c->Power) || ReadWord(c,G76_GPU,0)!=G76_ID ||
        (offset==0x24 && ReadWord(c,G76_GPU,0x20)!=value)) return 0;
    WRITE_REGISTER_ULONG((PULONG)((PUCHAR)c->Mapping[G76_GPU] + offset), value);
    return 1;
}

static G76Address Time100ns(void)
{
    ULONGLONG qpc;
    return KeQueryInterruptTimePrecise(&qpc);
}

static void WaitStep(void)
{
    KeStallExecutionProcessor(10);
}


/* No unmask or test injection. A real IRQ is unexpected even if we were
 * already polling. The ISR touches neither DMA memory nor MMIO. */
static BOOLEAN MpIsr(WDFINTERRUPT irq, ULONG message)
{
    MP_DEVICE *c=MpContext(WdfInterruptGetDevice(irq));
    UNREFERENCED_PARAMETER(message);
    InterlockedExchange(&c->Unexpected,1);
    return FALSE;
}

static BOOLEAN ExpectedMemory(PCM_PARTIAL_RESOURCE_DESCRIPTOR r, unsigned index)
{
    return r && r->Type == CmResourceTypeMemory &&
           r->ShareDisposition == CmResourceShareDeviceExclusive &&
           r->Flags == ((index == G76_GPU || index == G76_MMU || index == G76_JOB) ? CM_RESOURCE_MEMORY_READ_WRITE : CM_RESOURCE_MEMORY_READ_ONLY);
}

NTSTATUS MpEvtPrepareHardware(WDFDEVICE Device, WDFCMRESLIST Raw, WDFCMRESLIST Translated)
{
    MP_DEVICE *c = MpContext(Device);
    unsigned i;
    ULONG count,first;
    if (c->Prepared) return STATUS_INVALID_DEVICE_STATE;
    RtlZeroMemory(c->Base, sizeof(c->Base));
    count=WdfCmResourceListGetCount(Raw);
    if (count!=WdfCmResourceListGetCount(Translated) ||
        count!=G76_WINDOWS+G76_IRQS)
        return STATUS_DEVICE_CONFIGURATION_ERROR;
    first=count-G76_IRQS;
    if (c->Attempted && first!=c->MemoryCount) return STATUS_INVALID_DEVICE_STATE;
    for (i = 0; i < G76_WINDOWS; ++i) {
        PCM_PARTIAL_RESOURCE_DESCRIPTOR r = WdfCmResourceListGetDescriptor(Raw, i);
        PCM_PARTIAL_RESOURCE_DESCRIPTOR t = WdfCmResourceListGetDescriptor(Translated, i);
        /* Only CMU_TOP overlaps TSP0/BAT0. The shared descriptor must
         * agree in both lists. The mapping itself remains strictly RO. */
        if (i == G76_TOP) {
            if (!N976nClockSharePreparePair(r,t)) return STATUS_DEVICE_CONFIGURATION_ERROR;
        } else if (!ExpectedMemory(r,i) || !ExpectedMemory(t,i)) {
            return STATUS_DEVICE_CONFIGURATION_ERROR;
        }
        if (!G76Resource(i, (G76Address)r->u.Memory.Start.QuadPart, (G76Address)t->u.Memory.Start.QuadPart,
                         r->u.Memory.Length, t->u.Memory.Length)) return STATUS_DEVICE_CONFIGURATION_ERROR;
        c->Base[i] = t->u.Memory.Start;
    }
    for (i=0; i<G76_IRQS; ++i) {
        PCM_PARTIAL_RESOURCE_DESCRIPTOR a=WdfCmResourceListGetDescriptor(Raw,first+i);
        PCM_PARTIAL_RESOURCE_DESCRIPTOR t=WdfCmResourceListGetDescriptor(Translated,first+i);
        if (!a || !t || a->Type!=CmResourceTypeInterrupt || t->Type!=CmResourceTypeInterrupt ||
            a->ShareDisposition!=CmResourceShareDeviceExclusive || t->ShareDisposition!=CmResourceShareDeviceExclusive ||
            a->Flags!=CM_RESOURCE_INTERRUPT_LEVEL_SENSITIVE || t->Flags!=CM_RESOURCE_INTERRUPT_LEVEL_SENSITIVE ||
            a->u.Interrupt.Vector!=G76Gsi[i] || t->u.Interrupt.Vector==0xffffffffu || !t->u.Interrupt.Vector || !t->u.Interrupt.Affinity ||
            t->u.Interrupt.Level<=DISPATCH_LEVEL || t->u.Interrupt.Level>15)
            return STATUS_DEVICE_CONFIGURATION_ERROR;
        if (!i) {
            c->Vector=t->u.Interrupt.Vector;
            c->Irql=t->u.Interrupt.Level;
        } else {
            G76ExtraIrq *e=&c->Extra[i-1];
            if (t->u.Interrupt.Vector==c->Vector ||
                (i==2 && t->u.Interrupt.Vector==c->Extra[0].Vector))
                return STATUS_DEVICE_CONFIGURATION_ERROR;
            e->RawGsi=a->u.Interrupt.Vector;
            e->Vector=t->u.Interrupt.Vector;
            e->Irql=t->u.Interrupt.Level;
        }
    }
    /* KMDF per-start objects. Explicit descriptor pairs, JOB is the third object. */
    {
        WDF_INTERRUPT_CONFIG config;
        NTSTATUS status;
        unsigned k;
        WDFINTERRUPT *handles[]={&c->Interrupt,&c->MmuInterrupt,&c->JobInterrupt};
        for(k=0;k<G76_IRQS;++k) {
            WDF_INTERRUPT_CONFIG_INIT(&config,MpIsr,NULL);
            config.PassiveHandling=FALSE;
            config.AutomaticSerialization=FALSE;
            config.InterruptRaw=WdfCmResourceListGetDescriptor(Raw,first+k);
            config.InterruptTranslated=WdfCmResourceListGetDescriptor(Translated,first+k);
            status=WdfInterruptCreate(Device,&config,WDF_NO_OBJECT_ATTRIBUTES,handles[k]);
            if(!NT_SUCCESS(status)) return status;
        }
    }
    c->MemoryCount=first;
    c->Prepared=TRUE;
    return STATUS_SUCCESS;
}

#include "Memory.h"

NTSTATUS MpEvtReleaseHardware(WDFDEVICE Device, WDFCMRESLIST Translated)
{
    MP_DEVICE *c = MpContext(Device);
    UNREFERENCED_PARAMETER(Translated);
    c->Prepared = FALSE;
    c->Interrupt = NULL;
    c->MmuInterrupt = NULL;
    c->JobInterrupt = NULL;
    RtlZeroMemory(c->Base, sizeof(c->Base));
    return STATUS_SUCCESS;
}

NTSTATUS MpEvtDeviceAdd(WDFDRIVER Driver, PWDFDEVICE_INIT DeviceInit)
{
    WDF_PNPPOWER_EVENT_CALLBACKS pnp;
    WDF_OBJECT_ATTRIBUTES attr;
    WDFDEVICE device;
    WDF_DMA_ENABLER_CONFIG dma;
    MP_DEVICE *c;
    NTSTATUS status;
    UNREFERENCED_PARAMETER(Driver);
    WDF_PNPPOWER_EVENT_CALLBACKS_INIT(&pnp);
    pnp.EvtDevicePrepareHardware = MpEvtPrepareHardware;
    pnp.EvtDeviceD0EntryPostInterruptsEnabled = MpEvtD0Entry;
    pnp.EvtDeviceReleaseHardware = MpEvtReleaseHardware;
    pnp.EvtDeviceQueryRemove=MpQueryRemove;
    pnp.EvtDeviceQueryStop=MpQueryStop;
    WdfDeviceInitSetPnpPowerEventCallbacks(DeviceInit, &pnp);
    N976nClockShareRegister(DeviceInit);
    WDF_OBJECT_ATTRIBUTES_INIT_CONTEXT_TYPE(&attr, MP_DEVICE);
    status=WdfDeviceCreate(&DeviceInit,&attr,&device);
    if (!NT_SUCCESS(status)) return status;
    c=MpContext(device);
    WdfDeviceSetAlignmentRequirement(device,G76_PAGE-1u);
    WDF_DMA_ENABLER_CONFIG_INIT(&dma,WdfDmaProfileScatterGather,G76_BYTES);
    dma.AddressWidthOverride=32;
    c->DmaStatus=WdfDmaEnablerCreate(device,&dma,WDF_NO_OBJECT_ATTRIBUTES,&c->Dma);
    /* A failed adapter is reported without acquiring the GPU. */
    return STATUS_SUCCESS;
}

NTSTATUS DriverEntry(PDRIVER_OBJECT DriverObject, PUNICODE_STRING RegistryPath)
{
    WDF_DRIVER_CONFIG config;
    WDF_DRIVER_CONFIG_INIT(&config, MpEvtDeviceAdd);
    return WdfDriverCreate(DriverObject, RegistryPath, WDF_NO_OBJECT_ATTRIBUTES, &config, WDF_NO_HANDLE);
}
