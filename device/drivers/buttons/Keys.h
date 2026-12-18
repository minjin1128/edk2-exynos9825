/* SPDX-License-Identifier: MIT */
#pragma once
#include <stdbool.h>
#ifdef _KERNEL_MODE
#include <ntddk.h>
typedef UINT32 uint32_t;
#define UINT32_MAX MAXULONG
#else
#include <stdint.h>
#endif

enum { KeyCount = 3, KeyRegisterCount = 4 };
typedef enum { KeyMux, KeyTrigger, KeyMask, KeyPending } KeyRegister;
typedef struct {
    void *context;
    uint32_t (*read)(void *, unsigned group, KeyRegister);
    void (*write)(void *, unsigned group, KeyRegister, uint32_t);
} KeyIo;

typedef struct {
    unsigned originalMux, originalTrigger;
    bool connected, masked, high;
} KeyLine;

typedef struct {
    KeyLine line[KeyCount];
    bool powered, fault, saved;
} KeyController;

/* All entry points hold the same controller lock, including across GPA0's two lines. */
bool KeysStart(KeyController *, const KeyIo *, bool restore);
bool KeysStop(KeyController *, const KeyIo *, bool save);
bool KeyConnect(KeyController *, const KeyIo *, unsigned bank, bool high);
bool KeyDisconnect(KeyController *, const KeyIo *, unsigned bank);
bool KeySetMask(KeyController *, const KeyIo *, unsigned bank, bool mask);
bool KeyConfigure(KeyController *, const KeyIo *, unsigned bank, bool high);
bool KeyStatus(KeyController *, const KeyIo *, unsigned bank, bool *enabled, bool *pending);
bool KeyClear(KeyController *, const KeyIo *, unsigned bank);
