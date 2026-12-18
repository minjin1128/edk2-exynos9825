/* SPDX-License-Identifier: GPL-2.0
 * N976N IRQ1 derivative of ilyatbn/exynos-woa MaliG76Probe,
 * based on gahingwoo's m1probe 16f7e7c6. See NOTICE and LICENSE.
 */
#pragma once
typedef unsigned int G76Word;
typedef unsigned long long G76Address;
typedef char G76WordIs32Bits[(sizeof(G76Word) == 4) ? 1 : -1];
typedef char G76AddressIs64Bits[(sizeof(G76Address) == 8) ? 1 : -1];

/* JOB1 maps the sixth resource. Only interrupt and read-only idle probes. */
#define G76_JOB_BASE 0x18501000ull
#define G76_JOB_BYTES 0x1000u
enum G76Window { G76_PMU, G76_CMU, G76_GPU, G76_TOP, G76_MMU, G76_JOB, G76_WINDOWS };
#define G76_PAGE 0x1000u
#define G76_EMBEDDED_CONFIG 0x100u
#define G76_DOMAIN_CONFIG   0x380u
#define G76_PCLK_GATE       0x000u
#define G76_EMBEDDED_STATUS 0x104u
#define G76_DOMAIN_STATUS   0x384u
#define G76_GPU_GATE        0x004u
#define G76_GATE_ON         0x00200000u
#define G76_ID              0x72110000u
#define G76_SHADERS         0x00770077u
#define G76_MAGIC           0x36554d4du
#define G76_VERSION         0x005a0110u
#define G76_RESET_IRQ       0x100u
#define G76_RESET_VERIFIED  0x40u
#define G76_POWER_IRQ       0x600u
#define G76_CLEAN_IRQ       0x20000u
#define G76_COUNTING        0x40u
#define G76_COUNTING_N976N  0x41u  /* FIX1 run01, not a generic bit-0 exemption */
static const G76Address G76Pa[G76_WINDOWS] = {0x15862000ull,0x18402000ull,0x18500000ull,0x1a240000ull,0x18502000ull,G76_JOB_BASE};
static const G76Word G76Len[G76_WINDOWS] = {G76_PAGE,G76_PAGE,G76_PAGE,3*G76_PAGE,G76_PAGE,G76_JOB_BYTES};

enum G76Result {
    G76_NONE, G76_MAP, G76_POWER, G76_GATE, G76_MODEL, G76_INVALID_READ,
    G76_PLL, G76_OWNER, G76_FAULT, G76_TIMEOUT, G76_WRITE, G76_TIMER,
    G76_TORN, G76_STALLED, G76_POST, G76_NOT_INITIAL, G76_MEASURED
};
enum G76Phase {
    G76_CHECK, G76_IDLE, G76_TILER, G76_READY, G76_START, G76_SAMPLE,
    G76_STOP, G76_CLEAN, G76_CLEAN_ACK, G76_RETIRE, G76_ACK, G76_FINAL, G76_DONE,
    G76_ACK_RESET = 13 /* Actions bit 13: initial RESET_COMPLETED acknowledged */
};
typedef struct {
    G76Word Con0, Con2, Status, Raw, Mask, Pending, Fault;
    G76Word Shader, Tiler, L2, ShaderTrans, TilerTrans, L2Trans;
    G76Word ShaderBusy, TilerBusy, L2Busy;
} G76State;
typedef struct {
    G76Address Before, Count, After;
} G76Count;
#define G76_GSI 321u
#define G76_IRQS 3u
static const G76Word G76Gsi[G76_IRQS] = { G76_GSI,319u,320u };
typedef struct {
    G76Word Raw, Mask, Pending, Status[8], Fault[8], Valid;
} G76MmuSample;
typedef struct {
    G76Word RawGsi, Vector, Irql;
} G76ExtraIrq;

/* Samsung d2xks bv_r32p1 MMU_REG / MMU_AS_REG. The command, clear,
 * fault address and job registers are excluded even from reads. */
static inline int G76MmuAllowed(unsigned off)
{
    return off == 0 || off == 8 || off == 12 ||
        (!(off & 3u) && off >= 0x400 && off < 0x600 &&
          ((off & 63u) <= 0x14 || (off & 63u) == 0x28 || (off & 63u) == 0x1c ||
           (off & 63u) == 0x30 || (off & 63u) == 0x34));
}
typedef struct {
    G76Word Valid, Modes, Table, Attr, Lock, CfgExtra, Unstable, Empty;
    } G76Inventory;
typedef struct {
    G76Word Enabled, Armed, Injected, IsrCount;
    G76Word Claimed, Raw, Mask, Pending;
    G76Word MaskOff, Ack, Drained, Waits;
    G76Word Error, Writes, StaleSession, Reserved;
    } G76MmuTest;
typedef struct {
    G76Word RawGsi, Vector, Irql, Enabled, Arm, MaskWrites, IsrCount, Claimed;
    G76Word IsrMask, IsrPending, IsrRaw, IsrFault, MaskAfter, PendingAfter;
    G76Word AckChecked, Error, Waits, CapsValid;
    G76Word MemFeatures, MmuFeatures, AsPresent, JsPresent, Reserved[2];
} G76Interrupt;
enum G76IrqFailure {
    IRQ_OK, IRQ_OFFLINE, IRQ_GUARD, IRQ_PRE, IRQ_MASK, IRQ_PROOF,
    IRQ_DRAIN, IRQ_TIMEOUT, IRQ_CLOCK, IRQ_LATE, IRQ_ACK, IRQ_CAPS
};
/* Trace is only updated with the MMU interrupt lock held during this
 * one-shot transaction. Valid distinguishes unobserved words from zeros. */
#define G76_MMU_LIMIT 5000000u /* 500 ms in interrupt time, 100 ns units */
enum G76StopSource {
    STOP_NONE, STOP_ISR, STOP_TIMEOUT, STOP_CLOCK, STOP_ARM, STOP_DISABLE
};
typedef struct {
    G76Word Entries, Rejected, FirstReject, FirstMessage;
    G76Word StopSource, CleanupError, Detail, Observed;
    G76Word Valid, MaskAfter, PendAfter, RawAfter;
    G76Word FinalRaw, FinalMask, FinalPend, Elapsed100ns;
    G76Word Limit100ns, DeadlineFlags, SleepCount, FirstIsr100ns;
    /* FirstMessage is the first rejection. FirstEntryMessage also records
     * a successful delivery. Entries, not a zero ID, signals availability. */
    G76Word FirstEntryMessage, GpuStatusBeforeMaskOff, GpuStatusAfterMaskOff;
    G76Word StatusValid; /* bit 0 before disarm, bit 1 after, before CLEAR */
} G76MmuTrace;

/* Under the MMU interrupt lock, before arm, mask only, injected, masked,
 * after CLEAR. Valid is written last. AS0 root addresses are not emitted. */
typedef struct {
    G76Word GpuStatus, Raw, Mask, Pending;
    G76Word GpuFault, GpuRaw, GpuMask, GpuPending;
    G76Word AsStatus, AsFault, AsConfig, Valid;
} G76MmuPhase;

/* Immediately before the final RAW ownership read. Valid bits 0 and 1
 * indicate MASK and PENDING reads. LatchedClear records an issued write,
 * not a successful retirement or a decoded hardware status bit. */
typedef struct {
    G76Word Mask, Pending, Valid, LatchedClear;
} G76MmuProof;

/* R32P1 JM. COMMAND_NEXT is read to detect outstanding work. No JS
 * command, descriptor, address, affinity, configuration or data writes. */
static inline int G76JobAllowed(unsigned off)
{
    return off==0 || off==8 || off==12 ||
        (off>=0x800 && off<0x980 && ((off&127u)==0x24 || (off&127u)==0x60));
}
typedef struct {
    G76Word Raw,Mask,Pending,GpuStatus,Slot[3],NextBusyMask;
} G76JobPhase;
typedef struct {
    G76Word Armed,Injected,Entries,FirstId,Claimed,MaskOff,Ack,Drained;
    G76Word Writes,Waits,Elapsed100ns,StopSource,Error,Detail,Observed,ValidMask;
    G76Word RecheckMask,RecheckPend,RecheckRaw,ProofValid,PostChecked,Sleeps,ClockFlags,Reserved;
    G76JobPhase Sample[5];
} G76Job;
/* MMU6. The first five proofs have no hardware producer on G76J.
 * AS lifetimes are modeled solely in private CPU variables. */
#define G76_AS_BLOCKED 0x1fu
typedef struct {
    G76Word LegacyMask, UnmappedMask, SlotBit, AsMatched, JobQuiet;
    G76Word OwnerProof, UnmappedWrites, UnmappedVerified, RootWrites, RootVerified, Restored;
    G76Word CpuPlan, CpuAttach, CpuWalk, CpuDetach, CpuRestore, GuardVerified;
    G76Word Blocked, AsError, AsDetail;
} G76Plan;
typedef struct {
    G76Word Magic, Size, Driver, Result, Complete, Phase, FailedAt, Secondary;
    G76Word Id, LastId, ShaderLo, ShaderHi, TilerLo, TilerHi, L2Lo, L2Hi;
    G76Word EmbeddedConfig, Embedded, DomainConfig, Domain, PclkGate, Gate;
    G76Word GpuReads, LastOffset, Writes, LastWrite, LastValue, Actions;
    G76Word Polls, Valid, Attempts, Held;
    G76State Pre, Ready, Run, Post, Last;
    G76Count Tick[2];
    G76Address FileTime, InterruptTime;
    G76Interrupt Irq;
    struct {
        G76Word Result, EnablerStatus, BufferStatus, Bytes;
        G76Word LengthOK, VaAligned, BusAligned, BusLow;
        G76Word IdentityMask, LowMask, PostMask, Built;
        G76Word CheckedPages, ClearedPages, DeleteRequested, Quarantined;
    } Memory;
    G76ExtraIrq Extra[2];
    G76MmuSample Mmu[2];
    /* No addresses in the ABI. Modes is 8 nibbles, AS0 in bits 3:0.
     * Other As fields are 8-bit masks. CfgExtra excludes address mode. */
    G76Inventory As[2];
    G76MmuTest Test;
    struct {
        G76Word Built, Levels, Leaf, Boundary;
        G76Word Verified, Mismatch, Reserved[2];
    } Walk;
    G76MmuTrace Trace;
    G76MmuPhase Samples[5];
    G76MmuProof Proof;
    struct { G76Word MemoryCount, JobBytes, JobGsi, Connected; } Resources;
    G76Inventory AfterIrqAs;
    G76MmuSample AfterIrqMmu;
    G76Job Job;
    G76Inventory AfterJobAs;
    G76MmuSample AfterJobMmu;
    G76Plan Plan;
} G76Report;
typedef char G76ReportSize[(sizeof(G76Report) == 1944) ? 1 : -1];

typedef struct {
    void *Context;
    int (*Map)(void *, unsigned);
    G76Word (*Read)(void *, unsigned, unsigned);
    void (*Unmap)(void *, unsigned);
    int (*Write)(void *, unsigned, G76Word);
    G76Address (*Now)(void);
    void (*Wait)(void);
    int (*Pulse)(void *, G76Report *);
    int (*TestMmu)(void *, G76Report *);
    int (*TestJob)(void *, G76Report *);
} G76Io;

int G76Permitted(unsigned offset, G76Word value);
int G76Resource(unsigned index, G76Address raw, G76Address translated, G76Word rawBytes, G76Word bytes);
void G76Initialize(G76Report *s);
void G76Sample(const G76Io *io, G76Report *report);
