/* SPDX-License-Identifier: MIT */
#include <PiDxe.h>
#include <A55Lease.h>
#include <A55Grant.h>
#include <Library/BaseLib.h>
#include <Library/BaseMemoryLib.h>
#include <Library/UefiBootServicesTableLib.h>
#include <Protocol/MemoryAttribute.h>

STATIC A55Grant *mGrant;
STATIC_ASSERT(sizeof(A55Grant)==56 && OFFSET_OF(A55Grant,crc32)==48 &&
              OFFSET_OF(A55Grant,state)==52, "shared Windows grant ABI");

UINT64 A55LeaseAddress(VOID) { return (UINTN)mGrant; }

EFI_STATUS A55LeaseCheck(UINT64 profile)
{
  if (profile==N976N_PLATFORM_PROFILE_QEMU)
    return mGrant ? EFI_COMPROMISED_DATA : EFI_SUCCESS;
  if (profile!=N976N_PLATFORM_PROFILE_PHONE || !mGrant ||
      !A55GrantValid(mGrant,(UINT32)(UINTN)mGrant) || mGrant->state!=A55Prepared ||
      *(volatile UINT64 *)((UINT8 *)mGrant+4088)!=A55_GRANT_GUARD)
    return EFI_SECURITY_VIOLATION;
  return EFI_SUCCESS;
}

/* Called only after validation of the current boot's unique BOOST1 report.
 * Windows will inspect the live layout again before any channel operation. */
EFI_STATUS A55LeasePublish(CONST N976N_GET1_PHOTO *p)
{
  if (mGrant || !p) return EFI_ACCESS_DENIED;
  EFI_PHYSICAL_ADDRESS page=0x95fde000ULL-4096;
  EFI_STATUS status=gBS->AllocatePages(AllocateMaxAddress,EfiACPIMemoryNVS,1,&page);
  if (EFI_ERROR(status)) return status;
  EFI_MEMORY_ATTRIBUTE_PROTOCOL *mem=NULL;
  UINT64 attrs=0;
  if (page<0x92001000ULL || page>=0x95fde000ULL || (page&4095) ||
      EFI_ERROR(gBS->LocateProtocol(&gEfiMemoryAttributeProtocolGuid,NULL,(VOID **)&mem)) ||
      !mem || !mem->SetMemoryAttributes || !mem->GetMemoryAttributes ||
      EFI_ERROR(mem->SetMemoryAttributes(mem,page,4096,EFI_MEMORY_XP)) ||
      EFI_ERROR(mem->GetMemoryAttributes(mem,page,4096,&attrs)) || attrs!=EFI_MEMORY_XP) {
    gBS->FreePages(page,1);
    return EFI_SECURITY_VIOLATION;
  }
  A55Grant *g=(VOID *)(UINTN)page;
  ZeroMem(g,4096);
  *g=(A55Grant){ .magic=A55_GRANT_MAGIC,.version=1,.bytes=sizeof(*g),
    .page_address=(UINT32)page,.channel_mask=0x201,.processors=4,
    .base_khz=p->Gate.ReturnedKhz,.peak_khz=p->Get.AfterKhz,
    .up_sequence=p->Gate.UpSequence,.down_sequence=p->Gate.DownSequence,
    .fv_offset=p->Gate.FvBase,.rate_descriptor=p->Get.DescriptorOffset,
    .state=A55Prepared };
  g->crc32=A55GrantCrc(g);
  if (!A55GrantValid(g,(UINT32)page)) {
    gBS->FreePages(page,1);
    return EFI_COMPROMISED_DATA;
  }
  *(UINT64 *)((UINT8 *)g+4088)=A55_GRANT_GUARD;
  MemoryFence();
  mGrant=g;
  return EFI_SUCCESS;
}

EFI_STATUS A55LeaseRelease(UINT64 profile)
{
  EFI_STATUS status=A55LeaseCheck(profile);
  if (EFI_ERROR(status) || !mGrant) return status;
  MemoryFence();
  mGrant->state=A55Released;
  MemoryFence();
  return EFI_SUCCESS;
}
