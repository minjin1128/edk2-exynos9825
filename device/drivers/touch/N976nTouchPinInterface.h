/* SPDX-License-Identifier: MIT. Private kernel interface between IRQ1 GPIO and Y771. */
#pragma once
#include <ntddk.h>

static const GUID N976nTouchPinDeviceGuid =
    {0xf430bac1,0xb7c5,0x4119,{0xa4,0x2f,0x5e,0x61,0x31,0xdb,0x81,0xa2}};
static const GUID N976nTouchPinQueryGuid =
    {0x6982375d,0xef1d,0x4cc3,{0xb8,0x85,0x85,0x6a,0x24,0xda,0x58,0xad}};
#define N976N_TOUCH_PIN_VERSION 1
typedef struct {
    ULONGLONG Generation;
    ULONG Con, Dat, Pull, Mask;
    ULONG Armed, OsEnabled, OsMasked, Faulted;
} N976N_TOUCH_PIN_STATE;
typedef enum {
    N976nTouchPinDisarm = 0, /* D0 lifetime; synchronously mask, leave pending intact. */
    N976nTouchPinArm = 1,    /* Release consumer gate; GpioClx enable/mask also apply. */
    N976nTouchPinFault = 2   /* Sticky inhibit for this device instance, no ACK. */
} N976N_TOUCH_PIN_GATE;
typedef struct {
    INTERFACE Interface;
    /* ExpectedGeneration zero discovers a current powered generation, otherwise exact match required. */
    NTSTATUS (*Snapshot)(PVOID Context, ULONGLONG ExpectedGeneration, N976N_TOUCH_PIN_STATE *State);
    NTSTATUS (*SetGate)(PVOID Context, ULONGLONG ExpectedGeneration, N976N_TOUCH_PIN_GATE Gate);
} N976N_TOUCH_PIN_INTERFACE;
