// SPDX-License-Identifier: MIT
// One station, first nonzero control run in this loaded image only. Subsequent
// DENT refusals must not erase the first event. Never entered from an ISR.
// Short dedicated lock, no calls into WDF, WiFiCx, queues, registry or hardware
// while held. Numeric identities only; private request slots are never exported.
#include "FirstLoss.h"
C_ASSERT(sizeof(FIRST_LOSS)==1248);
FIRST_LOSS gN976nFirstLoss;
static KSPIN_LOCK FlLock;
static void *FlDevice;
static void *FlHandles[8];
static ULONGLONG FlRun;
static int FlSaving, FlSaved;

static unsigned FlMs(void) { return (unsigned)(KeQueryInterruptTime()/10000u); }

static int FlEnter(KIRQL *old, void *dev, ULONGLONG run)
{
    KeAcquireSpinLock(&FlLock,old);
    if (!FlRun || gN976nFirstLoss.Stop || (dev && dev!=FlDevice) || (run && run!=FlRun)) {
        KeReleaseSpinLock(&FlLock,*old);
        return 0;
    }
    ++gN976nFirstLoss.SeqLock;
    KeMemoryBarrier();
    return 1;
}
static void FlLeave(KIRQL old)
{
    KeMemoryBarrier();
    ++gN976nFirstLoss.SeqLock;
    KeReleaseSpinLock(&FlLock,old);
}
static unsigned FlAppend(unsigned step, unsigned serial, unsigned msg, unsigned tx, unsigned status)
{
    FIRST_LOSS *r=&gN976nFirstLoss;
    FIRST_EVENT *e=&r->Events[r->Total%40];
    e->Ms=FlMs(); e->Step=step; e->Serial=serial; e->Msg=msg; e->Tx=tx; e->Status=status;
    ++r->Total;
    return e->Ms;
}
static void FlStart(void *dev, ULONGLONG run, unsigned token)
{
    KIRQL old;
    FIRST_LOSS *r=&gN976nFirstLoss;
    if (!dev || !run || !token) return;
    KeAcquireSpinLock(&FlLock,&old);
    if (FlRun) { KeReleaseSpinLock(&FlLock,old); return; }
    FlDevice=dev;
    FlRun=run;
    r->SeqLock=1;
    KeMemoryBarrier();
    r->Magic=0x33323446; r->Version=1; r->Bytes=sizeof(*r);
    r->RunLow=(unsigned)run; r->RunHigh=(unsigned)(run>>32); r->Token=token;
    r->StartMs=FlAppend(LossStart,0,0,0,0);
    FlLeave(old);
}
void FlCommand(void *dev, void *request, unsigned msg, unsigned tx)
{
    KIRQL old;
    FIRST_LOSS *r=&gN976nFirstLoss;
    if (!dev || !request || !FlEnter(&old,dev,0)) return;
    if (!++r->Serial) ++r->Serial;
    ++r->WdiReceived;
    unsigned ms=FlAppend(LossReceived,r->Serial,msg,tx,0);
    unsigned i;
    for (i=0;i<8;++i) {
        FIRST_PENDING *p=&r->Pending[i];
        if (p->Serial) continue;
        p->Serial=r->Serial; p->Msg=msg; p->Tx=tx; p->StartMs=ms; p->Step=LossReceived;
        FlHandles[i]=request;
        break;
    }
    if (i==8) ++r->PendingOverflow;
    FlLeave(old);
}
unsigned FlRequest(void *request, unsigned step, unsigned status)
{
    KIRQL old;
    FIRST_LOSS *r=&gN976nFirstLoss;
    unsigned serial=0;
    if (!request || !FlEnter(&old,NULL,0)) return 0;
    if (step==LossM3Enter) ++r->WdiEntered;
    for (unsigned i=0;i<8;++i) {
        if (FlHandles[i]!=request) continue;
        FIRST_PENDING *p=&r->Pending[i];
        serial=p->Serial;
        p->Step=step;
        FlAppend(step,serial,p->Msg,p->Tx,status);
        if (step==LossM3Enter) FlHandles[i]=NULL;
        break;
    }
    if (!serial) { ++r->Unpaired; FlAppend(step,0,0,0,status); }
    FlLeave(old);
    return serial;
}
void FlReturned(unsigned serial, unsigned status)
{
    KIRQL old;
    FIRST_LOSS *r=&gN976nFirstLoss;
    if (!FlEnter(&old,NULL,0)) return;
    ++r->WdiReturned;
    unsigned i;
    for (i=0;i<8;++i) {
        FIRST_PENDING *p=&r->Pending[i];
        if (!serial || p->Serial!=serial || p->Step!=LossM3Enter) continue;
        FlAppend(LossM3Return,serial,p->Msg,p->Tx,status);
        RtlZeroMemory(p,sizeof(*p));
        break;
    }
    if (i==8) { ++r->Unpaired; FlAppend(LossM3Return,0,0,0,status); }
    FlLeave(old);
}
void FlEvent(void *dev, unsigned step, unsigned msg, unsigned tx, unsigned status)
{
    KIRQL old;
    FIRST_LOSS *r=&gN976nFirstLoss;
    if (!dev || !FlEnter(&old,dev,0)) return;
    unsigned ms=FlAppend(step,0,msg,tx,status);
    if (step==LossScanStart || step==LossScanResult || step==LossCancel ||
        (step>=LossRadioBegin && step<=LossRadioRejected)) {
        r->LastScan=step;
        r->LastScanMs=ms;
        if (step==LossRadioBegin) r->ActiveScan=msg;
        if ((step==LossRadioTerminal || step==LossRadioRejected) && msg==r->ActiveScan)
            r->ActiveScan=0;
    }
    FlLeave(old);
}
void FlWorker(ULONGLONG run, unsigned phase)
{
    KIRQL old;
    if (!run || !FlEnter(&old,NULL,run)) return;
    gN976nFirstLoss.WorkerMs=FlMs();
    gN976nFirstLoss.WorkerPhase=phase;
    if (phase==1) ++gN976nFirstLoss.WorkerLoops;
    FlLeave(old);
}
void FlControl(ULONGLONG run, unsigned cmd, unsigned site, unsigned phase,
               unsigned done, unsigned failure, unsigned fw)
{
    KIRQL old;
    FIRST_LOSS *r=&gN976nFirstLoss;
    if (!run || !FlEnter(&old,NULL,run)) return;
    if (phase==1 && !done) {
        r->CtrlCmd=cmd; r->CtrlSite=site; r->CtrlStartMs=FlMs();
        r->CtrlEndMs=0; r->CtrlPending=1; r->CtrlFw=~0u; r->CtrlFailure=0;
    }
    r->CtrlPhase=phase;
    if (done) {
        r->CtrlEndMs=FlMs(); r->CtrlPending=0; r->CtrlFw=fw; r->CtrlFailure=failure;
        if (failure) FlAppend(LossCtrlFail,0,cmd,site,failure);
    }
    FlLeave(old);
}
void FlStop(void *dev, unsigned step, unsigned status, unsigned flags)
{
    KIRQL old;
    FIRST_LOSS *r=&gN976nFirstLoss;
    if (!dev || !FlEnter(&old,dev,0)) return;
    r->Stop=step; r->StopMs=FlAppend(step,0,0,0,status);
    if (step==LossWorkerGate) r->WorkerFlags=flags;
    RtlZeroMemory(FlHandles,sizeof(FlHandles));
    FlLeave(old);
}

// The snapshot is immutable from FlStop through driver unload. Do not queue
// extra work or wait on an existing writer. Only called from PASSIVE teardown.
static void FlPersist(WDFDEVICE device)
{
    KIRQL old;
    WDFKEY key;
    DECLARE_CONST_UNICODE_STRING(name,L"FirstLoss423");
    if (KeGetCurrentIrql()!=PASSIVE_LEVEL) return;
    KeAcquireSpinLock(&FlLock,&old);
    if (!gN976nFirstLoss.Stop || FlDevice!=device || FlSaving || FlSaved) {
        KeReleaseSpinLock(&FlLock,old);
        return;
    }
    FlSaving=1;
    KeReleaseSpinLock(&FlLock,old);
    NTSTATUS s=WdfDeviceOpenRegistryKey(device,PLUGPLAY_REGKEY_DEVICE,KEY_SET_VALUE,
                                         WDF_NO_OBJECT_ATTRIBUTES,&key);
    if (NT_SUCCESS(s)) {
        s=WdfRegistryAssignValue(key,&name,REG_BINARY,sizeof(gN976nFirstLoss),&gN976nFirstLoss);
        WdfRegistryClose(key);
    }
    KeAcquireSpinLock(&FlLock,&old);
    FlSaved=NT_SUCCESS(s);
    FlSaving=0;
    KeReleaseSpinLock(&FlLock,old);
}
