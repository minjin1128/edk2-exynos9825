/* SPDX-License-Identifier: MIT. GpioClx owns the GIC parent; this driver owns GPA1.0. */
#include <ntddk.h>
#include <wdf.h>
#include <gpioclx.h>
#include "../sec90-touch-irq1-trace1/N976nTouchPinInterface.h"
#include "Pin.h"
#define IRQ1_TRACE_MODULE 1
#include "../sec90-touch-irq1-trace1/Irq1Trace.h"

typedef struct {
    KSPIN_LOCK lock;
    volatile LONG lockLevel;     /* Immutable once first resources are accepted. */
    PULONG aperture[4];
    PinState pin;
    PinIo io;
} Controller;
WDF_DECLARE_CONTEXT_TYPE_WITH_NAME(Controller, Dev)
typedef struct { Controller *controller; } ClxContext;
#define CTRL(c) (((ClxContext *)(c))->controller)

static const ULONG addresses[] = {0x15850020,0x15850704,0x15850904,0x15850a04};
static const ULONG lengths[] = {12,4,4,4};

static uint32_t mmio_read(void *ctx, PinRegister reg)
{
    Controller *c = ctx;
    PULONG word = reg <= PinPull ? c->aperture[0] + reg : c->aperture[reg - PinTrigger + 1];
    return READ_REGISTER_ULONG(word);
}

static void mmio_write(void *ctx, PinRegister reg, uint32_t value)
{
    Controller *c = ctx;
    if (reg == PinMask) WRITE_REGISTER_ULONG(c->aperture[2],value);
    else if (reg == PinPending && value == 1) WRITE_REGISTER_ULONG(c->aperture[3],1);
}

/* One physical parent, one private lock. No call back into GpioClx or the
 * passive child while holding it. The IRQL is fixed for the object's lifetime.
 * Preparation refuses resource rebalance to a different parent DIRQL. */
static KIRQL lock_pin(Controller *c)
{
    KIRQL old = KeGetCurrentIrql(), raised;
    KIRQL target = (KIRQL)ReadAcquire(&c->lockLevel);
    if (target > old) KeRaiseIrql(target,&raised);
    KeAcquireSpinLockAtDpcLevel(&c->lock);
    return old;
}

static void unlock_pin(Controller *c, KIRQL old)
{
    KeReleaseSpinLockFromDpcLevel(&c->lock);
    if (KeGetCurrentIrql() > old) KeLowerIrql(old);
}

static NTSTATUS result(bool ok)
{
    return ok ? STATUS_SUCCESS : STATUS_DEVICE_HARDWARE_ERROR;
}

GPIO_CLIENT_PREPARE_CONTROLLER Prepare;
GPIO_CLIENT_RELEASE_CONTROLLER Release;
GPIO_CLIENT_START_CONTROLLER Start;
GPIO_CLIENT_STOP_CONTROLLER Stop;
GPIO_CLIENT_QUERY_CONTROLLER_BASIC_INFORMATION Basic;
GPIO_CLIENT_ENABLE_INTERRUPT Enable;
GPIO_CLIENT_DISABLE_INTERRUPT Disable;
GPIO_CLIENT_MASK_INTERRUPTS Mask;
GPIO_CLIENT_UNMASK_INTERRUPT Unmask;
GPIO_CLIENT_QUERY_ACTIVE_INTERRUPTS Active;
GPIO_CLIENT_QUERY_ENABLED_INTERRUPTS Enabled;
GPIO_CLIENT_CLEAR_ACTIVE_INTERRUPTS Clear;

_Use_decl_annotations_ NTSTATUS Prepare(WDFDEVICE device,PVOID context,WDFCMRESLIST raw,WDFCMRESLIST translated)
{
    Controller *c = Dev(device);
    if (WdfCmResourceListGetCount(raw) != 5 || WdfCmResourceListGetCount(translated) != 5)
        return STATUS_DEVICE_CONFIGURATION_ERROR;
    for (ULONG i=0;i<4;i++) {
        PCM_PARTIAL_RESOURCE_DESCRIPTOR a=WdfCmResourceListGetDescriptor(raw,i);
        PCM_PARTIAL_RESOURCE_DESCRIPTOR b=WdfCmResourceListGetDescriptor(translated,i);
        USHORT flags=i<2 ? CM_RESOURCE_MEMORY_READ_ONLY : CM_RESOURCE_MEMORY_READ_WRITE;
        if (!a || !b || a->Type!=CmResourceTypeMemory || b->Type!=CmResourceTypeMemory ||
            a->ShareDisposition!=CmResourceShareDeviceExclusive || b->ShareDisposition!=CmResourceShareDeviceExclusive ||
            a->Flags!=flags || b->Flags!=flags || a->u.Memory.Start.QuadPart!=addresses[i] ||
            b->u.Memory.Start.QuadPart!=addresses[i] || a->u.Memory.Length!=lengths[i] ||
            b->u.Memory.Length!=lengths[i])
            return STATUS_DEVICE_CONFIGURATION_ERROR;
    }
    PCM_PARTIAL_RESOURCE_DESCRIPTOR a=WdfCmResourceListGetDescriptor(raw,4);
    PCM_PARTIAL_RESOURCE_DESCRIPTOR b=WdfCmResourceListGetDescriptor(translated,4);
    if (!a || !b || a->Type!=CmResourceTypeInterrupt || b->Type!=CmResourceTypeInterrupt ||
        a->ShareDisposition!=CmResourceShareDeviceExclusive || b->ShareDisposition!=CmResourceShareDeviceExclusive ||
        a->Flags!=CM_RESOURCE_INTERRUPT_LEVEL_SENSITIVE || b->Flags!=CM_RESOURCE_INTERRUPT_LEVEL_SENSITIVE ||
        a->u.Interrupt.Vector!=45 || !b->u.Interrupt.Vector || b->u.Interrupt.Level<=DISPATCH_LEVEL ||
        b->u.Interrupt.Level>=HIGH_LEVEL)
        return STATUS_DEVICE_CONFIGURATION_ERROR;
    LONG level=(LONG)b->u.Interrupt.Level;
    LONG oldLevel=InterlockedCompareExchange(&c->lockLevel,level,0);
    if (oldLevel && oldLevel!=level) return STATUS_DEVICE_CONFIGURATION_ERROR;
    PULONG pages[4]={0};
    for (ULONG i=0;i<4;i++) {
        PHYSICAL_ADDRESS addr; addr.QuadPart=addresses[i];
        pages[i]=MmMapIoSpaceEx(addr,lengths[i],PAGE_NOCACHE|(i<2 ? PAGE_READONLY : PAGE_READWRITE));
        if (!pages[i]) {
            while (i>0) {--i; MmUnmapIoSpace(pages[i],lengths[i]);}
            return STATUS_INSUFFICIENT_RESOURCES;
        }
    }
    KIRQL irql=lock_pin(c);
    bool occupied=c->aperture[0]!=NULL;
    if (!occupied) {
        RtlCopyMemory(c->aperture,pages,sizeof(pages));
        CTRL(context)=c;
    }
    unlock_pin(c,irql);
    if (!occupied) return STATUS_SUCCESS;
    for (ULONG i=0;i<4;i++) MmUnmapIoSpace(pages[i],lengths[i]);
    return STATUS_INVALID_DEVICE_STATE;
}

_Use_decl_annotations_ NTSTATUS Release(WDFDEVICE device,PVOID context)
{
    Controller *c=Dev(device);
    UNREFERENCED_PARAMETER(context);
    if (!ReadAcquire(&c->lockLevel)) return STATUS_SUCCESS;
    PULONG oldPages[4];
    KIRQL irql=lock_pin(c);
    bool ok=PinStop(&c->pin,&c->io);
    RtlCopyMemory(oldPages,c->aperture,sizeof(oldPages));
    RtlZeroMemory(c->aperture,sizeof(c->aperture));
    unlock_pin(c,irql);
    for (ULONG i=0;i<4;i++) if (oldPages[i]) MmUnmapIoSpace(oldPages[i],lengths[i]);
    return result(ok);
}

_Use_decl_annotations_ NTSTATUS Start(PVOID context,BOOLEAN restore,WDF_POWER_DEVICE_STATE previous)
{
    UNREFERENCED_PARAMETER(previous);
    Controller *c=CTRL(context);
    if (!c) return STATUS_DEVICE_NOT_READY;
    KIRQL irql=lock_pin(c);
    bool ok=c->aperture[0] && PinStart(&c->pin,&c->io,restore!=FALSE);
    unlock_pin(c,irql);
    return result(ok);
}

_Use_decl_annotations_ NTSTATUS Stop(PVOID context,BOOLEAN save,WDF_POWER_DEVICE_STATE target)
{
    UNREFERENCED_PARAMETER(save); UNREFERENCED_PARAMETER(target);
    Controller *c=CTRL(context);
    if (!c) return STATUS_SUCCESS;
    KIRQL irql=lock_pin(c);
    bool ok=PinStop(&c->pin,&c->io);
    unlock_pin(c,irql);
    return result(ok);
}

_Use_decl_annotations_ NTSTATUS Basic(PVOID context,PCLIENT_CONTROLLER_BASIC_INFORMATION info)
{
    UNREFERENCED_PARAMETER(context);
    RtlZeroMemory(info,sizeof(*info));
    info->Version=GPIO_CONTROLLER_BASIC_INFORMATION_VERSION;
    info->Size=sizeof(*info);
    info->TotalPins=1;
    info->NumberOfPinsPerBank=1;
    info->Flags.MemoryMappedController=1;
    return STATUS_SUCCESS;
}

static bool valid_level(PGPIO_ENABLE_INTERRUPT_PARAMETERS p)
{
    return PinOwned(p->BankId,p->PinNumber) && !p->Flags.AsULONG &&
           p->InterruptMode==LevelSensitive && p->Polarity==InterruptActiveLow &&
           p->PullConfiguration==GPIO_PIN_PULL_CONFIGURATION_DEFAULT &&
           !p->VendorDataLength && !p->DebounceTimeout;
}

/* Snapshot only driver-owned memory under the original pin lock. Each
 * return is paired with its callback entry, including rejected parameters. */
static ULONG trace_pin_bits(const PinState *pin)
{
    return (ULONG)pin->powered | ((ULONG)pin->connected << 1) |
           ((ULONG)pin->clxMasked << 2) | ((ULONG)pin->consumerArmed << 3) |
           ((ULONG)pin->fault << 4);
}

static NTSTATUS trace_invalid(IRQ1_TRACE_EVENT event, LONG64 entry)
{
    TraceIrqEvent(event, entry, STATUS_INVALID_PARAMETER, MAXULONGLONG, 0);
    return STATUS_INVALID_PARAMETER;
}

_Use_decl_annotations_ NTSTATUS Enable(PVOID context,PGPIO_ENABLE_INTERRUPT_PARAMETERS p)
{
    LONG64 entry=TraceIrqEvent(TraceEnableEnter,0,0,p->BankId,p->PinNumber);
    Controller *c=CTRL(context);
    if (!c || !valid_level(p)) return trace_invalid(TraceEnableExit,entry);
    KIRQL irql=lock_pin(c);
    bool ok=PinConnect(&c->pin,&c->io,true);
    ULONG bits=trace_pin_bits(&c->pin);
    ULONGLONG generation=c->pin.generation;
    unlock_pin(c,irql);
    NTSTATUS status=result(ok);
    TraceIrqEvent(TraceEnableExit,entry,status,bits,generation);
    return status;
}

_Use_decl_annotations_ NTSTATUS Disable(PVOID context,PGPIO_DISABLE_INTERRUPT_PARAMETERS p)
{
    LONG64 entry=TraceIrqEvent(TraceDisableEnter,0,0,p->BankId,p->PinNumber);
    Controller *c=CTRL(context);
    if (!c || !PinOwned(p->BankId,p->PinNumber)) return trace_invalid(TraceDisableExit,entry);
    KIRQL irql=lock_pin(c);
    bool ok=PinConnect(&c->pin,&c->io,false);
    ULONG bits=trace_pin_bits(&c->pin);
    ULONGLONG generation=c->pin.generation;
    unlock_pin(c,irql);
    NTSTATUS status=result(ok);
    TraceIrqEvent(TraceDisableExit,entry,status,bits,generation);
    return status;
}

_Use_decl_annotations_ NTSTATUS Mask(PVOID context,PGPIO_MASK_INTERRUPT_PARAMETERS p)
{
    LONG64 entry=TraceIrqEvent(TraceMaskEnter,0,0,p->BankId,p->PinMask);
    Controller *c=CTRL(context);
    p->FailedMask=p->PinMask;
    if (!c || !PinOwnedMask(p->BankId,p->PinMask)) return trace_invalid(TraceMaskExit,entry);
    KIRQL irql=lock_pin(c);
    bool ok=PinClxMask(&c->pin,&c->io,true);
    ULONG bits=trace_pin_bits(&c->pin);
    ULONGLONG generation=c->pin.generation;
    unlock_pin(c,irql);
    if (ok) p->FailedMask=0;
    NTSTATUS status=result(ok);
    TraceIrqEvent(TraceMaskExit,entry,status,bits,generation);
    return status;
}

_Use_decl_annotations_ NTSTATUS Unmask(PVOID context,PGPIO_ENABLE_INTERRUPT_PARAMETERS p)
{
    LONG64 entry=TraceIrqEvent(TraceUnmaskEnter,0,0,p->BankId,p->PinNumber);
    Controller *c=CTRL(context);
    if (!c || !PinOwned(p->BankId,p->PinNumber)) return trace_invalid(TraceUnmaskExit,entry);
    KIRQL irql=lock_pin(c);
    bool ok=PinClxMask(&c->pin,&c->io,false);
    ULONG bits=trace_pin_bits(&c->pin);
    ULONGLONG generation=c->pin.generation;
    unlock_pin(c,irql);
    NTSTATUS status=result(ok);
    TraceIrqEvent(TraceUnmaskExit,entry,status,bits,generation);
    return status;
}

_Use_decl_annotations_ NTSTATUS Active(PVOID context,PGPIO_QUERY_ACTIVE_INTERRUPTS_PARAMETERS p)
{
    Controller *c=CTRL(context);
    p->ActiveMask=0;
    if (!c || p->BankId) return STATUS_INVALID_PARAMETER;
    if (!(p->EnabledMask & 1)) return STATUS_SUCCESS;
    KIRQL irql=lock_pin(c);
    bool enable,pending;
    bool ok=PinReadInterrupt(&c->pin,&c->io,&enable,&pending);
    unlock_pin(c,irql);
    if (ok && pending) p->ActiveMask=1;
    return result(ok);
}

_Use_decl_annotations_ NTSTATUS Enabled(PVOID context,PGPIO_QUERY_ENABLED_INTERRUPTS_PARAMETERS p)
{
    Controller *c=CTRL(context);
    p->EnabledMask=0;
    if (!c || p->BankId) return STATUS_INVALID_PARAMETER;
    KIRQL irql=lock_pin(c);
    bool enable,pending;
    bool ok=PinReadInterrupt(&c->pin,&c->io,&enable,&pending);
    unlock_pin(c,irql);
    if (ok && enable) p->EnabledMask=1;
    return result(ok);
}

_Use_decl_annotations_ NTSTATUS Clear(PVOID context,PGPIO_CLEAR_ACTIVE_INTERRUPTS_PARAMETERS p)
{
    Controller *c=CTRL(context);
    p->FailedClearMask=p->ClearActiveMask;
    if (!c || !PinOwnedMask(p->BankId,p->ClearActiveMask)) return STATUS_INVALID_PARAMETER;
    KIRQL irql=lock_pin(c);
    bool ok=PinClear(&c->pin,&c->io);
    unlock_pin(c,irql);
    if (ok) p->FailedClearMask=0;
    return result(ok);
}

static NTSTATUS Snapshot(PVOID context,ULONGLONG generation,N976N_TOUCH_PIN_STATE *state)
{
    if (!state || KeGetCurrentIrql()!=PASSIVE_LEVEL) return STATUS_INVALID_PARAMETER;
    RtlZeroMemory(state,sizeof(*state));
    Controller *c=Dev((WDFDEVICE)context);
    if (!ReadAcquire(&c->lockLevel)) return STATUS_DEVICE_NOT_READY;
    PinSnapshot s;
    KIRQL irql=lock_pin(c);
    bool ok=PinReadState(&c->pin,&c->io,generation,&s);
    if (ok) {
        state->Generation=c->pin.generation;
        state->Con=s.con; state->Dat=s.data; state->Pull=s.pull; state->Mask=s.mask;
        state->Armed=c->pin.consumerArmed; state->OsEnabled=c->pin.connected;
        state->OsMasked=c->pin.clxMasked; state->Faulted=c->pin.fault;
    }
    unlock_pin(c,irql);
    return ok ? STATUS_SUCCESS : STATUS_DEVICE_NOT_READY;
}

static NTSTATUS SetGate(PVOID context,ULONGLONG generation,N976N_TOUCH_PIN_GATE gate)
{
    if (KeGetCurrentIrql()!=PASSIVE_LEVEL || (ULONG)gate>N976nTouchPinFault)
        return STATUS_INVALID_PARAMETER;
    Controller *c=Dev((WDFDEVICE)context);
    if (!ReadAcquire(&c->lockLevel)) return STATUS_DEVICE_NOT_READY;
    KIRQL irql=lock_pin(c);
    bool ok=PinSetGate(&c->pin,&c->io,generation,gate==N976nTouchPinArm,gate==N976nTouchPinFault);
    unlock_pin(c,irql);
    return result(ok);
}

static VOID Ref(PVOID ctx) {WdfObjectReference((WDFDEVICE)ctx);}
static VOID Unref(PVOID ctx) {WdfObjectDereference((WDFDEVICE)ctx);}

EVT_WDF_DRIVER_DEVICE_ADD Add;
_Use_decl_annotations_ NTSTATUS Add(WDFDRIVER driver,PWDFDEVICE_INIT init)
{
    WDF_OBJECT_ATTRIBUTES attr;
    NTSTATUS status=GPIO_CLX_ProcessAddDevicePreDeviceCreate(driver,init,&attr);
    if (!NT_SUCCESS(status)) return status;
    WDFDEVICE device;
    status=WdfDeviceCreate(&init,&attr,&device);
    if (!NT_SUCCESS(status)) return status;
    WDF_OBJECT_ATTRIBUTES_INIT_CONTEXT_TYPE(&attr,Controller);
    Controller *c=NULL;
    status=WdfObjectAllocateContext(device,&attr,(PVOID *)&c);
    if (!NT_SUCCESS(status)) return status;
    KeInitializeSpinLock(&c->lock);
    c->io=(PinIo){c,mmio_read,mmio_write};
    status=GPIO_CLX_ProcessAddDevicePostDeviceCreate(driver,device);
    if (!NT_SUCCESS(status)) return status;
    N976N_TOUCH_PIN_INTERFACE pin={0};
    pin.Interface.Size=sizeof(pin);
    pin.Interface.Version=N976N_TOUCH_PIN_VERSION;
    pin.Interface.Context=device;
    pin.Interface.InterfaceReference=Ref;
    pin.Interface.InterfaceDereference=Unref;
    pin.Snapshot=Snapshot;
    pin.SetGate=SetGate;
    WDF_QUERY_INTERFACE_CONFIG qi;
    WDF_QUERY_INTERFACE_CONFIG_INIT(&qi,(PINTERFACE)&pin,&N976nTouchPinQueryGuid,NULL);
    status=WdfDeviceAddQueryInterface(device,&qi);
    if (!NT_SUCCESS(status)) return status;
    return WdfDeviceCreateDeviceInterface(device,&N976nTouchPinDeviceGuid,NULL);
}

EVT_WDF_DRIVER_UNLOAD Unload;
_Use_decl_annotations_ VOID Unload(WDFDRIVER driver) {(void)GPIO_CLX_UnregisterClient(driver);}

DRIVER_INITIALIZE DriverEntry;
_Use_decl_annotations_ NTSTATUS DriverEntry(PDRIVER_OBJECT object,PUNICODE_STRING path)
{
    WDF_DRIVER_CONFIG cfg;
    WDF_DRIVER_CONFIG_INIT(&cfg,Add);
    cfg.EvtDriverUnload=Unload;
    WDFDRIVER driver;
    NTSTATUS status=WdfDriverCreate(object,path,WDF_NO_OBJECT_ATTRIBUTES,&cfg,&driver);
    if (!NT_SUCCESS(status)) return status;
    GPIO_CLIENT_REGISTRATION_PACKET reg={0};
    reg.Version=GPIO_CLIENT_VERSION;
    reg.Size=sizeof(reg);
    reg.ControllerContextSize=sizeof(ClxContext);
    reg.CLIENT_PrepareController=Prepare; reg.CLIENT_ReleaseController=Release;
    reg.CLIENT_StartController=Start; reg.CLIENT_StopController=Stop;
    reg.CLIENT_QueryControllerBasicInformation=Basic;
    reg.CLIENT_EnableInterrupt=Enable; reg.CLIENT_DisableInterrupt=Disable;
    reg.CLIENT_QueryActiveInterrupts=Active; reg.CLIENT_ClearActiveInterrupts=Clear;
    reg.CLIENT_MaskInterrupts=Mask; reg.CLIENT_UnmaskInterrupt=Unmask;
    reg.CLIENT_QueryEnabledInterrupts=Enabled;
    return GPIO_CLX_RegisterClient(driver,&reg,path);
}
