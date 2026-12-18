// Adapted from pinned Exynos9820WlanCx. See LICENSE-9820.txt.


#include <ntddk.h>
#define CX_TLV_TAG  'tClW'

void * __cdecl
operator new(size_t Size)
{
    return ExAllocatePool2(POOL_FLAG_NON_PAGED, (Size != 0) ? Size : 1, CX_TLV_TAG);
}

void * __cdecl
operator new[](size_t Size)
{
    return ExAllocatePool2(POOL_FLAG_NON_PAGED, (Size != 0) ? Size : 1, CX_TLV_TAG);
}

void * __cdecl
operator new(size_t Size, ULONG_PTR AllocationContext) noexcept
{
    UNREFERENCED_PARAMETER(AllocationContext);   /* always 0 here (see file comment) */
    return ExAllocatePool2(POOL_FLAG_NON_PAGED, (Size != 0) ? Size : 1, CX_TLV_TAG);
}

void * __cdecl
operator new[](size_t Size, ULONG_PTR AllocationContext) noexcept
{
    UNREFERENCED_PARAMETER(AllocationContext);
    return ExAllocatePool2(POOL_FLAG_NON_PAGED, (Size != 0) ? Size : 1, CX_TLV_TAG);
}

void __cdecl
operator delete(void *P) noexcept
{
    if (P != nullptr) {
        ExFreePoolWithTag(P, CX_TLV_TAG);
    }
}

void __cdecl
operator delete[](void *P) noexcept
{
    if (P != nullptr) {
        ExFreePoolWithTag(P, CX_TLV_TAG);
    }
}

void __cdecl
operator delete(void *P, size_t) noexcept
{
    if (P != nullptr) {
        ExFreePoolWithTag(P, CX_TLV_TAG);
    }
}

void __cdecl
operator delete[](void *P, size_t) noexcept
{
    if (P != nullptr) {
        ExFreePoolWithTag(P, CX_TLV_TAG);
    }
}

/* operator delete(void *, ULONG_PTR) - the TLV library's placement delete - is the sized delete above: ULONG_PTR and
   size_t are the same 64-bit type on ARM64. */
