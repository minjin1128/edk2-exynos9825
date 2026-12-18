/* SPDX-License-Identifier: GPL-2.0-only
 * WV1 binding. No IOCTL, user buffer, parameterized root or user doorbell.
 * Included in the KMDF translation unit and the host callback test.
 */
#pragma once
#define G76_BYTES (11u*G76_PAGE)
typedef char PageMatch[(PAGE_SIZE==G76_PAGE && WV_IMAGE_WORDS*sizeof(unsigned)==G76_BYTES)?1:-1];

static int StableBlock(MP_DEVICE *c)
{
    unsigned i;
    if(!c->Block || !c->Va || ((ULONG_PTR)c->Va & (G76_PAGE-1u)) || !WvRange(c->Bus) ||
       WdfCommonBufferGetLength(c->Block)!=G76_BYTES ||
       WdfCommonBufferGetAlignedVirtualAddress(c->Block)!=c->Va ||
       (G76Address)WdfCommonBufferGetAlignedLogicalAddress(c->Block).QuadPart!=c->Bus) return 0;
    /* DMA uses the adapter's logical address. Independently require low
     * identity for every page, including the outer guards, on this board. */
    for(i=0;i<G76_BYTES;i+=G76_PAGE)
        if((G76Address)MmGetPhysicalAddress(c->Va+i).QuadPart!=c->Bus+i) return 0;
    return 1;
}

static unsigned Window(unsigned off)
{
    return off<4096 ? G76_GPU : off<8192 ? G76_JOB : G76_MMU;
}

static int Accessible(MP_DEVICE *c)
{
    return c->Active && c->Prepared && !c->Unexpected &&
           KeGetCurrentIrql()==PASSIVE_LEVEL && G76Clock(&c->Power) &&
           ReadWord(c,G76_GPU,0)==G76_ID;
}

static int DeviceRead(void *ctx,unsigned off,unsigned *v)
{
    MP_DEVICE *c=(MP_DEVICE *)ctx;
    if(!c->Active || !c->Prepared || c->Unexpected || !WvReadable(off)) return 0;
    /* Refresh the full clock tuple on the leading register of a sample
     * and every poll. No PLL lock-bit streak or per-word survey. */
    if(off==0 || off==0x1000 || off==0x2428 || off==0x28 || (off>=0x2400 && (off&63u)==48)) {
        if(!Accessible(c)) return 0;
    } else if(ReadWord(c,G76_PMU,G76_DOMAIN_STATUS)!=1) return 0;
    *v=ReadWord(c,Window(off),off&4095u);
    return *v!=0xffffffffu;
}

static int DeviceWrite(void *ctx,unsigned off,unsigned v)
{
    MP_DEVICE *c=(MP_DEVICE *)ctx;
    unsigned win=Window(off);
    if(!c->Published || !WvPermitted(off,v,c->Bus) || !c->Mapping[win] ||
       !Accessible(c) || ReadWord(c,G76_GPU,0x140)!=G76_SHADERS ||
       ReadWord(c,G76_GPU,0x150)!=1 || ReadWord(c,G76_GPU,0x160)!=1 ||
       ReadWord(c,G76_GPU,0x3c) || ReadWord(c,G76_MMU,0) ||
       ReadWord(c,G76_GPU,0x20)!=(off==0x24 ? WV_CLEAN_BIT:0u) ||
       ReadWord(c,G76_JOB,0)!=(off==0x1004 ? 1u:0u)) return 0;
    if(off==0x1860) {
        if(c->Started || c->Last.Phase!=5 || !c->Last.Attached ||
           ReadWord(c,G76_JOB,0x860) || ReadWord(c,G76_JOB,0x824)) return 0;
        c->Started=1;
    }
    KeMemoryBarrier();
    WRITE_REGISTER_ULONG((PULONG)((PUCHAR)c->Mapping[win]+(off&4095u)),v);
    return 1;
}

static G76Address DeviceTime(void *ctx)
{
    UNREFERENCED_PARAMETER(ctx);
    return Time100ns();
}

static void DeviceStall(void *ctx,unsigned us)
{
    UNREFERENCED_PARAMETER(ctx);
    KeStallExecutionProcessor(us);
}

static int Visibility(void *ctx,int toGpu)
{
    MP_DEVICE *c=(MP_DEVICE *)ctx;
    /* This is WDF common memory on the G76J _CCA=0 device. Windows
     * chooses the cache type. Barriers order ownership transitions.
     * They cannot replace GPU cache completion or AS retirement. */
    KeMemoryBarrier();
    if(!Accessible(c) || !StableBlock(c) || c->Published==(unsigned)toGpu) return 0;
    if(!toGpu && (!c->Started || !c->Last.Ack || !c->Last.Clean ||
                  !c->Last.Flushed || !c->Last.Inactive)) return 0;
    c->Published=(unsigned)toGpu;
    KeMemoryBarrier();
    return 1;
}

static void RunOnce(MP_DEVICE *c)
{
    WvReport *r=&c->Last;
    unsigned mapped=0,i;
    volatile unsigned *words;
    const WvIo io={c,DeviceRead,DeviceWrite,DeviceTime,DeviceStall,Visibility};
    const G76Io power={c,ReadWord,WriteGpu,Time100ns,WaitStep};
    c->Power=power;
    c->Active=TRUE;
    for(;mapped<G76_WINDOWS;++mapped) {
        if((mapped==G76_CMU && !G76Domain(&power)) || !MapPage(c,mapped)) {
            r->SystemFault=1;
            goto end;
        }
    }
    if(!Accessible(c) || !G76Preflight(&power)) { r->SystemFault=2; goto end; }
    r->Preflight=1;
    if(!NT_SUCCESS(c->DmaStatus) || !c->Dma ||
       !NT_SUCCESS(WdfCommonBufferCreate(c->Dma,G76_BYTES,WDF_NO_OBJECT_ATTRIBUTES,&c->Block))) {
        r->SystemFault=3;
        goto end;
    }
    c->Va=(PUCHAR)WdfCommonBufferGetAlignedVirtualAddress(c->Block);
    c->Bus=(G76Address)WdfCommonBufferGetAlignedLogicalAddress(c->Block).QuadPart;
    if(!StableBlock(c)) { r->SystemFault=4; goto release; }
    r->BufferOK=1;
    words=(volatile unsigned *)c->Va;
    if(!G76Acquire(&power)) { r->SystemFault=5; goto release; }
    r->PowerHeld=1;
    if(!WvRun(&io,r,words,c->Bus)) {
        if(c->Published || c->Started || r->Attached || r->Quarantined) goto hold;
        goto release;
    }
    if(c->Published || !r->Verified || !r->Inactive || !r->Guards || !r->Clean ||
       !r->Flushed || !r->Ack || !r->Submitted || !Accessible(c) ||
       !G76Retire(&power) || !Accessible(c)) { r->SystemFault=6; goto hold; }
    r->PowerFinal=1;
    if(!StableBlock(c)) { r->SystemFault=7; goto hold; }
    for(i=0;i<WV_IMAGE_WORDS;++i) words[i]=0;
    KeMemoryBarrier();
    for(i=0;i<WV_IMAGE_WORDS;++i)
        if(words[i]) { r->SystemFault=8; goto hold; }
    if(!Accessible(c)) { r->SystemFault=9; goto hold; }
release:
    WdfObjectDelete(c->Block);
    c->Block=NULL;
    c->Va=NULL;
    c->Bus=0;
    r->Released=1;
    goto end;
hold:
    /* No CPU writeback, free, second attempt or voluntary PnP stop.
     * Keep the common buffer parented to the enabler for this boot. */
    r->Quarantined=1;
end:
    c->Active=FALSE;
    while(mapped) UnmapPage(c,--mapped);
}

static NTSTATUS MpQueryRemove(WDFDEVICE device)
{
    MP_DEVICE *c=MpContext(device);
    return c->Active || c->Last.Quarantined ? STATUS_UNSUCCESSFUL:STATUS_SUCCESS;
}

static NTSTATUS MpQueryStop(WDFDEVICE device)
{
    return MpQueryRemove(device);
}

/* Consume before MMIO. A hot bind from .16 has a live session and
 * cannot safely begin another power sequence. */
static NTSTATUS Admission(MP_DEVICE *c,WDFKEY key,WDFDEVICE device,WDF_POWER_DEVICE_STATE previous)
{
    UNICODE_STRING used=RTL_CONSTANT_STRING(L"MaliWv1Used");
    UNICODE_STRING old=RTL_CONSTANT_STRING(L"MaliMmu6");
    UNICODE_STRING fences[]={
        RTL_CONSTANT_STRING(L"MaliMmu3Fix4Session"),RTL_CONSTANT_STRING(L"MaliJob1Session"),
        RTL_CONSTANT_STRING(L"MaliMmu6Session")
    };
    unsigned i;
    ULONG value=0,bytes=0,type=0,created=0;
    WDFKEY prior;
    NTSTATUS status=WdfRegistryQueryULong(key,&used,&value);
    if(NT_SUCCESS(status)) {
        if(value!=1) return STATUS_INVALID_DEVICE_STATE;
        c->Last.Stale=2;
        return STATUS_SUCCESS;
    }
    if(status!=STATUS_OBJECT_NAME_NOT_FOUND) return status;
    for(i=0;i<sizeof(fences)/sizeof(fences[0]);++i) {
        status=WdfRegistryOpenKey(key,&fences[i],KEY_QUERY_VALUE,WDF_NO_OBJECT_ATTRIBUTES,&prior);
        if(NT_SUCCESS(status)) {
            WdfRegistryClose(prior);
            c->Last.Stale=1;
            return STATUS_SUCCESS;
        }
        if(status!=STATUS_OBJECT_NAME_NOT_FOUND) return status;
    }
    if(previous!=WdfPowerDeviceD3Final || WdfDeviceGetSystemPowerAction(device)!=PowerActionNone) {
        c->Last.Stale=1;
        return STATUS_SUCCESS;
    }
    status=WdfRegistryQueryValue(key,&old,sizeof(c->Prior),c->Prior,&bytes,&type);
    if(!NT_SUCCESS(status) || bytes!=sizeof(c->Prior) || type!=REG_BINARY ||
       c->Prior[0]!=0x36554d4d || c->Prior[1]!=1944 || c->Prior[2]!=0x005a0110 ||
       c->Prior[3]!=16 || c->Prior[4]!=1 || c->Prior[5]!=12 || c->Prior[8]!=G76_ID ||
       c->Prior[482]!=1 || c->Prior[483]!=31 || c->Prior[484] || c->Prior[485])
        return STATUS_INVALID_DEVICE_STATE;
    /* A hot rollback to .16 observes an empty older session as a fence. */
    status=WdfRegistryCreateKey(key,&fences[0],KEY_QUERY_VALUE,REG_OPTION_VOLATILE,
                                 &created,WDF_NO_OBJECT_ATTRIBUTES,&prior);
    if(!NT_SUCCESS(status)) return status;
    WdfRegistryClose(prior);
    if(created!=REG_CREATED_NEW_KEY) return STATUS_INVALID_DEVICE_STATE;
    status=WdfRegistryAssignULong(key,&used,1);
    if(!NT_SUCCESS(status)) return status;
    return ZwFlushKey(WdfRegistryWdmGetHandle(key));
}

NTSTATUS MpEvtD0Entry(WDFDEVICE device,WDF_POWER_DEVICE_STATE previous)
{
    MP_DEVICE *c=MpContext(device);
    WvReport *r=&c->Last;
    UNICODE_STRING sessionName=RTL_CONSTANT_STRING(L"MaliWv1Session");
    UNICODE_STRING name=RTL_CONSTANT_STRING(L"MaliWv1");
    UNICODE_STRING attempt=RTL_CONSTANT_STRING(L"MaliWv1Attempt");
    LARGE_INTEGER now;
    WDFKEY key,session;
    ULONG disposition=0;
    NTSTATUS status;
    if(!c->Prepared || !c->Interrupt || !c->MmuInterrupt || !c->JobInterrupt ||
       KeGetCurrentIrql()!=PASSIVE_LEVEL) return STATUS_INVALID_DEVICE_STATE;
    if(c->Attempted) return c->Outcome;
    c->Attempted=TRUE;
    c->Outcome=STATUS_DEVICE_NOT_READY;
    r->Magic=WV_MAGIC;
    r->Size=sizeof(*r);
    r->Version=WV_VERSION;
    status=WdfDeviceOpenRegistryKey(device,PLUGPLAY_REGKEY_DEVICE,
             KEY_CREATE_SUB_KEY|KEY_SET_VALUE|KEY_QUERY_VALUE|KEY_ENUMERATE_SUB_KEYS,
             WDF_NO_OBJECT_ATTRIBUTES,&key);
    if(!NT_SUCCESS(status)) return status;
    status=WdfRegistryCreateKey(key,&sessionName,KEY_SET_VALUE,REG_OPTION_VOLATILE,
                                 &disposition,WDF_NO_OBJECT_ATTRIBUTES,&session);
    if(!NT_SUCCESS(status)) { WdfRegistryClose(key); return status; }
    if(disposition!=REG_CREATED_NEW_KEY) status=STATUS_DEVICE_NOT_READY;
    else status=Admission(c,key,device,previous);
    if(NT_SUCCESS(status)) {
        if(!r->Stale) RunOnce(c);
        KeQuerySystemTimePrecise(&now);
        r->FileTime=(G76Address)now.QuadPart;
        r->InterruptTime=KeQueryInterruptTime();
        r->Complete=1;
        /* Keep the only attempt independently of future dormant boots. */
        if(!r->Stale) status=WdfRegistryAssignValue(key,&attempt,REG_BINARY,sizeof(*r),r);
        if(NT_SUCCESS(status)) status=WdfRegistryAssignValue(key,&name,REG_BINARY,sizeof(*r),r);
        if(NT_SUCCESS(status)) status=WdfRegistryAssignValue(session,&name,REG_BINARY,sizeof(*r),r);
    }
    WdfRegistryClose(session);
    WdfRegistryClose(key);
    /* Never provoke failed-start teardown of a quarantined allocation.
     * A missing twin always blocks the application, regardless of PnP. */
    if(NT_SUCCESS(status) || r->Quarantined) c->Outcome=STATUS_SUCCESS;
    return c->Outcome;
}
