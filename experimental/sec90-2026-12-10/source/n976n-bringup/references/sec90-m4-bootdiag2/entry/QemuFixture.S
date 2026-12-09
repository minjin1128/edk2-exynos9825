/* SPDX-License-Identifier: MIT
 * QEMU virt, seven vCPUs. CPU4 and CPU6 run the diagnostic blobs. EL2
 * supplies the board CPU IDs and aliases only the two hardcoded GIC pages.
 * All ordinary data exchange uses real EL1 identity page tables on both ends.
 */
#include "DiagAbi.h"
#include <N976nA55Entry.h>
#define CODE4 0x41000000
#define CODE6 0x41010000
#define REPORT 0x43000000
#define S2 0x43800000
#define S1 0x43900000
#define SHARED 0x44000000
#define TCR 0x00803519 /* 39-bit VA, WB/ISH 4KiB walks, disable TTBR1 */
#define ROUNDS 32
    .text
    msr daifset,#15
    mov x19,#4
.Lstart:
    mov x0,#3
    movk x0,#0xc400,lsl #16
    mov x1,x19
    adr x2,.Lap
    mov x3,x19
    smc #0
    cbnz x0,.Lfail_early
    add x19,x19,#2
    cmp x19,#6
    b.ls .Lstart
    mov x8,#0x80000000
    msr HCR_EL2,x8
    mov x8,#3
    msr CNTHCTL_EL2,x8
    mov x8,#0x3c5
    msr SPSR_EL2,x8
    adr x8,.Lbsp
    msr ELR_EL2,x8
    isb
    eret

.Lap:
    mov x8,#3
    msr CNTHCTL_EL2,x8
    mov x8,#0x3c5
    msr SPSR_EL2,x8
    mov x8,#CODE4
    mov x9,#0x81000000
    add x9,x9,#0x400
    ldr x11,.La75_midr
    cmp x0,#4
    b.eq 1f
    mov x8,#CODE6
    mov x9,#0x80000000
    add x9,x9,#0x100
    ldr x11,.Lm4_midr
1:  add x12,x8,#0x4000
    msr VBAR_EL1,x12
    add x8,x8,#BD_PREFIX
    msr ELR_EL2,x8
    msr VPIDR_EL2,x11
    msr VMPIDR_EL2,x9
    mov x8,#S2
    msr VTTBR_EL2,x8
    mov x8,#0x60
    movk x8,#0x8000,lsl #16
    msr VTCR_EL2,x8
    isb
    tlbi vmalls12e1
    dsb ish
    isb
    mov x8,#0x80000000
    orr x8,x8,#1
    msr HCR_EL2,x8
    isb
    eret
.La75_midr: .quad 0x412fd0a1
.Lm4_midr:  .quad 0x531f0030

.Lbsp:
    mov x27,#REPORT
    mov x28,#0x08000000
    mov w1,#1
    str w1,[x28]
    mov x2,#S1
    msr TTBR0_EL1,x2
    mov x2,#(TCR & 0xffff)
    movk x2,#(TCR >> 16),lsl #16
    msr TCR_EL1,x2
    mov x2,#0xff00
    msr MAIR_EL1,x2
    dsb sy
    isb
    tlbi vmalle1
    dsb sy
    isb
    mrs x2,SCTLR_EL1
    mov x1,#0x1005
    orr x2,x2,x1
    msr SCTLR_EL1,x2
    isb
    mrs x8,SCTLR_EL1
    str x8,[x27,#8]
    /* Independent read of the nine model-native feature registers. */
    mrs x8,ID_AA64ISAR0_EL1
    str x8,[x27,#32]
    mrs x8,ID_AA64ISAR1_EL1
    str x8,[x27,#40]
    mrs x8,ID_AA64PFR0_EL1
    str x8,[x27,#48]
    mrs x8,ID_AA64MMFR0_EL1
    str x8,[x27,#56]
    mrs x8,ID_AA64MMFR1_EL1
    str x8,[x27,#64]
    mrs x8,CTR_EL0
    str x8,[x27,#72]
    mrs x8,DCZID_EL0
    str x8,[x27,#80]
    mrs x8,ID_AA64PFR1_EL1
    str x8,[x27,#88]
    mrs x8,ID_AA64MMFR2_EL1
    str x8,[x27,#96]
    mov x20,#0
.Lcpu:
    mov x19,#CODE4
    mov x23,#4
    cbz x20,1f
    mov x19,#CODE6
    mov x23,#6
1:  add x21,x19,#4096
    add x22,x19,#0x3000
    add x0,x21,#N976N_A55_W_PARKED_OFF
    ldr x1,.Lparkmark
    bl .Lwait
    cbnz w0,.Lfail
    add x8,x19,#BD_ARRIVAL
    str x8,[x22,#8]
    dsb sy
    mov x8,x23
#ifdef WRONG_ID
    cbz x20,1f
    mov x8,#5
1:
#endif
    str w8,[x22]
    dsb sy
    mov w8,#1
    lsl w8,w8,w23
    lsl w8,w8,#16
    add w8,w8,#5
    str w8,[x28,#0xf00]
    add x0,x21,#BD_ARR_DONE
    mov x1,#BD_ARR_MARK
    bl .Lwait
#ifdef WRONG_ID
    cbz x20,1f
    cbnz w0,.Lpass
    b .Lfail
1:
#endif
    cbnz w0,.Lfail
    add x20,x20,#1
    cmp x20,#2
    b.lo .Lcpu
    /* Post the fixed probe to both parked APs before the first WB attempt. */
    mov x8,#BD_ISA_CMD
    mov x19,#CODE4
    add x21,x19,#4096
    str x8,[x21,#BD_CMD]
    mov x19,#CODE6
    add x21,x19,#4096
    str x8,[x21,#BD_CMD]
    dsb sy
    sev
    mov x20,#0
.Lisa:
    mov x19,#CODE4
    cbz x20,1f
    mov x19,#CODE6
1:  add x21,x19,#4096
    add x0,x21,#BD_ISA_DONE
    mov x1,#BD_ISA_MARK
    bl .Lwait
    cbnz w0,.Lfail
    add x20,x20,#1
    cmp x20,#2
    b.lo .Lisa
    mov x20,#0
.Ltrials:
    mov x19,#CODE4
    cbz x20,1f
    mov x19,#CODE6
1:  add x21,x19,#4096
    mov x8,#1
    str x8,[x21,#BD_CMD]
    dsb sy
    sev
#ifdef BAD_REGIME
    add x0,x21,#BD_ERROR
    mov x1,#1
    bl .Lwait
    cbz w0,.Lpass
    b .Lfail
#endif
    add x0,x21,#BD_ACK
    mov x1,#1
    bl .Lwait
    cbnz w0,.Lfail
    mov x24,#2
.Ltrial:
    sub x8,x24,#2
    mov x25,#SHARED
    add x25,x25,x8,lsl #12
    add x26,x25,#BD_RSP_SEQ
    str xzr,[x25,#BD_REQ_SEQ]
    str xzr,[x26]
    str xzr,[x25,#BD_REQ_DATA]
    str xzr,[x25,#BD_RSP_DATA]
    dsb sy
    str x24,[x21,#BD_CMD]
    dsb sy
    sev
#ifdef BAD_PAGE
    cbnz x20,.Lfail
    add x0,x21,#BD_ERROR
    mov x1,#2
    bl .Lwait
    cbz w0,.Lpass
    b .Lfail
1:
#endif
    add x0,x21,#BD_ACK
    mov x1,x24
    bl .Lwait
    cbnz w0,.Lfail
    mov x17,#1
.Lround:
    mov x8,#BD_REQ_XOR
    eor x8,x8,x17
#ifdef BAD_DATA
    cbz x20,1f
    cmp x17,#3
    b.ne 1f
    add x8,x8,#1
1:
#endif
    str x8,[x25,#BD_REQ_DATA]
    add x8,x25,#BD_REQ_SEQ
    stlr x17,[x8]
#ifdef BAD_DATA
    cbz x20,1f
    cmp x17,#3
    b.ne 1f
    add x0,x21,#BD_ERROR
    mov x1,#4
    bl .Lwait
    cbz w0,.Lpass
    b .Lfail
1:
#endif
    mov x0,x26
    mov x1,x17
    bl .Lwait
    cbnz w0,.Lfail
    mov x8,#BD_RSP_XOR
    eor x8,x8,x17
    ldr x9,[x25,#BD_RSP_DATA]
    cmp x8,x9
    b.ne .Lfail
    add x17,x17,#1
    cmp x17,#ROUNDS
    b.ls .Lround
    add x0,x21,#BD_FINISHED
    mov x1,x24
    bl .Lwait
    cbnz w0,.Lfail
    add x24,x24,#1
    cmp x24,#4
    b.ls .Ltrial
    add x20,x20,#1
    cmp x20,#2
    b.lo .Ltrials
.Lpass:
    mov x8,#1
    str x8,[x27]
    b .Lsignal
.Lfail_early:
    mov x27,#REPORT
.Lfail:
    mov x8,#0xf0
    str x8,[x27]
    str x24,[x27,#16]
    str x19,[x27,#24]
.Lsignal:
    dsb sy
    mov x9,#0x09000000
    mov w8,#68
    str w8,[x9]
    mov w8,#33
    str w8,[x9]
1:  wfe
    b 1b

/* Production counters need not be enabled on APs. The QEMU BSP counter is. */
.Lwait:
    mrs x2,CNTPCT_EL0
    mrs x3,CNTFRQ_EL0
    add x3,x2,x3
1:  ldar x4,[x0]
    cmp x4,x1
    b.eq 2f
    mrs x2,CNTPCT_EL0
    cmp x2,x3
    b.lo 1b
    mov w0,#1
    ret
2:  mov w0,#0
    ret
    .p2align 3
.Lparkmark: .quad N976N_A55_ENTRY_PARKED
