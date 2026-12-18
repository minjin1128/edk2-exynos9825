// SPDX-License-Identifier: MIT
#include "Ctrl1Dma.h"

// Exynos9825 KOR12 drivers/iommu/exynos-pcie-iommu.{h,c}. These offsets
// are private to this driver and never derived from user/device requests.
enum REG { Ctrl=0, Cfg=4, State=8, Ppn=12, Flush=16, Version=0x34,
           IntStatus=0x60, IntClear=0x64, FaultLo=0x70, FaultInfo=0x78, Tlb0=0x2004 };
enum { BlockTouched=1, WayTouched=2, CfgTouched=4, RootTouched=8, EnabledTouched=16 };
enum { FailTables=1, FailOwner, FailInitial, FailBlock, FailConfig, FailRoot,
       FailEnable, FailMaster, FailFault, FailStop, FailDrain, FailRestore, FailRemoved };
#define SMMU_BYTES 0x9000u
#define OWNED_CFG_MASK 0x301f1f8cu
#define L1_BYTES (MSG1_SMMU_L1_WORDS*sizeof(MSG1_U32))
#define L1_LIMIT (1ULL<<36)
#define TABLE_BYTES sizeof(struct MSG1_TABLE_IMAGE)
#define PAYLOAD_BYTES (TxPayloadPages*MSG1_SMMU_PAGE)
static PVOID volatile PinnedAllocation;

// Called for one short MMIO transaction at a time. All callers, including
// the GSI295 ISR, acquire the same lock at the same IRQL: no preemption
// by a second interrupt can deadlock the CPU holding the register lock.
// Never sleep, poll, call ACPI, or map memory under this lock.
static KIRQL Lock(CTRL1_DMA *d)
{
    KIRQL old=KeGetCurrentIrql();
    if(old<d->FaultDirql)KeRaiseIrql(d->FaultDirql,&old);
    KeAcquireSpinLockAtDpcLevel(&d->Lock);
    return old;
}
static void Unlock(CTRL1_DMA *d,KIRQL old)
{
    KeReleaseSpinLockFromDpcLevel(&d->Lock);
    KeLowerIrql(old);
}
static ULONG Rd(CTRL1_DMA *d,enum REG off)
{
    return READ_REGISTER_ULONG((PULONG)(d->Regs+off));
}
static void Wr(CTRL1_DMA *d,enum REG off,ULONG value)
{
    WRITE_REGISTER_ULONG((PULONG)(d->Regs+off),value);
}
static BOOLEAN Port(CTRL1_DMA *d)
{
    return !ReadAcquire(&d->Removed) && d->Ops.PortOwned &&
        d->Ops.PortOwned(d->Ops.Context,d->Report.Token);
}
static BOOLEAN Off(CTRL1_DMA *d)
{
    return Port(d) && d->Ops.MasterIsOff(d->Ops.Context,d->Report.Token);
}
static void Fail(CTRL1_DMA *d,ULONG code)
{
    (void)InterlockedCompareExchange((volatile LONG *)&d->Report.FirstFailure,(LONG)code,0);
}
static BOOLEAN ReadReg(CTRL1_DMA *d,enum REG reg,ULONG *v)
{
    KIRQL old=Lock(d);
    BOOLEAN ok=d->Regs && !d->Removed;
    if(ok){*v=Rd(d,reg); ok= *v!=MAXULONG;}
    Unlock(d,old);
    return ok;
}
static BOOLEAN Is(CTRL1_DMA *d,enum REG reg,ULONG expected)
{
    ULONG v;
    return ReadReg(d,reg,&v) && v==expected;
}
static BOOLEAN WriteReg(CTRL1_DMA *d,enum REG reg,ULONG value,ULONG touched)
{
    KIRQL old=Lock(d);
    BOOLEAN ok=d->Regs && !d->Removed && !d->Faulted;
    if(ok){
        d->Report.Touched |= touched; // stop assumes possible visibility before write
        Wr(d,reg,value);
    }
    Unlock(d,old); return ok;
}
enum ADMISSION {
    Unexamined, Accepted, BadRead, UnsafeCtrl, ForeignTable, PendingFault,
    AlreadyBlocked, Changed, LostOwner
};
enum SAMPLE_BITS {
    HaveCtrl=1, HaveRoot=2, HaveState=4, HaveInterrupt=8,
    HaveCfg=16, HaveWay=32, Required=63, HaveFaultLow=64, HaveFaultInfo=128
};
typedef struct {
    ULONG Valid, Control, Root, Status, Interrupt, Config, Way, Low, Info;
} ENTRY_SAMPLE;

// A sample owns no registers. In particular, never acknowledge an inherited
// interrupt, dereference an inherited PPN, or commit a partial snapshot.
static ULONG SampleReg(CTRL1_DMA *d,enum REG reg,ENTRY_SAMPLE *s,ULONG bit)
{
    ULONG value=Rd(d,reg);
    if(value!=MAXULONG)s->Valid|=bit;
    return value;
}
static void SampleLocked(CTRL1_DMA *d,ENTRY_SAMPLE *s)
{
    if(!d->Regs || d->Removed || d->Faulted)return;
    s->Config=SampleReg(d,Cfg,s,HaveCfg);
    s->Way=SampleReg(d,Tlb0,s,HaveWay);
    s->Control=SampleReg(d,Ctrl,s,HaveCtrl);
    s->Root=SampleReg(d,Ppn,s,HaveRoot);
    s->Status=SampleReg(d,State,s,HaveState);
    s->Interrupt=SampleReg(d,IntStatus,s,HaveInterrupt);
    if((s->Valid&HaveInterrupt) && s->Interrupt){
        s->Low=SampleReg(d,FaultLo,s,HaveFaultLow);
        s->Info=SampleReg(d,FaultInfo,s,HaveFaultInfo);
    }
}
static enum ADMISSION Classify(const ENTRY_SAMPLE *s)
{
    if((s->Valid&Required)!=Required)return BadRead;
    if(s->Control!=0 && s->Control!=4)return UnsafeCtrl;
    if(s->Root)return ForeignTable;
    if(s->Interrupt)return PendingFault;
    if(s->Status&1)return AlreadyBlocked;
    return Accepted;
}
static BOOLEAN RequestEntryBlock(CTRL1_DMA *d)
{
    CTRL1_DMA_RECEIPT *r=&d->Report;
    ENTRY_SAMPLE first={0}, last={0};
    KIRQL old=Lock(d);
    SampleLocked(d,&first);
    Unlock(d,old);
    r->InitialValid=first.Valid;
    r->OriginalCtrl=first.Control; r->OriginalRoot=first.Root;
    r->OriginalState=first.Status; r->OriginalIntStatus=first.Interrupt;
    r->OriginalCfg=first.Config; r->OriginalTlb0=first.Way;
    r->OriginalFaultLow=first.Low; r->OriginalFaultInfo=first.Info;
    enum ADMISSION admission=Classify(&first);
    if(admission!=Accepted){r->Admission=admission;return FALSE;}
    if(!Off(d)){r->Admission=LostOwner;return FALSE;}

    // Reconfirm the same unclaimed configuration with BME off. The final
    // register reads and first BLOCK write share the fault ISR's lock.
    old=Lock(d);
    SampleLocked(d,&last);
    admission=Classify(&last);
    if(admission==Accepted && (first.Control!=last.Control ||
        first.Config!=last.Config || first.Way!=last.Way))admission=Changed;
    r->RecheckValid=last.Valid;
    r->RecheckCtrl=last.Control; r->RecheckRoot=last.Root;
    r->RecheckState=last.Status; r->RecheckIntStatus=last.Interrupt;
    r->RecheckCfg=last.Config; r->RecheckTlb0=last.Way;
    r->RecheckFaultLow=last.Low; r->RecheckFaultInfo=last.Info;
    r->Admission=admission;
    if(admission==Accepted){
        r->Touched|=BlockTouched;
        Wr(d,Ctrl,7);
    }
    Unlock(d,old);
    return admission==Accepted;
}
static BOOLEAN WaitBlocked(CTRL1_DMA *d)
{
    ULONG status;
    d->Report.BlockConfirmed=0;
    for(ULONG n=0;n<4096;++n){
        if(!ReadReg(d,State,&status))return FALSE;
        d->Report.Status=status; d->Report.Polls=n+1;
        if(status&1){
            if(!Is(d,Ctrl,7))return FALSE;
            d->Report.BlockConfirmed=1; d->Report.Ctrl=7;
            return TRUE;
        }
        KeStallExecutionProcessor(1);
    }
    return FALSE;
}
static BOOLEAN Contain(CTRL1_DMA *d)
{
    if(!Port(d))return FALSE;
    KIRQL old=Lock(d);
    BOOLEAN ok=d->Regs && !d->Removed && (d->Report.Touched&RootTouched);
    if(ok){
        ULONG ctrl=Rd(d,Ctrl);
        ok=(ctrl==5 || ctrl==7) && Rd(d,Ppn)==d->Report.PrivateRoot;
        if(ok){d->Report.Touched|=BlockTouched;Wr(d,Ctrl,7);}
    }
    Unlock(d,old);
    return ok && WaitBlocked(d);
}

// Verify the actual PFNs and full private table at point of publication.
// No register or PPN is accepted from capture or firmware. Allocation and
// plan must still belong to the layout approved in the same D0 token.
static BOOLEAN VerifyBacking(RING1_OFFLINE_DOMAIN *domain,const struct RING1_LAYOUT *layout)
{
    if(KeGetCurrentIrql()!=PASSIVE_LEVEL || !domain || !domain->Allocation ||
       !layout || layout->Status!=Ring1Ready)return FALSE;
    const struct MSG1_TABLE_LEASE *l=&domain->Lease;
    ULONGLONG base=(ULONGLONG)MmGetPhysicalAddress(domain->Allocation).QuadPart;
    ULONGLONG root=l->L1Physical;
    if(!base || (base&(PAGE_SIZE-1)) || !root || (root&(L1_BYTES-1)) || root<base ||
       root-base>L1_BYTES-PAGE_SIZE || root>L1_LIMIT-TABLE_BYTES-PAYLOAD_BYTES ||
       l->L2Physical!=root+L1_BYTES || l->PayloadPhysical!=root+TABLE_BYTES ||
       l->PayloadPages!=TxPayloadPages || l->IovaPages!=TxIovaPages ||
       l->FirstIova!=0x01000000u || l->Shareable!=0)return FALSE;
    PUCHAR start=(PUCHAR)domain->Allocation+(SIZE_T)(root-base);
    for(SIZE_T pos=0;pos<TABLE_BYTES+PAYLOAD_BYTES;pos+=PAGE_SIZE){
        if((ULONGLONG)MmGetPhysicalAddress(start+pos).QuadPart!=root+pos)return FALSE;
    }
    struct BACKING_CHECK {
        struct MSG1_TABLE_IMAGE Image;
        struct TX_DMA_PLAN Expected;
    };
    struct BACKING_CHECK *work=ExAllocatePool2(POOL_FLAG_PAGED,sizeof(*work),'1tCW');
    if(!work)return FALSE;
    struct MSG1_TABLE_IMAGE *image=&work->Image;
    struct TX_DMA_PLAN *expected=&work->Expected;
    BOOLEAN ok=(BOOLEAN)TxBuildDomain(layout,l,expected,image);
    if(ok)ok=RtlCompareMemory(expected,&domain->Plan,sizeof(*expected))==sizeof(*expected);
    if(ok){
        READ_REGISTER_BUFFER_ULONG((PULONG)start,(PULONG)image,(ULONG)(TABLE_BYTES/sizeof(ULONG)));
        ok=(BOOLEAN)Msg1VerifyPrivateTable(l,expected->Pages,TxPayloadPages,image);
    }
    ExFreePoolWithTag(work,'1tCW');
    return ok;
}
NTSTATUS Ctrl1DmaMap(CTRL1_DMA *d,PCM_PARTIAL_RESOURCE_DESCRIPTOR r,KIRQL faultDirql)
{
    if(!d || !r || faultDirql<DISPATCH_LEVEL || faultDirql>=HIGH_LEVEL ||
       d->Regs || d->Removed || r->Type!=CmResourceTypeMemory ||
       r->ShareDisposition!=CmResourceShareDeviceExclusive || r->Flags!=CM_RESOURCE_MEMORY_READ_WRITE ||
       r->u.Memory.Start.QuadPart!=0x13c20000 || r->u.Memory.Length!=SMMU_BYTES)
        return STATUS_DEVICE_CONFIGURATION_ERROR;
    if(InterlockedCompareExchangePointer(&PinnedAllocation,NULL,NULL))
        return STATUS_DEVICE_NOT_READY;
    d->FaultDirql=faultDirql;
    KeInitializeSpinLock(&d->Lock);
    d->Regs=MmMapIoSpaceEx(r->u.Memory.Start,SMMU_BYTES,PAGE_READWRITE|PAGE_NOCACHE);
    return d->Regs ? STATUS_SUCCESS : STATUS_INSUFFICIENT_RESOURCES;
}
static NTSTATUS Refuse(CTRL1_DMA *d,ULONG why)
{
    InterlockedExchange(&d->Active,0);
    Fail(d,why);return STATUS_DEVICE_NOT_READY;
}
NTSTATUS Ctrl1DmaStart(CTRL1_DMA *d,RING1_OFFLINE_DOMAIN *domain,
                       const struct RING1_LAYOUT *layout,ULONG token,const CTRL1_DMA_OPS *ops)
{
    if(!d || !domain || !layout || !token || token!=layout->Token || !d->Regs || d->Removed ||
       d->Active || d->Faulted || (d->Report.Touched && !d->Report.Restored) ||
       !ops || !ops->PortOwned || !ops->MasterIsOff || !ops->SetMaster ||
       InterlockedCompareExchangePointer(&PinnedAllocation,NULL,NULL))return STATUS_INVALID_DEVICE_STATE;
    d->Report=(CTRL1_DMA_RECEIPT){0}; d->Ops=*ops; d->Report.Token=token; d->Domain=domain;
    if(!VerifyBacking(domain,layout))return Refuse(d,FailTables);
    d->Report.PrivateRoot=(ULONG)(domain->Lease.L1Physical>>12);
    if(!Off(d)){d->Report.Admission=LostOwner;return Refuse(d,FailOwner);}
    if(!ReadReg(d,Version,&d->Report.Version) || (d->Report.Version>>28)!=7){
        d->Report.Admission=BadRead;
        return Refuse(d,FailInitial);
    }
    if(!RequestEntryBlock(d))return Refuse(d,FailInitial);
    if(!WaitBlocked(d))return Refuse(d,FailBlock);
    ULONG cfg=d->Report.OriginalCfg&~OWNED_CFG_MASK;
    if(!Off(d) || !Is(d,Ppn,0) || !Is(d,IntStatus,0) ||
       !Is(d,Tlb0,d->Report.OriginalTlb0) || !Is(d,Cfg,d->Report.OriginalCfg) ||
       !WriteReg(d,Tlb0,0,WayTouched) || !Is(d,Tlb0,0) ||
       !WriteReg(d,Cfg,cfg,CfgTouched) || !Is(d,Cfg,cfg))
        return Refuse(d,FailConfig);
    KeMemoryBarrier();
    if(!Off(d) || !Is(d,Ctrl,7) || !Is(d,Ppn,d->Report.OriginalRoot) || !Is(d,IntStatus,0) ||
       !WriteReg(d,Ppn,d->Report.PrivateRoot,RootTouched) ||
       !ReadReg(d,Ppn,&d->Report.Root) || d->Report.Root!=d->Report.PrivateRoot ||
       !WriteReg(d,Flush,1,0))return Refuse(d,FailRoot);
    if(!Off(d) || !WriteReg(d,Ctrl,5,EnabledTouched) || !ReadReg(d,Ctrl,&d->Report.Ctrl) ||
       d->Report.Ctrl!=5 || !Is(d,Ppn,d->Report.PrivateRoot) || !Is(d,IntStatus,0))
        return Refuse(d,FailEnable);
    d->Report.BlockConfirmed=0;
    InterlockedExchange(&d->Active,1);
    return STATUS_SUCCESS;
}
BOOLEAN Ctrl1DmaUsable(CTRL1_DMA *d,ULONG token)
{
    return token && token==d->Report.Token && ReadAcquire(&d->Active) &&
        !ReadAcquire(&d->Faulted) && !ReadAcquire(&d->Removed) && !d->Report.Pinned;
}
NTSTATUS Ctrl1DmaArmMaster(CTRL1_DMA *d)
{
    if(!Ctrl1DmaUsable(d,d->Report.Token) || d->Report.MasterAttempted ||
       !Off(d) || !Is(d,Ctrl,5) || !Is(d,Ppn,d->Report.PrivateRoot) || !Is(d,IntStatus,0))
        return Refuse(d,FailMaster);
    d->Report.MasterAttempted=1;
    KeMemoryBarrier();
    if(!d->Ops.SetMaster(d->Ops.Context,d->Report.Token,TRUE) ||
       !Ctrl1DmaUsable(d,d->Report.Token) || !Port(d) || !Is(d,Ctrl,5) ||
       !Is(d,Ppn,d->Report.PrivateRoot) || !Is(d,IntStatus,0))return Refuse(d,FailMaster);
    d->Report.MasterArmed=1;
    return STATUS_SUCCESS;
}

BOOLEAN Ctrl1DmaFaultIsr(CTRL1_DMA *d)
{
    if(!d || !d->Regs)return FALSE;
    KIRQL old=Lock(d);
    BOOLEAN handled=FALSE;
    if(d->Regs && !d->Removed && (d->Report.Touched&RootTouched) && !d->Report.Restored){
        ULONG cause=Rd(d,IntStatus);
        if(cause){
            ULONG ctrl=Rd(d,Ctrl);
            BOOLEAN ours=cause!=MAXULONG && (ctrl==5 || ctrl==7) &&
                Rd(d,Ppn)==d->Report.PrivateRoot;
            if(InterlockedExchange(&d->Faulted,1)==0){
                d->Report.FaultStatus=cause;
                if(ours){
                    d->Report.FaultLow=Rd(d,FaultLo);
                    d->Report.FaultInfo=Rd(d,FaultInfo);
                }
            }
            InterlockedExchange(&d->Active,0);
            Fail(d,FailFault);
            if(ours){
                d->Report.Touched|=BlockTouched;
                Wr(d,Ctrl,7);
                Wr(d,IntClear,cause);
                // A same-slave read orders the W1C before returning to GIC.
                (void)Rd(d,IntStatus);
                handled=TRUE;
            }
        }
    }
    Unlock(d,old);
    return handled;
}
void Ctrl1DmaSurprise(CTRL1_DMA *d)
{
    if(!d)return;
    InterlockedExchange(&d->Removed,1);
    InterlockedExchange(&d->Active,0);
    if(d->Regs){
        KIRQL old=Lock(d);
        if(d->Report.Touched && !d->Report.Restored)Fail(d,FailRemoved);
        Unlock(d,old);
    }
}

// A DMA-exposed allocation is retained independently of the WDF object.
// Even if WDF tears the device down and unloads the image, Mm will not
// recycle these contiguous PFNs. A new driver image rejects the live root;
// the firmware token owner must also quarantine this generation on failure.
static NTSTATUS Pin(CTRL1_DMA *d,ULONG code)
{
    Fail(d,code);
    d->Report.Pinned=1;
    if(d->Domain && d->Domain->Allocation){
        (void)InterlockedCompareExchangePointer(&PinnedAllocation,d->Domain->Allocation,NULL);
        // Remove the owner's free capability before any generic PnP cleanup.
        RtlZeroMemory(d->Domain,sizeof(*d->Domain));
    }
    d->Domain=NULL;
    return STATUS_DEVICE_NOT_READY;
}

static BOOLEAN Restore(CTRL1_DMA *d)
{
    ULONG touched=d->Report.Touched;
    ULONG expectedRoot=(touched&RootTouched)?d->Report.PrivateRoot:d->Report.OriginalRoot;
    ULONG expectedCfg=(touched&CfgTouched)?(d->Report.OriginalCfg&~OWNED_CFG_MASK):d->Report.OriginalCfg;
    ULONG expectedWay=(touched&WayTouched)?0:d->Report.OriginalTlb0;
    if(!Off(d) || !d->Report.BlockConfirmed || !Is(d,Ctrl,7) || !Is(d,Ppn,expectedRoot) ||
       !Is(d,Cfg,expectedCfg) || !Is(d,Tlb0,expectedWay) || !Is(d,IntStatus,0))return FALSE;
    if(touched&RootTouched){
        if(!WriteReg(d,Ppn,d->Report.OriginalRoot,0) || !Is(d,Ppn,d->Report.OriginalRoot) ||
           !WriteReg(d,Flush,1,0))return FALSE;
    }
    if((touched&CfgTouched) &&
       (!WriteReg(d,Cfg,d->Report.OriginalCfg,0) || !Is(d,Cfg,d->Report.OriginalCfg)))return FALSE;
    if((touched&WayTouched) &&
       (!WriteReg(d,Tlb0,d->Report.OriginalTlb0,0) || !Is(d,Tlb0,d->Report.OriginalTlb0)))return FALSE;
    if(!Off(d) || !Is(d,IntStatus,0) || !Is(d,Ctrl,7) || !Is(d,Ppn,d->Report.OriginalRoot) ||
       !WriteReg(d,Ctrl,d->Report.OriginalCtrl,0) || !Is(d,Ctrl,d->Report.OriginalCtrl))return FALSE;
    d->Report.Ctrl=d->Report.OriginalCtrl;
    d->Report.Root=d->Report.OriginalRoot;
    d->Report.BlockConfirmed=0;
    d->Report.Restored=1;
    d->Domain=NULL;
    return TRUE;
}
NTSTATUS Ctrl1DmaStop(CTRL1_DMA *d,RING1_OFFLINE_DOMAIN *domain)
{
    if(!d || !domain)return STATUS_INVALID_DEVICE_STATE;
    InterlockedExchange(&d->Active,0);
    if(d->Report.Pinned)return STATUS_DEVICE_NOT_READY;
    if(!d->Report.Touched || d->Report.Restored){d->Domain=NULL;return STATUS_SUCCESS;}
    if(domain!=d->Domain || !Port(d))return Pin(d,FailOwner);
    BOOLEAN off;
    if(d->Report.MasterAttempted){
        // SetMaster can fail after the hardware transaction reached the bus.
        // Attempt to revoke; verify independently regardless of its result.
        (void)d->Ops.SetMaster(d->Ops.Context,d->Report.Token,FALSE);
    }
    off=Off(d);
    d->Report.MasterOff=off;
    if(d->Report.Touched&RootTouched){
        if(!Contain(d))return Pin(d,FailBlock);
    }
    if(!off || !d->Report.BlockConfirmed)return Pin(d,FailStop);
    if(d->Faulted || !Is(d,IntStatus,0))return Pin(d,FailFault);
    if(d->Report.MasterAttempted &&
       (!d->Ops.DrainComplete || !d->Ops.DrainComplete(d->Ops.Context,d->Report.Token)))
        return Pin(d,FailDrain);
    if(!Restore(d))return Pin(d,FailRestore);
    return STATUS_SUCCESS;
}
void Ctrl1DmaRelease(CTRL1_DMA *d,RING1_OFFLINE_DOMAIN *domain)
{
    if(!d || !domain)return;
    (void)Ctrl1DmaStop(d,domain);
    // Pin has detached its backing from the generic free path. PnP has
    // joined interrupt delivery/producers before unmapping the device.
    Ring1ReleaseOffline(domain);
    if(d->Regs){
        KIRQL old=Lock(d);
        PUCHAR regs=d->Regs;
        d->Regs=NULL;
        Unlock(d,old);
        if(regs)MmUnmapIoSpace(regs,SMMU_BYTES);
    }
}
