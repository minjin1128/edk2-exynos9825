/* SPDX-License-Identifier: GPL-2.0-only */
#pragma once
#define WV_MAGIC 0x3156574du
#define WV_VERSION 0x005a0114u
typedef struct {
    unsigned int Magic, Size, Version, Complete;
    unsigned int Phase, Fault, Submitted, JobRaw;
    unsigned int MmuRaw, GpuRaw, JsStatus, AsStatus;
    unsigned int AsFault, Exception, Value, Guards;
    unsigned int Verified, Ack, Inactive, Quarantined;
    unsigned int Attached, Clean, Flushed, Polls;
    unsigned int Preflight, PowerHeld, PowerFinal, BufferOK;
    unsigned int Released, SystemFault, Stale, Reserved;
    unsigned long long FileTime, InterruptTime;
} WvReport;
typedef char WvReportSize[sizeof(WvReport)==144 ? 1 : -1];

typedef struct {
    void *ctx;
    int (*read)(void *, unsigned int, unsigned int *);
    int (*write)(void *, unsigned int, unsigned int);
    unsigned long long (*now)(void *);
    void (*stall)(void *, unsigned int);
    int (*sync)(void *, int);
} WvIo;
