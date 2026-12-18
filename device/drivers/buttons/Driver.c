/* SPDX-License-Identifier: MIT. Three N976N ALIVE key IRQs. */
#include <ntddk.h>
#include <wdf.h>
#include <gpioclx.h>
#include "Keys.h"

typedef struct {
    KSPIN_LOCK lock;
    volatile LONG lockIrql;
    PULONG words[2][KeyRegisterCount];
    KeyController keys;
    KeyIo io;
} Device;
WDF_DECLARE_CONTEXT_TYPE_WITH_NAME(Device, GetDevice)
typedef struct { Device *device; } Clx;

static const ULONG resources[2][KeyRegisterCount] = {
    {0x15850000, 0x15850700, 0x15850900, 0x15850a00},
    {0x15850040, 0x15850708, 0x15850908, 0x15850a08}
};
static const ULONG gsi[KeyCount] = {57, 40, 41};

static uint32_t readWord(void *ctx, unsigned group, KeyRegister reg)
{
    return READ_REGISTER_ULONG(((Device *)ctx)->words[group][reg]);
}
static void writeWord(void *ctx, unsigned group, KeyRegister reg, uint32_t value)
{
    WRITE_REGISTER_ULONG(((Device *)ctx)->words[group][reg], value);
}

/* GpioClx locks individual logical banks. GPA0.3 and .4 need one additional
 * lock across banks; all callbacks acquire it at or above the maximum DIRQL. */
static KIRQL lockController(Device *d)
{
    KIRQL old = KeGetCurrentIrql(), target = (KIRQL)ReadAcquire(&d->lockIrql);
    if (target > old) KeRaiseIrql(target, &old);
    KeAcquireSpinLockAtDpcLevel(&d->lock);
    return old;
}
static void unlockController(Device *d, KIRQL old)
{
    KeReleaseSpinLockFromDpcLevel(&d->lock);
    if (KeGetCurrentIrql() > old) KeLowerIrql(old);
}
static NTSTATUS hardware(bool ok) { return ok ? STATUS_SUCCESS : STATUS_DEVICE_HARDWARE_ERROR; }
static bool exclusive(PCM_PARTIAL_RESOURCE_DESCRIPTOR r, UCHAR type, USHORT flags)
{
    return r && r->Type == type && r->ShareDisposition == CmResourceShareDeviceExclusive && r->Flags == flags;
}
static void unmap(PULONG words[2][KeyRegisterCount])
{
    for (unsigned i=0; i<2; ++i)
        for (unsigned j=0; j<KeyRegisterCount; ++j)
            if (words[i][j]) MmUnmapIoSpace(words[i][j], sizeof(ULONG));
}
GPIO_CLIENT_PREPARE_CONTROLLER Prepare;
_Use_decl_annotations_ NTSTATUS Prepare(WDFDEVICE device, PVOID context, WDFCMRESLIST raw, WDFCMRESLIST translated)
{
    const ULONG memoryCount = 2 * KeyRegisterCount, total = memoryCount + KeyCount;
    if (WdfCmResourceListGetCount(raw) != total || WdfCmResourceListGetCount(translated) != total)
        return STATUS_DEVICE_CONFIGURATION_ERROR;
    KIRQL highest = DISPATCH_LEVEL;
    ULONG vectors[KeyCount] = {0};
    for (ULONG i=0; i<total; ++i) {
        PCM_PARTIAL_RESOURCE_DESCRIPTOR a = WdfCmResourceListGetDescriptor(raw, i);
        PCM_PARTIAL_RESOURCE_DESCRIPTOR b = WdfCmResourceListGetDescriptor(translated, i);
        if (i < memoryCount) {
            ULONG address = resources[i / KeyRegisterCount][i % KeyRegisterCount];
            if (!exclusive(a,CmResourceTypeMemory,CM_RESOURCE_MEMORY_READ_WRITE) ||
                !exclusive(b,CmResourceTypeMemory,CM_RESOURCE_MEMORY_READ_WRITE) ||
                a->u.Memory.Start.QuadPart != address || b->u.Memory.Start.QuadPart != address ||
                a->u.Memory.Length != sizeof(ULONG) || b->u.Memory.Length != sizeof(ULONG))
                return STATUS_DEVICE_CONFIGURATION_ERROR;
        } else {
            ULONG bank = i - memoryCount;
            if (!exclusive(a,CmResourceTypeInterrupt,CM_RESOURCE_INTERRUPT_LEVEL_SENSITIVE) ||
                !exclusive(b,CmResourceTypeInterrupt,CM_RESOURCE_INTERRUPT_LEVEL_SENSITIVE) ||
                a->u.Interrupt.Vector != gsi[bank] || !b->u.Interrupt.Vector ||
                b->u.Interrupt.Level <= DISPATCH_LEVEL || b->u.Interrupt.Level >= HIGH_LEVEL)
                return STATUS_DEVICE_CONFIGURATION_ERROR;
            for (ULONG j=0; j<bank; ++j) if (vectors[j] == b->u.Interrupt.Vector) return STATUS_DEVICE_CONFIGURATION_ERROR;
            vectors[bank] = b->u.Interrupt.Vector;
            if (b->u.Interrupt.Level > highest) highest = (KIRQL)b->u.Interrupt.Level;
        }
    }
    Device *d = GetDevice(device);
    LONG old = InterlockedCompareExchange(&d->lockIrql, highest, 0);
    if (old != 0 && old != highest) return STATUS_DEVICE_CONFIGURATION_ERROR;
    PULONG mapped[2][KeyRegisterCount] = {0};
    for (unsigned i=0; i<2; ++i) {
        for (unsigned j=0; j<KeyRegisterCount; ++j) {
            PHYSICAL_ADDRESS pa; pa.QuadPart = resources[i][j];
            mapped[i][j] = MmMapIoSpaceEx(pa, sizeof(ULONG), PAGE_NOCACHE | PAGE_READWRITE);
            if (!mapped[i][j]) { unmap(mapped); return STATUS_INSUFFICIENT_RESOURCES; }
        }
    }
    KIRQL irql = lockController(d);
    bool occupied = d->words[0][0] != NULL;
    if (!occupied) {
        RtlCopyMemory(d->words, mapped, sizeof(mapped));
        ((Clx *)context)->device = d;
    }
    unlockController(d, irql);
    if (occupied) { unmap(mapped); return STATUS_INVALID_DEVICE_STATE; }
    return STATUS_SUCCESS;
}
GPIO_CLIENT_RELEASE_CONTROLLER Release;
_Use_decl_annotations_ NTSTATUS Release(WDFDEVICE device, PVOID context)
{
    Device *d = GetDevice(device);
    UNREFERENCED_PARAMETER(context);
    if (!ReadAcquire(&d->lockIrql)) return STATUS_SUCCESS;
    PULONG mapped[2][KeyRegisterCount];
    KIRQL irql = lockController(d);
    bool ok = KeysStop(&d->keys, &d->io, false);
    RtlCopyMemory(mapped, d->words, sizeof(mapped));
    RtlZeroMemory(d->words, sizeof(d->words));
    unlockController(d, irql);
    unmap(mapped);
    return hardware(ok);
}
GPIO_CLIENT_START_CONTROLLER Start;
_Use_decl_annotations_ NTSTATUS Start(PVOID context, BOOLEAN restore, WDF_POWER_DEVICE_STATE previous)
{
    UNREFERENCED_PARAMETER(previous);
    Device *d = ((Clx *)context)->device;
    if (!d) return STATUS_DEVICE_NOT_READY;
    KIRQL irql = lockController(d);
    bool ok = d->words[0][0] && KeysStart(&d->keys, &d->io, restore != FALSE);
    unlockController(d, irql);
    return hardware(ok);
}
GPIO_CLIENT_STOP_CONTROLLER Stop;
_Use_decl_annotations_ NTSTATUS Stop(PVOID context, BOOLEAN save, WDF_POWER_DEVICE_STATE target)
{
    UNREFERENCED_PARAMETER(target);
    Device *d = ((Clx *)context)->device;
    if (!d) return STATUS_SUCCESS;
    KIRQL irql = lockController(d);
    bool ok = KeysStop(&d->keys, &d->io, save != FALSE);
    unlockController(d, irql);
    return hardware(ok);
}
GPIO_CLIENT_QUERY_CONTROLLER_BASIC_INFORMATION Basic;
_Use_decl_annotations_ NTSTATUS Basic(PVOID context, PCLIENT_CONTROLLER_BASIC_INFORMATION info)
{
    UNREFERENCED_PARAMETER(context);
    RtlZeroMemory(info, sizeof(*info));
    info->Version = GPIO_CONTROLLER_BASIC_INFORMATION_VERSION;
    info->Size = sizeof(*info);
    info->TotalPins = KeyCount;
    info->NumberOfPinsPerBank = 1;
    info->Flags.MemoryMappedController = 1;
    info->Flags.EmulateActiveBoth = 1;
    info->Flags.EmulateDebouncing = 1;
    return STATUS_SUCCESS;
}
static bool levelParameters(KINTERRUPT_MODE mode, KINTERRUPT_POLARITY polarity)
{
    return mode == LevelSensitive && (polarity == InterruptActiveLow || polarity == InterruptActiveHigh);
}
GPIO_CLIENT_ENABLE_INTERRUPT Enable;
_Use_decl_annotations_ NTSTATUS Enable(PVOID context, PGPIO_ENABLE_INTERRUPT_PARAMETERS p)
{
    Device *d = ((Clx *)context)->device;
    if (!d || p->BankId >= KeyCount || p->PinNumber || p->Flags.AsULONG ||
        !levelParameters(p->InterruptMode,p->Polarity) || p->PullConfiguration != GPIO_PIN_PULL_CONFIGURATION_DEFAULT ||
        (p->DebounceTimeout && p->DebounceTimeout != 500) || p->VendorDataLength)
        return STATUS_INVALID_PARAMETER;
    KIRQL irql = lockController(d);
    bool ok = KeyConnect(&d->keys, &d->io, p->BankId, p->Polarity == InterruptActiveHigh);
    unlockController(d, irql);
    return hardware(ok);
}
GPIO_CLIENT_DISABLE_INTERRUPT Disable;
_Use_decl_annotations_ NTSTATUS Disable(PVOID context, PGPIO_DISABLE_INTERRUPT_PARAMETERS p)
{
    Device *d = ((Clx *)context)->device;
    if (!d || p->BankId >= KeyCount || p->PinNumber) return STATUS_INVALID_PARAMETER;
    KIRQL irql = lockController(d);
    bool ok = KeyDisconnect(&d->keys, &d->io, p->BankId);
    unlockController(d, irql);
    return hardware(ok);
}
GPIO_CLIENT_RECONFIGURE_INTERRUPT Reconfigure;
_Use_decl_annotations_ NTSTATUS Reconfigure(PVOID context, PGPIO_RECONFIGURE_INTERRUPTS_PARAMETERS p)
{
    Device *d = ((Clx *)context)->device;
    if (!d || p->BankId >= KeyCount || p->PinNumber ||
        !levelParameters(p->InterruptMode,p->Polarity)) return STATUS_INVALID_PARAMETER;
    KIRQL irql = lockController(d);
    bool ok = KeyConfigure(&d->keys, &d->io, p->BankId, p->Polarity == InterruptActiveHigh);
    unlockController(d, irql);
    return hardware(ok);
}
GPIO_CLIENT_MASK_INTERRUPTS Mask;
_Use_decl_annotations_ NTSTATUS Mask(PVOID context, PGPIO_MASK_INTERRUPT_PARAMETERS p)
{
    Device *d = ((Clx *)context)->device;
    p->FailedMask = p->PinMask;
    if (!d || p->BankId >= KeyCount || p->PinMask != 1) return STATUS_INVALID_PARAMETER;
    KIRQL irql = lockController(d);
    bool ok = KeySetMask(&d->keys, &d->io, p->BankId, true);
    unlockController(d, irql);
    if (ok) p->FailedMask = 0;
    return hardware(ok);
}
GPIO_CLIENT_UNMASK_INTERRUPT Unmask;
_Use_decl_annotations_ NTSTATUS Unmask(PVOID context, PGPIO_ENABLE_INTERRUPT_PARAMETERS p)
{
    Device *d = ((Clx *)context)->device;
    if (!d || p->BankId >= KeyCount || p->PinNumber) return STATUS_INVALID_PARAMETER;
    KIRQL irql = lockController(d);
    bool ok = KeySetMask(&d->keys, &d->io, p->BankId, false);
    unlockController(d, irql);
    return hardware(ok);
}
GPIO_CLIENT_QUERY_ACTIVE_INTERRUPTS Active;
_Use_decl_annotations_ NTSTATUS Active(PVOID context, PGPIO_QUERY_ACTIVE_INTERRUPTS_PARAMETERS p)
{
    Device *d = ((Clx *)context)->device;
    p->ActiveMask = 0;
    if (!d || p->BankId >= KeyCount) return STATUS_INVALID_PARAMETER;
    if (!(p->EnabledMask & 1u)) return STATUS_SUCCESS;
    KIRQL irql = lockController(d);
    bool enabled, pending;
    bool ok = KeyStatus(&d->keys, &d->io, p->BankId, &enabled, &pending);
    unlockController(d, irql);
    if (ok && pending) p->ActiveMask = 1;
    return hardware(ok);
}
GPIO_CLIENT_QUERY_ENABLED_INTERRUPTS Enabled;
_Use_decl_annotations_ NTSTATUS Enabled(PVOID context, PGPIO_QUERY_ENABLED_INTERRUPTS_PARAMETERS p)
{
    Device *d = ((Clx *)context)->device;
    p->EnabledMask = 0;
    if (!d || p->BankId >= KeyCount) return STATUS_INVALID_PARAMETER;
    KIRQL irql = lockController(d);
    bool enabled, pending;
    bool ok = KeyStatus(&d->keys, &d->io, p->BankId, &enabled, &pending);
    unlockController(d, irql);
    if (ok && enabled) p->EnabledMask = 1;
    return hardware(ok);
}
GPIO_CLIENT_CLEAR_ACTIVE_INTERRUPTS Clear;
_Use_decl_annotations_ NTSTATUS Clear(PVOID context, PGPIO_CLEAR_ACTIVE_INTERRUPTS_PARAMETERS p)
{
    Device *d = ((Clx *)context)->device;
    p->FailedClearMask = p->ClearActiveMask;
    if (!d || p->BankId >= KeyCount || p->ClearActiveMask != 1) return STATUS_INVALID_PARAMETER;
    KIRQL irql = lockController(d);
    bool ok = KeyClear(&d->keys, &d->io, p->BankId);
    unlockController(d, irql);
    if (ok) p->FailedClearMask = 0;
    return hardware(ok);
}
EVT_WDF_DRIVER_DEVICE_ADD Add;
_Use_decl_annotations_ NTSTATUS Add(WDFDRIVER driver, PWDFDEVICE_INIT init)
{
    WDF_OBJECT_ATTRIBUTES attr;
    NTSTATUS status = GPIO_CLX_ProcessAddDevicePreDeviceCreate(driver,init,&attr);
    if (!NT_SUCCESS(status)) return status;
    WDFDEVICE device;
    status = WdfDeviceCreate(&init,&attr,&device);
    if (!NT_SUCCESS(status)) return status;
    WDF_OBJECT_ATTRIBUTES_INIT_CONTEXT_TYPE(&attr,Device);
    Device *d = NULL;
    status = WdfObjectAllocateContext(device,&attr,(PVOID *)&d);
    if (!NT_SUCCESS(status)) return status;
    KeInitializeSpinLock(&d->lock);
    d->io = (KeyIo){d,readWord,writeWord};
    return GPIO_CLX_ProcessAddDevicePostDeviceCreate(driver,device);
}
EVT_WDF_DRIVER_UNLOAD Unload;
_Use_decl_annotations_ VOID Unload(WDFDRIVER driver) { (void)GPIO_CLX_UnregisterClient(driver); }
DRIVER_INITIALIZE DriverEntry;
_Use_decl_annotations_ NTSTATUS DriverEntry(PDRIVER_OBJECT object,PUNICODE_STRING path)
{
    WDF_DRIVER_CONFIG cfg;
    WDF_DRIVER_CONFIG_INIT(&cfg,Add);
    cfg.EvtDriverUnload = Unload;
    WDFDRIVER driver;
    NTSTATUS status = WdfDriverCreate(object,path,WDF_NO_OBJECT_ATTRIBUTES,&cfg,&driver);
    if (!NT_SUCCESS(status)) return status;
    GPIO_CLIENT_REGISTRATION_PACKET reg = {0};
    reg.Version = GPIO_CLIENT_VERSION;
    reg.Size = sizeof(reg);
    reg.ControllerContextSize = sizeof(Clx);
    reg.CLIENT_PrepareController = Prepare;
    reg.CLIENT_ReleaseController = Release;
    reg.CLIENT_StartController = Start;
    reg.CLIENT_StopController = Stop;
    reg.CLIENT_QueryControllerBasicInformation = Basic;
    reg.CLIENT_EnableInterrupt = Enable;
    reg.CLIENT_DisableInterrupt = Disable;
    reg.CLIENT_ReconfigureInterrupt = Reconfigure;
    reg.CLIENT_MaskInterrupts = Mask;
    reg.CLIENT_UnmaskInterrupt = Unmask;
    reg.CLIENT_QueryActiveInterrupts = Active;
    reg.CLIENT_QueryEnabledInterrupts = Enabled;
    reg.CLIENT_ClearActiveInterrupts = Clear;
    return GPIO_CLX_RegisterClient(driver,&reg,path);
}
