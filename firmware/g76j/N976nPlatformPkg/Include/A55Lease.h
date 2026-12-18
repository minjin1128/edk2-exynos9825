/* SPDX-License-Identifier: MIT */
#ifndef N976N_A55_LEASE_H
#define N976N_A55_LEASE_H
#include <N976nGet1.h>
EFI_STATUS A55LeasePublish(CONST N976N_GET1_PHOTO *matched);
UINT64 A55LeaseAddress(VOID);
EFI_STATUS A55LeaseCheck(UINT64 profile);
EFI_STATUS A55LeaseRelease(UINT64 profile);
#endif
