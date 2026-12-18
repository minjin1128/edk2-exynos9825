/* SPDX-License-Identifier: MIT
 * One nonpaged recorder per driver image. A ticket orders observations within
 * one module. Both modules use the system QPC; overlapping intervals are ties.
 * This header is included by exactly one translation unit in each image.
 */
#pragma once
#include <ntddk.h>

#define IRQ1_TRACE_CAPACITY 128
#define IRQ1_TRACE_KINDS 16

typedef enum {
    TraceEnableEnter=1, TraceEnableExit,
    TraceMaskEnter, TraceMaskExit,
    TraceUnmaskEnter, TraceUnmaskExit,
    TraceDisableEnter, TraceDisableExit,
    TraceArmEnter, TraceArmExit,
    TraceIsrEnter, TraceIsrExit
} IRQ1_TRACE_EVENT;

typedef struct {
    volatile LONG64 Commit;
    LONG64 QpcBegin, QpcEnd;
    ULONGLONG Pair;
    ULONG Event;
    LONG Status;
    ULONGLONG Arg0, Arg1;
} IRQ1_TRACE_SLOT;

typedef struct {
    ULONG Magic, Version, Module, Capacity;
    volatile LONG64 Next, Dropped;
    volatile LONG64 Counts[IRQ1_TRACE_KINDS]; /* Counts[0] is active writers. */
    volatile LONG64 Last[IRQ1_TRACE_KINDS];   /* Last ticket for each kind. */
    IRQ1_TRACE_SLOT Slots[IRQ1_TRACE_CAPACITY];
} IRQ1_TRACE_BUFFER;

C_ASSERT(sizeof(IRQ1_TRACE_SLOT) == 56);
C_ASSERT(FIELD_OFFSET(IRQ1_TRACE_BUFFER, Slots) == 288);
C_ASSERT(sizeof(IRQ1_TRACE_BUFFER) == 7456);
DECLSPEC_ALIGN(8) IRQ1_TRACE_BUFFER Irq1Trace = {0x31545249, 1, IRQ1_TRACE_MODULE, IRQ1_TRACE_CAPACITY};

/* Bounded even when preempted by another tracer at DIRQL. Never spin on an
 * interrupted writer. Last/Counts survive rotation; Dropped invalidates any
 * assertion of complete history. Commit remains negative during publication.
 */
static __declspec(noinline) LONG64
TraceIrqEvent(IRQ1_TRACE_EVENT event, LONG64 pair, LONG status, ULONGLONG arg0, ULONGLONG arg1)
{
    InterlockedIncrement64(&Irq1Trace.Counts[0]);
    LONG64 begin = KeQueryPerformanceCounter(NULL).QuadPart;
    LONG64 ticket = InterlockedIncrement64(&Irq1Trace.Next);
    InterlockedIncrement64(&Irq1Trace.Counts[event]);

    BOOLEAN accounted = FALSE;
    LONG64 last = ReadAcquire64(&Irq1Trace.Last[event]);
    for (ULONG i=0; i<4; ++i) {
        if (last >= ticket) {
            accounted = TRUE;
            break;
        }
        LONG64 observed = InterlockedCompareExchange64(&Irq1Trace.Last[event], ticket, last);
        if (observed == last) {
            accounted = TRUE;
            break;
        }
        last = observed;
    }

    IRQ1_TRACE_SLOT *slot = &Irq1Trace.Slots[((ULONGLONG)ticket-1) % IRQ1_TRACE_CAPACITY];
    LONG64 previous = ReadAcquire64(&slot->Commit);
    if (ticket > 0 && previous >= 0 && previous < ticket &&
        InterlockedCompareExchange64(&slot->Commit, -ticket, previous) == previous) {
        slot->QpcBegin = begin;
        slot->Pair = (ULONGLONG)pair;
        slot->Event = (ULONG)event;
        slot->Status = status;
        slot->Arg0 = arg0;
        slot->Arg1 = arg1;
        slot->QpcEnd = KeQueryPerformanceCounter(NULL).QuadPart;
        InterlockedExchange64(&slot->Commit, ticket);
    } else {
        accounted = FALSE;
    }
    if (!accounted)
        InterlockedIncrement64(&Irq1Trace.Dropped);
    InterlockedDecrement64(&Irq1Trace.Counts[0]);
    return ticket;
}
