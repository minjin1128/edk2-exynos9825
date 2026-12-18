/* SPDX-License-Identifier: MIT */
#include <PiDxe.h>
#include <N976nPlatform.h>
#include <Library/BaseLib.h>
#include <Library/BaseMemoryLib.h>
#include <Library/HobLib.h>
#include <Library/IoLib.h>
#include <Library/N976nBootstrapPolicy.h>
#include <Library/UefiBootServicesTableLib.h>
#include <Protocol/MemoryAttribute.h>
#include "ButtonGate.h"
#include "ButtonHobRead.h"
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wunused-function"
#include "TouchIrqRoute.h"
#pragma clang diagnostic pop
#include "ButtonRoute.h"
#include "ButtonLateRoute.h"

#define BUTTON_GUARD  0x31455441474B5442ULL
#define BUTTON_OPEN   0x314F4B42U
typedef struct {
  volatile UINT32 Open;
  UINT32 Early;
  UINT32 Last;
  UINT32 Reserved;
} BUTTON_STATE;

STATIC BUTTON_STATE *mButtonPage;
STATIC UINT32 mButtonExpected;

UINTN N976nButtonGateAddress (VOID) { return (UINTN)mButtonPage; }

BOOLEAN N976nButtonGateValid (VOID)
{
  if (mButtonPage == NULL) return TRUE;
  return mButtonPage->Open == mButtonExpected && mButtonPage->Reserved == 0 &&
    (mButtonPage->Early & ~N976N_BUTTON_KNOWN_REASONS) == 0 &&
    (mButtonPage->Last == N976N_BUTTON_NO_RECORD ||
     (mButtonPage->Last & ~N976N_BUTTON_KNOWN_REASONS) == 0) &&
    *(volatile UINT64 *)((UINT8 *)mButtonPage + EFI_PAGE_SIZE - 8) == BUTTON_GUARD;
}

UINT32 N976nButtonGatePrepare (UINT64 Profile)
{
  UINT32 Early = N976nButtonObservedReasons ();
  if (Profile != N976N_PLATFORM_PROFILE_PHONE || mButtonPage ||
      Early & (N976N_BUTTON_NO_RECORD | ButtonRouteNoBoard | ButtonRouteNoMapping)) return 0;
  EFI_PHYSICAL_ADDRESS Page = N976N_BOOTSTRAP_HEAP_END - EFI_PAGE_SIZE;
  EFI_MEMORY_ATTRIBUTE_PROTOCOL *Attrs = NULL;
  UINT64 Flags = 0;
  if (EFI_ERROR (gBS->LocateProtocol (&gEfiMemoryAttributeProtocolGuid, NULL, (VOID **)&Attrs)) ||
      !Attrs || !Attrs->SetMemoryAttributes || !Attrs->GetMemoryAttributes ||
      EFI_ERROR (gBS->AllocatePages (AllocateMaxAddress, EfiACPIMemoryNVS, 1, &Page))) return 0;
  if (Page < N976N_BOOTSTRAP_HEAP_BASE || Page > N976N_BOOTSTRAP_HEAP_END - EFI_PAGE_SIZE ||
      Page > MAX_UINT32 || (Page & EFI_PAGE_MASK) ||
      EFI_ERROR (Attrs->SetMemoryAttributes (Attrs, Page, EFI_PAGE_SIZE, EFI_MEMORY_XP)) ||
      EFI_ERROR (Attrs->GetMemoryAttributes (Attrs, Page, EFI_PAGE_SIZE, &Flags)) ||
      Flags != EFI_MEMORY_XP) {
    gBS->FreePages (Page, 1);
    return 0;
  }
  BUTTON_STATE *P = (VOID *)(UINTN)Page;
  ZeroMem (P, EFI_PAGE_SIZE);
  P->Early = Early;
  P->Last = N976N_BUTTON_NO_RECORD;
  *(UINT64 *)((UINT8 *)P + EFI_PAGE_SIZE - 8) = BUTTON_GUARD;
  MemoryFence ();
  mButtonPage = P;
  return (UINT32)Page;
}

VOID N976nButtonGateClear (VOID)
{
  if (mButtonPage) {
    mButtonExpected = 0;
    mButtonPage->Open = 0;
    MemoryFence ();
  }
}

VOID N976nButtonGateCommit (VOID)
{
  if (!mButtonPage || !N976nButtonGateValid ()) return;
  N976nButtonGateClear ();
  mButtonPage->Last = N976nButtonLateReasons (mButtonPage->Early);
  MemoryFence ();
  if (mButtonPage->Last == 0) {
    mButtonExpected = BUTTON_OPEN;
    mButtonPage->Open = mButtonExpected;
    MemoryFence ();
  }
}
