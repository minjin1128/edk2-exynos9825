/* SPDX-License-Identifier: MIT
 * QEMU-only, never linked into M4Entry.S. Start virt CPU6 through PSCI,
 * present synthetic EL1 identities, and report even when the AP never writes.
 */
    .text
    msr daifset, #15
    mov x19, #0x43000000
    mov x0, #3
    movk x0, #0xc400, lsl #16
    mov x1, #6                  /* QEMU logical target. Phone selector is 0x100. */
    adr x2, .Lap
    ldr x3, .Lcontext
    smc #0
    str x0, [x19]
    mov x20, #0x41000000
    add x20, x20, #4096
    mrs x21, cntpct_el0
    mrs x22, cntfrq_el0
    lsr x22, x22, #3            /* 125 ms bounded observation */
.Lwait:
    add x9, x20, #120
    ldar x10, [x9]
#ifndef TEST_STALE
    cbnz x10, .Lseen
#endif
    mrs x8, cntpct_el0
    sub x8, x8, x21
    cmp x8, x22
    b.lo .Lwait
    b .Lreport
.Lseen:
    mov x11, #0
    add x12, x19, #32
.Lsnapshot:
    ldr x8, [x20, x11]
    str x8, [x12, x11]
    add x11, x11, #8
    cmp x11, #128
    b.ne .Lsnapshot
    b .Lreport
.Lreport:
    dsb sy
    ldr x8, [x20, #120]
    str x8, [x19, #16]
    dsb sy
    adr x0, .Ldone
    mov x1, #0x09000000
.Lprint:
    ldrb w2, [x0], #1
    cbz w2, .Lpark
    str w2, [x1]
    b .Lprint
.Lpark:
    wfe
    b .Lpark

.Lap:
    msr daifset, #15
    mrs x2, CurrentEL
    cmp x2, #8
    b.ne .Lpark
    ldr x2, .Lmidr
    msr VPIDR_EL2, x2
    ldr x2, .Lmpidr
    msr VMPIDR_EL2, x2
    mov x2, #0x80000000
    msr HCR_EL2, x2
    mrs x2, SCTLR_EL1
    mov x3, #0x1005
    bic x2, x2, x3
#ifdef TEST_ICACHE
    orr x2, x2, #0x1000
#endif
    msr SCTLR_EL1, x2
    mov x2, #0x41000000
    msr ELR_EL2, x2
    mov x3, #0x3c5
    msr SPSR_EL2, x3
    mov x3, #0x43000000
    mrs x4, MPIDR_EL1           /* True virtual-core affinity before ERET */
    and x4, x4, #0xff
    str x4, [x3, #8]
    dsb sy
    isb
#ifdef TEST_EL2
    br x2
#else
    eret
#endif
    .balign 8
.Lmidr:    .quad TEST_MIDR
.Lmpidr:   .quad TEST_MPIDR
.Lcontext: .quad 0xdead00000006fac9
.Ldone:    .asciz "DONE\n"
