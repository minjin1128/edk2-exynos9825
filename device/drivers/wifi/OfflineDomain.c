// SPDX-License-Identifier: MIT
#include "OfflineDomain.h"

#define ROOT_BYTES (MSG1_SMMU_L1_WORDS*sizeof(MSG1_U32))
#define TABLE_BYTES sizeof(struct MSG1_TABLE_IMAGE)
#define PAYLOAD_BYTES (TxPayloadPages*MSG1_SMMU_PAGE)
#define ALLOCATION_BYTES (ROOT_BYTES-PAGE_SIZE+TABLE_BYTES+PAYLOAD_BYTES)
C_ASSERT(PAGE_SIZE==MSG1_SMMU_PAGE);
C_ASSERT(TABLE_BYTES==ROOT_BYTES+MSG1_SMMU_L2_PAGES*PAGE_SIZE);

void Ring1ReleaseOffline(RING1_OFFLINE_DOMAIN *d)
{
    if (d->Allocation) MmFreeContiguousMemorySpecifyCache(d->Allocation,ALLOCATION_BYTES,MmNonCached);
    RtlZeroMemory(d,sizeof(*d));
}

NTSTATUS Ring1PrepareOffline(RING1_OFFLINE_DOMAIN *d,const struct RING1_LAYOUT *layout)
{
    PHYSICAL_ADDRESS low={0}, high={0}, boundary={0};
    if (d->Allocation || layout->Status!=Ring1Ready) return STATUS_INVALID_DEVICE_STATE;
    high.QuadPart=(1LL<<36)-1;
    PUCHAR base=MmAllocateContiguousMemorySpecifyCache(ALLOCATION_BYTES,low,high,boundary,MmNonCached);
    if (!base) return STATUS_INSUFFICIENT_RESOURCES;
    d->Allocation=base;
    NTSTATUS status=STATUS_DEVICE_CONFIGURATION_ERROR;
    ULONGLONG pa=MmGetPhysicalAddress(base).QuadPart;
    SIZE_T offset=(SIZE_T)((0-pa)&(ROOT_BYTES-1));
    ULONGLONG root=pa+offset;
    struct MSG1_TABLE_IMAGE *scratch=NULL;
    if ((pa&(PAGE_SIZE-1)) || offset>ROOT_BYTES-PAGE_SIZE || root+TABLE_BYTES+PAYLOAD_BYTES>(1ULL<<36))
        goto done;
    for (SIZE_T pos=0;pos<TABLE_BYTES+PAYLOAD_BYTES;pos+=PAGE_SIZE)
        if ((ULONGLONG)MmGetPhysicalAddress(base+offset+pos).QuadPart!=root+pos) goto done;
    // The IOVA is chosen for this new, private software table only.
    d->Lease=(struct MSG1_TABLE_LEASE){root,root+ROOT_BYTES,root+TABLE_BYTES,
        TxPayloadPages,0x1000000u,TxIovaPages,0};
    scratch=ExAllocatePool2(POOL_FLAG_PAGED,TABLE_BYTES,'1gnR');
    if (!scratch) { status=STATUS_INSUFFICIENT_RESOURCES; goto done; }
    if (!TxBuildDomain(layout,&d->Lease,&d->Plan,scratch)) goto done;

    // Noncached mappings on ARM64 can require aligned accesses. Use WDK
    // 32-bit buffer transfers even when the platform maps these as Device.
    PULONG entries=(PULONG)(base+offset);
    WRITE_REGISTER_BUFFER_ULONG(entries,(PULONG)scratch,(ULONG)(TABLE_BYTES/sizeof(ULONG)));
    RtlZeroMemory(scratch,TABLE_BYTES);
    READ_REGISTER_BUFFER_ULONG(entries,(PULONG)scratch,(ULONG)(TABLE_BYTES/sizeof(ULONG)));
    if (!Msg1VerifyPrivateTable(&d->Lease,d->Plan.Pages,TxPayloadPages,scratch)) goto done;
    ULONG zero[64]={0};
    PULONG payload=(PULONG)(base+offset+TABLE_BYTES);
    for (SIZE_T pos=0;pos<PAYLOAD_BYTES/sizeof(ULONG);pos+=RTL_NUMBER_OF(zero))
        WRITE_REGISTER_BUFFER_ULONG(payload+pos,zero,RTL_NUMBER_OF(zero));
    status=STATUS_SUCCESS;
done:
    if (scratch) ExFreePoolWithTag(scratch,'1gnR');
    if (!NT_SUCCESS(status)) Ring1ReleaseOffline(d);
    return status;
}
