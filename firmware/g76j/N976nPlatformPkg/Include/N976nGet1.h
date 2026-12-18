/* SPDX-License-Identifier: MIT */
#ifndef N976N_GET1_H_
#define N976N_GET1_H_
#include <N976nAcpm.h>
#include <N976nA55Clock.h>

#define GET1_MAGIC SIGNATURE_32('N','B','S','1')
#define GET1_PHOTO_GUID {0xb3c95b19,0x2177,0x4cce,{0x97,0x56,0xd7,0x38,0x1a,0x7e,0x38,0x3d}}
enum { Get1NotAttempted, Get1Refused, Get1Quarantined, Get1Unconfirmed, Get1Matched };
typedef struct {
  UINT32 Magic, Version, Bytes, Outcome;
  UINT32 Reason, Predicate, Checks, Retire, Requests, Responses, Writes, Sequence;
  UINT32 SramBase, DescriptorOffset, Slots, SlotBytes;
  UINT32 TxRearOffset, TxFrontOffset, TxBaseOffset, RxRearOffset, RxFrontOffset, RxBaseOffset;
  UINT32 MaskBefore, MaskAfter, Before[4], After[4];
  UINT32 Reply[4], BeforeKhz, AfterKhz, BeforeSource, AfterSource, BeforeReason, AfterReason;
  UINT32 ConfirmedKhz, CodecStatus, RawPllBefore[8], RawPllAfter[8];
  UINT32 ApOrdinal, ApCount, PluginOwner, MailboxField;
  UINT32 PendingTxBefore, PendingRxBefore, PendingTxAfter, PendingRxAfter;
} N976N_GET1;
STATIC_ASSERT (sizeof (N976N_GET1) == 68*4, "SEC90 frozen GET1 ABI");
typedef struct {
  CHAR8 Rule[48], ObservedText[64];
  INT32 Node, Length;
  UINT32 Index, Expected, Actual, HasActual;
  UINT32 Bytes, Total, BoardOk, PmicRetired, GateMask;
  UINT64 CurrentEl, Sctlr, Daif, CounterHz;
  UINT32 Stage, TempC, TmuWord1, TmuWord2;
  UINT32 ThermalRequests, ThermalReplies, ThermalRetire, ReturnedKhz;
  UINT32 UpSequence, DownSequence, UpRetire, DownRetire;
  UINT32 FvBase, StartUv, TargetUv, FvHeader;
  UINT32 RawPllRestored[8];
} N976N_GET1_GATE;
#define STEP_START_KHZ 1053000U
#define STEP_TARGET_KHZ 1950000U
#define STEP_START_UV 681250U
#define STEP_TARGET_UV 1006250U
enum { StepBoard = 1, StepThermalChannel, StepTemperature, StepRateChannel,
       StepOppTable, StepStartPll, StepRaise, StepObserve, StepRestore, StepEnd };
typedef struct {
  N976N_GET1 Get;
  N976N_GET1_GATE Gate;
} N976N_GET1_PHOTO;
BOOLEAN N976nGet1Board (CONST VOID *Dtb, UINTN Bytes, N976N_GET1_GATE *Gate);
VOID N976nGet1Run (CONST N976N_ACPM_ADMISSION *Admission, BOOLEAN Board, BOOLEAN PriorRetired,
                   N976N_GET1 *Report, N976N_GET1_GATE *Gate);
#endif
