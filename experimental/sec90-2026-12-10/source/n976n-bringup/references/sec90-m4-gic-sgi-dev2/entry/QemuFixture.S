/* SPDX-License-Identifier: MIT
 * Test BSP/EL2 shim only; never embedded in the diagnostic. Stage 2 aliases
 * N976N GICD/GICC IPAs to QEMU virt's real per-CPU GICv2 interfaces. The AP
 * executes the original phone entry bytes and reads synthetic architectural
 * ID registers. All bounded waits have a distinct report step on timeout.
 */
#include "GicDiag.h"
#define CODE_BASE 0x41000000
#define REPORT 0x43000000
    .text
    msr daifset, #15
    mov x20, #REPORT
    mov x21, #0x08000000       /* Native QEMU BSP uses the physical Distributor. */
    mov w8, #1
    str w8, [x21]
    ldr w8, [x21, #0x800]
    and x8, x8, #0xff
    str x8, [x20,#8]
    mov x19, #1
.Lstart_aps:
    mov x0, #3
    movk x0, #0xc400, lsl #16
    mov x1, x19
    adr x2, .Lap_shim
    mov x3, xzr
    smc #0
    cbnz x0, .Lreport
    add x19, x19, #1
    cmp x19, #7
    b.ne .Lstart_aps
    mov x8, #1
    str x8, [x20]
    mov x22, #GD_COMMIT
    ldr x23, .Lcommit
    bl .Lwait_all
    cbz x0, .Lreport
    mov x8, #2
    str x8, [x20]
    mov x19, #1
.Lcheck_all:
    bl .Lwitness
    ldr x8, [x24, #GD_STATUS]
    cbnz x8, .Lreport
    add x19, x19, #1
    cmp x19, #7
    b.ne .Lcheck_all
#ifdef BAD_BSP_IF
    mov x19, #6
    bl .Lwitness
    mov x8, #8
    str x8, [x24, #GD_BSP_IF]
#endif
    /* Preload old SGI5/6/7 for all APs. ARM must discard these before READY. */
    mov w8, #0x7e0000
    add w9, w8, #GIC_DIAG_SGI1
    str w9, [x21,#0xf00]
    add w9, w8, #GIC_DIAG_SGI6
    str w9, [x21,#0xf00]
    add w9, w8, #GIC_DIAG_FENCE
    str w9, [x21,#0xf00]
    dsb sy
    mov x23, #GIC_DIAG_ARM
    bl .Lcommand_all
    sev
    mov x22, #GD_ACK
    bl .Lwait_all
    cbz x0, .Lreport
    mov x8, #3
    str x8, [x20]
    mov x19, #1
.Lcheck_ready:
    bl .Lwitness
    ldr x8, [x24, #GD_STATUS]
    cbnz x8, .Lreport
    add x19, x19, #1
    cmp x19, #7
    b.ne .Lcheck_ready
    mov w8, #SGI1_MASK
    lsl w8, w8, #16
    add w8, w8, #GIC_DIAG_SGI1
    str w8, [x21, #0xf00]
    dsb sy
    mov x23, #1
    bl .Lclose_round
    cbz x0, .Lreport
    mov x8, #4
    str x8, [x20]
#ifndef OMIT_SGI6
    mov w8, #0x400000
    add w8, w8, #GIC_DIAG_SGI6
    str w8, [x21,#0xf00]
    dsb sy
#endif
    mov x23, #2
    bl .Lclose_round
    cbz x0, .Lreport
    mov x8, #5
    str x8, [x20]
.Lreport:
    dsb sy
    mov w8, #68
    mov x9, #0x09000000
    str w8, [x9]
    mov w8, #33
    str w8, [x9]
.Lpark:
    wfe
    b .Lpark
.Lclose_round:
    mov x26, x30
    bl .Lcommand_all
    mov w8, #0x7e0000
    add w8, w8, #GIC_DIAG_FENCE
    str w8, [x21,#0xf00]
    dsb sy
    bl .Lwait_all
    ret x26
.Lcommand_all:
    mov x27, x30
    mov x19, #1
.Lcommand_loop:
    bl .Lwitness
    str x23, [x24, #GD_COMMAND]  /* BSP GIC interface 0 is pre-initialized. */
    add x19, x19, #1
    cmp x19, #7
    b.ne .Lcommand_loop
    dsb sy
    ret x27
.Lwait_all:
    mov x27, x30
    mrs x4, CNTPCT_EL0
    mrs x5, CNTFRQ_EL0
    add x5, x4, x5              /* One virtual second, all six APs. */
    mov x19, #1
.Lwait_one:
    bl .Lwitness
    ldr x8, [x24, x22]
    cmp x8, x23
    b.eq .Lnext
    mrs x8, CNTPCT_EL0
    cmp x8, x5
    b.lo .Lwait_one
    mov x0, #0
    ret x27
.Lnext:
    add x19, x19, #1
    cmp x19, #7
    b.ne .Lwait_one
    dsb sy
    mov x0, #1
    ret x27
.Lwitness:
    sub x24, x19, #1
    mov x25, #CODE_BASE
    add x24, x25, x24, lsl #14
    add x24, x24, #0x1000
    ret

.Lap_shim:
    msr daifset, #15
    mrs x6, MPIDR_EL1
    and x6, x6, #0xff
    sub x7, x6, #1
    mov x8, #CODE_BASE
    add x8, x8, x7, lsl #14
    msr ELR_EL2, x8
    mov x9, #0x81000000
    add x9, x9, x6, lsl #8
    ldr x11, .La55_midr
    cmp x6, #4
    b.lo .Lids
    ldr x11, .La75_midr
    cmp x6, #6
    b.lo .Lids
    mov x9, #0x80000000
    add x9, x9, #0x100
    ldr x11, .Lm4_midr
#ifdef WRONG_ID
    orr x9, x9, #0x1000000
#endif
.Lids:
    msr VPIDR_EL2, x11
    msr VMPIDR_EL2, x9
    mov x1, #3
    msr CNTHCTL_EL2, x1
    mov x1, #0x3c5
    msr SPSR_EL2, x1
    mrs x1, SCTLR_EL1
    mov x2, #0x1005
    bic x1, x1, x2
    bic x1, x1, #0x2000000
#ifdef BIG_ENDIAN
    cmp x6, #6
    b.ne .Llittle
    orr x1, x1, #0x2000000
.Llittle:
#endif
    msr SCTLR_EL1, x1
    mov x1, #0x43800000
    msr VTTBR_EL2, x1
    mov x1, #0x60
    movk x1, #0x8000, lsl #16
    msr VTCR_EL2, x1
    isb
    tlbi vmalls12e1is
    dsb ish
    isb
    mov x1, #0x80000000
    orr x1, x1, #1
    msr HCR_EL2, x1             /* RW + stage-2 VM; do not intercept guest WFI. */
    isb
    eret
    .balign 8
.La55_midr: .quad 0x411fd050
.La75_midr: .quad 0x412fd0a1
.Lm4_midr: .quad 0x531f0030
.Lcommit: .quad GIC_DIAG_COMMIT
