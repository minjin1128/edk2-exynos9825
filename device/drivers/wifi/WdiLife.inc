// SPDX-License-Identifier: MIT
// Included once by CxDevice.cpp. The request callbacks only update owned RAM.
// A device-parented PASSIVE work item coalesces registry writes after the first
// connect. A subsequent boot's initial RESET alone preserves the previous record.
static EVT_WDF_WORKITEM LifeWrite;

static void LifeWrite(WDFWORKITEM item)
{
    auto device=reinterpret_cast<WDFDEVICE>(WdfWorkItemGetParentObject(item));
    auto d=WinDev(device);
    DECLARE_CONST_UNICODE_STRING(name,L"WdiPath416");
    KIRQL irql;
    KeAcquireSpinLock(&d->Lock,&irql);
    d->LifeDirty=FALSE;
    d->LifeWriting=d->LifePending;
    KeReleaseSpinLock(&d->Lock,irql);
    WDFKEY key;
    if (NT_SUCCESS(WdfDeviceOpenRegistryKey(device,PLUGPLAY_REGKEY_DEVICE,
                   KEY_SET_VALUE,WDF_NO_OBJECT_ATTRIBUTES,&key))) {
        (void)WdfRegistryAssignValue(key,&name,REG_BINARY,sizeof(d->LifeWriting),&d->LifeWriting);
        WdfRegistryClose(key);
    }
    // The next callback may run as soon as it is enqueued. The above registry
    // call owns LifeWriting until it returns; there are no further accesses.
    KeAcquireSpinLock(&d->Lock,&irql);
    if (d->LifeDirty) WdfWorkItemEnqueue(item);
    else d->LifeScheduled=FALSE;
    KeReleaseSpinLock(&d->Lock,irql);
}

static void LifeInit(WIN_DEV *d)
{
    WDF_WORKITEM_CONFIG config;
    WDF_WORKITEM_CONFIG_INIT(&config,LifeWrite);
    config.AutomaticSerialization=FALSE;
    WDF_OBJECT_ATTRIBUTES attributes;
    WDF_OBJECT_ATTRIBUTES_INIT(&attributes);
    attributes.ParentObject=d->Device;
    // Diagnostic allocation failure must not veto adapter startup.
    if (NT_SUCCESS(WdfWorkItemCreate(&config,&attributes,&d->LifeWork)))
        InterlockedExchange(&d->LifeInitialized,1);
}

void LifeEvent(WIN_DEV *d, unsigned step, unsigned message, unsigned port,
               unsigned transaction, NTSTATUS status, ULONGLONG generation)
{
    if (!ReadAcquire(&d->LifeInitialized)) return;
    KIRQL irql;
    KeAcquireSpinLock(&d->Lock,&irql);
    auto &record=d->Life;
    if (step==LifeReady) {
        RtlZeroMemory(&record,sizeof(record));
        record.Magic=WdiLifeMagic; record.Version=WdiLifeVersion; record.Size=sizeof(record);
        record.Run=generation;
        d->LifeActive=FALSE;
        d->LifeLinkActive=FALSE;
        RtlZeroMemory(d->LifeOwners,sizeof(d->LifeOwners));
    }
    bool rightRun=step==LifeReady || step==LifeJoinOwner || !generation || generation==record.Run;
    if (rightRun && record.Run && record.Count!=MAXULONG) {
        if (step==LifeReceived && message==WDI_TASK_CONNECT) d->LifeActive=TRUE;
        ULONGLONG association=0;
        if (step==LifeJoinOwner) {
            record.Association=generation;
            d->LifeLinkActive=TRUE;
        }
        int task=-1;
        if (message==WDI_TASK_CONNECT || message==WDI_INDICATION_CONNECT_COMPLETE) task=0;
        if (message==WDI_TASK_DISCONNECT || message==WDI_INDICATION_DISCONNECT_COMPLETE) task=1;
        if (message==WDI_TASK_DOT11_RESET || message==WDI_INDICATION_DOT11_RESET_COMPLETE) task=2;
        if (task>=0) {
            auto &owner=d->LifeOwners[task];
            if (step==LifeJoinOwner || (task!=0 && step==LifeM3Enter && NT_SUCCESS(status)))
                owner={port,transaction,d->LifeLinkActive?record.Association:0};
            if (step!=LifeReceived && step!=LifeDispatch &&
                owner.Port==port && owner.Transaction==transaction) association=owner.Association;
        }
        if (step==LifeAssocResult || step==LifeDisassocResult || step==LifeIdle || step==LifeBlocked)
            association=record.Association;
        if (step==LifeIdle || step==LifeBlocked) d->LifeLinkActive=FALSE;
        auto &entry=record.Events[record.Count++ % WdiLifeSlots];
        entry={step,message,port,transaction,static_cast<unsigned>(status),
               static_cast<unsigned>(KeQueryInterruptTime()/10000),association};
        if (d->LifeActive && d->LifeWork) {
            d->LifePending=record;
            d->LifeDirty=TRUE;
            if (!d->LifeScheduled) {
                d->LifeScheduled=TRUE;
                WdfWorkItemEnqueue(d->LifeWork);
            }
        }
    }
    KeReleaseSpinLock(&d->Lock,irql);
}

extern "C" void WdiLifeBoundaryResult(WDFDEVICE device,unsigned step,NTSTATUS status)
{
    auto d=WinDev(device);
    if (d) LifeEvent(d,step,0,~0u,0,status,0);
}

extern "C" void WdiLifeBoundary(WDFDEVICE device,unsigned step)
{
    WdiLifeBoundaryResult(device,step,STATUS_SUCCESS);
}

static bool LifeTask(unsigned id)
{
    return id==WDI_TASK_CONNECT || id==WDI_TASK_DISCONNECT || id==WDI_TASK_DOT11_RESET;
}

LIFE_REQUEST LifeRequest(WIN_DEV *d,WIFIREQUEST request)
{
    unsigned id=WifiRequestGetMessageId(request);
    LIFE_REQUEST stamp{id,~0u,0,0};
    if (LifeTask(id) && ReadAcquire(&d->LifeInitialized)) {
        KIRQL irql;
        KeAcquireSpinLock(&d->Lock,&irql);
        stamp.Run=d->Life.Run;
        KeReleaseSpinLock(&d->Lock,irql);
        UINT in=0, out=0;
        auto h=static_cast<WDI_MESSAGE_HEADER *>(WifiRequestGetInOutBuffer(request,&in,&out));
        if (h && in>=sizeof(*h)) {stamp.Port=h->PortId; stamp.Transaction=h->TransactionId;}
    }
    return stamp;
}

void LifeRequestEvent(WIN_DEV *d,unsigned step,LIFE_REQUEST stamp,NTSTATUS status)
{
    if (stamp.Run && LifeTask(stamp.Message))
        LifeEvent(d,step,stamp.Message,stamp.Port,stamp.Transaction,status,stamp.Run);
}

void LifeComplete(WIN_DEV *d,WIFIREQUEST request,NTSTATUS status,UINT written)
{
    auto stamp=LifeRequest(d,request);
    LifeRequestEvent(d,LifeM3Enter,stamp,status);
    if (stamp.Message==WDI_TASK_DOT11_RESET) {
        ResetReply(request,status);
    } else {
        WifiRequestComplete(request,status,written);
    }
    LifeRequestEvent(d,LifeM3Returned,stamp,status);
}
