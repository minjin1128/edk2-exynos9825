/* SPDX-License-Identifier: MIT
 * Test-only BSP, exception handler and OS entry. Slots 1..5 on virt model
 * N976N IF2..6. Only the first banked ITARGETSR0 read is translated. All GIC
 * writes, interrupt acknowledgement, EOIR and WFI run on virt's real GICv2.
 */
#include <N976nA55Entry.h>
#define CODE 0x41000000
#define REPORT 0x43000000
#define S2 0x43800000
    .text
    msr daifset,#15
    mov x27,#REPORT
    mov x28,#0x08000000
    mov w8,#1
    str w8,[x28]
    dsb sy
    mov x19,#1
.Lstart:
    mov x0,#3
    movk x0,#0xc400,lsl #16
    mov x1,x19
    adr x2,.Lap
    mov x3,x19
    smc #0
    cbnz x0,.Lreport
    add x19,x19,#1
    cmp x19,#6
    b.lo .Lstart
    mov x19,#1
    mov x20,#CODE
.Lwait:
    add x21,x20,#0x1000
    mrs x22,CNTPCT_EL0
    mrs x23,CNTFRQ_EL0
    add x23,x23,x22
.Lpoll:
    ldr x8,[x21,#N976N_A55_W_PARKED_OFF]
    cbnz x8,.Lnext
    mrs x8,CNTPCT_EL0
    cmp x8,x23
    b.lo .Lpoll
.Lnext:
    add x20,x20,#0x4000
    add x19,x19,#1
    cmp x19,#6
    b.lo .Lwait
    /* Allow accepted APs to enter WFI before writing the mailbox, and rejected
     * APs to reach their park loop. All waits have a bounded host timeout. */
    bl .Lsettle
    mov x19,#1
    mov x20,#CODE
.Lrelease:
    add x21,x20,#0x2000
    adr x8,.Los_entry
#ifdef ZERO_JUMP
    mov x8,xzr
#elif defined(UNALIGNED_JUMP)
    add x8,x8,#1
#endif
    str x8,[x21,#8]
    dsb sy
    add w8,w19,#1              /* Exynos ParkingId = physical GIC IF. */
#ifdef WRONG_PARKING_ID
    mov w8,#1
#endif
    str w8,[x21]
    dsb sy
    mov w8,#1
    lsl w8,w8,w19              /* Actual QEMU target bits are dense. */
    lsl w8,w8,#16
    add w8,w8,#5
    str w8,[x28,#0xf00]
    dsb sy
    add x20,x20,#0x4000
    add x19,x19,#1
    cmp x19,#6
    b.lo .Lrelease
    bl .Lsettle
    mov x8,#1
    str x8,[x27]
.Lreport:
    dsb sy
    mov x9,#0x09000000
    mov w8,#68
    str w8,[x9]
    mov w8,#33
    str w8,[x9]
.Lpark:
    wfe
    b .Lpark
.Lsettle:
    mrs x8,CNTPCT_EL0
    mrs x9,CNTFRQ_EL0
    mov x10,#10
    udiv x9,x9,x10
    add x9,x9,x8
1:  mrs x10,CNTPCT_EL0
    cmp x10,x9
    b.lo 1b
    ret
.Los_entry:
    /* Identify the shim record from the mailbox address, independent of IDs. */
    mov x1,#CODE
    sub x1,x0,x1
    lsr x1,x1,#14
    mov x2,#REPORT
    add x2,x2,#64
    add x2,x2,x1,lsl #6
    str x0,[x2,#24]
    ldr x1,[x0,#8]
    str x1,[x2,#32]
    mrs x1,SCTLR_EL1
    str x1,[x2,#40]
    mrs x1,DAIF
    str x1,[x2,#48]
    mov x1,#0x574a
    str x1,[x2,#56]
    dsb sy
    b .Lpark
.Lap:
    msr daifset,#15
    sub x12,x0,#1              /* QEMU PSCI context: dense slot 1..5. */
    mov x8,#CODE
    add x8,x8,x12,lsl #14
    msr ELR_EL2,x8
    mov x9,#0x81000000
    add x4,x0,#1               /* N976N physical core number 2..6. */
    add x9,x9,x4,lsl #8
    ldr x11,.La55_midr
    cmp x4,#4
    b.lo .Lids
    ldr x11,.La75_midr
    cmp x4,#6
    b.ne .Lids
    mov x9,#0x80000000
    add x9,x9,#0x100
    ldr x11,.Lm4_midr
#ifdef WRONG_MT
    orr x9,x9,#0x1000000
#elif defined(WRONG_MIDR)
    add x11,x11,#16
#elif defined(WRONG_AFF3)
    orr x9,x9,#0x100000000
#elif defined(REVISION)
    orr x11,x11,#15
#endif
.Lids:
    msr VPIDR_EL2,x11
    msr VMPIDR_EL2,x9
    mov x1,#3
    msr CNTHCTL_EL2,x1
    mov x1,#0x3c5
    msr SPSR_EL2,x1
    mrs x1,SCTLR_EL1
    mov x2,#0x1005
    bic x1,x1,x2
    bic x1,x1,#0x2000000
#ifdef BIG_ENDIAN
    cmp x4,#6
    b.ne 1f
    orr x1,x1,#0x2000000
1:
#endif
    msr SCTLR_EL1,x1
    adr x1,.Lvectors
    msr VBAR_EL2,x1
    mov x1,#0x43c00000
    add x1,x1,x0,lsl #12
    mov sp,x1
    mov x1,#S2
    add x1,x1,x12,lsl #14
    orr x1,x1,x0,lsl #48      /* One VMID + private page table per AP. */
    msr VTTBR_EL2,x1
    mov x1,#0x60
    movk x1,#0x8000,lsl #16
    msr VTCR_EL2,x1
    isb
    tlbi vmalls12e1
    dsb ish
    isb
    mov x1,#0x80000000
    orr x1,x1,#1
    msr HCR_EL2,x1
    isb
    eret
    .p2align 3
.La55_midr: .quad 0x411fd050
.La75_midr: .quad 0x412fd0a1
.Lm4_midr: .quad 0x531f0030
    .balign 2048
.Lvectors:
    .rept 8
    b .Ltrap_failed
    .balign 128
    .endr
    b .Ltarget_read             /* Synchronous exception from lower EL A64. */
    .balign 128
    .rept 7
    b .Ltrap_failed
    .balign 128
    .endr
.Ltarget_read:
    stp x0,x1,[sp,#-64]!
    stp x2,x3,[sp,#16]
    stp x4,x5,[sp,#32]
    mrs x0,ESR_EL2
    lsr x1,x0,#26
    cmp x1,#0x24
    b.ne .Ltrap_failed
    tbnz x0,#6,.Ltrap_failed   /* A write must never take the first fault. */
    mrs x0,FAR_EL2
    ldr x1,.Lexpected_far
    cmp x0,x1
    b.ne .Ltrap_failed
    mrs x0,ELR_EL2
    ldr w1,[x0]
    ldr w2,.Lexpected_ldr        /* Exact Rt/size/addressing mode, no guessed Rt. */
    cmp w1,w2
    b.ne .Ltrap_failed
    mrs x3,MPIDR_EL1
    and x3,x3,#0xff
    sub x4,x3,#1
    mov x2,#REPORT
    add x2,x2,#64
    add x2,x2,x4,lsl #6
    mov x5,#0x08000000
    ldr w8,[x5,#0x800]          /* Read native banked target before translating. */
    str x8,[x2]
    lsl w8,w8,#1
#ifdef WRONG_INTERFACE
    cmp x3,#5
    b.ne 1f
    mov w8,#0x20202020
1:
#endif
    str x8,[x2,#8]
    str x1,[x2,#16]
    mov x2,#S2
    add x2,x2,x4,lsl #14
    add x2,x2,#0x2000
    mov x5,#0x08000000
    add x5,x5,#0x4c3
    str x5,[x2,#0x808]          /* IPA 0x10101000 -> native GICD for later accesses. */
    dsb ishst
    tlbi vmalls12e1
    dsb ish
    isb
    add x0,x0,#4
    msr ELR_EL2,x0
    ldp x4,x5,[sp,#32]
    ldp x2,x3,[sp,#16]
    ldp x0,x1,[sp],#64
    eret
.Ltrap_failed:
    wfe
    b .Ltrap_failed
    .p2align 3
.Lexpected_far: .quad 0x10101800
.Lexpected_ldr: ldr w8,[x17,#0x800]
