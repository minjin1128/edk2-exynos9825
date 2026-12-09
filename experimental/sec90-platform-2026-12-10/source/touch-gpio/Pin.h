/* SPDX-License-Identifier: MIT. Narrow IRQ1 contract. All caller operations are serialized. */
#pragma once
#ifdef _KERNEL_MODE
#include <ntddk.h>
typedef UINT32 uint32_t;
typedef UINT64 uint64_t;
#define UINT32_MAX MAXULONG
#define UINT64_MAX MAXULONGLONG
#else
#include <stdint.h>
#endif
#include <stdbool.h>

typedef enum { PinCon, PinData, PinPull, PinTrigger, PinMask, PinPending } PinRegister;
typedef struct {
    void *context;
    uint32_t (*read)(void *context, PinRegister reg);
    void (*write)(void *context, PinRegister reg, uint32_t value);
} PinIo;
typedef struct {
    uint64_t generation;
    bool powered, connected, clxMasked, consumerArmed, fault;
} PinState;
typedef struct { uint32_t con, data, pull, mask; } PinSnapshot;

static inline bool PinOwned(unsigned bank, unsigned pin) { return bank == 0 && pin == 0; }
static inline bool PinOwnedMask(unsigned bank, uint64_t mask) { return bank == 0 && mask == 1; }

bool PinStart(PinState *, const PinIo *, bool restore);
bool PinStop(PinState *, const PinIo *);
bool PinConnect(PinState *, const PinIo *, bool enable);
bool PinClxMask(PinState *, const PinIo *, bool mask);
bool PinSetGate(PinState *, const PinIo *, uint64_t gen, bool arm, bool fault);
bool PinReadState(PinState *, const PinIo *, uint64_t gen, PinSnapshot *);
bool PinReadInterrupt(PinState *, const PinIo *, bool *enabled, bool *pending);
bool PinClear(PinState *, const PinIo *);
