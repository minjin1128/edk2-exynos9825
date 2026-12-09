/* SPDX-License-Identifier: MIT
 * Derived from SEC88 FIX1 A55Entry.S. Entry x0 is an opaque observation.
 * No firmware calls, shared stack, GIC access or OS jump.
 */
#include "A75Entry.h"

    .text
    .balign 8
    .global N976nA75EntryStart, N976nA75EntryConfig, N976nA75EntryEnd
N976nA75EntryStart:
.Lstart:
    mrs x3, CurrentEL
    cmp x3, #4
    b.eq .Lel1
    cmp x3, #8
    b.ne .Lpark
    mrs x5, DAIF
    msr DAIFSet, #15
    mrs x4, SCTLR_EL2
    b .Lstate
.Lel1:
    mrs x5, DAIF
    msr DAIFSet, #15
    mrs x4, SCTLR_EL1
.Lstate:
    mov x8, #0x1005
    tst x4, x8                  /* M, C, I */
    b.ne .Lpark
    tbnz x4, #25, .Lpark        /* Big-endian data accesses */
    adr x11, .Lstart
    tst x11, #0xfff
    b.ne .Lpark
    adr x9, .Lconfig
    ldr x8, [x9]
    ldr x14, .Lcfg_magic
    cmp x8, x14
    b.ne .Lpark
    ldr x10, [x9, #8]
    add x11, x11, #4096
    cmp x10, x11
    b.ne .Lpark
    lsr x11, x10, #32
    cbnz x11, .Lpark
    ldr x15, [x9, #16]
    cmp x15, #A75_SELECTOR
    b.ne .Lpark
    ldr x12, [x9, #24]
    cbz x12, .Lpark
    ldr x8, [x10, #120]
    cbnz x8, .Lpark             /* Preserve any prior committed attempt. */

    mrs x1, MPIDR_EL1
    mrs x2, MIDR_EL1
    mrs x6, CNTFRQ_EL0
    mov x7, #-1
    cmp x3, #8
    b.ne .Lclassify
    isb
    mrs x7, CNTVCT_EL0          /* No counter read that may trap from EL1. */
.Lclassify:
    mov x13, #A75_STATUS_ID
    ubfx x8, x2, #24, #8
    cmp x8, #0x41
    b.ne .Lcheck_el
    ubfx x8, x2, #4, #12
    cmp x8, #0xd0a
    csel x13, xzr, x13, eq
.Lcheck_el:
    cmp x3, #4
    b.eq .Lrecord
    orr x13, x13, #A75_STATUS_EL
.Lrecord:
    ldr x14, .Lmagic
    str x14, [x10]
    mov x14, #1
    str x14, [x10, #8]
    mov x14, #A75_RECORD_BYTES
    str x14, [x10, #16]
    str x12, [x10, #24]
    str x1, [x10, #32]
    str x2, [x10, #40]
    str x3, [x10, #48]
    str x4, [x10, #56]
    str x5, [x10, #64]
    str x0, [x10, #72]
    str x6, [x10, #80]
    str x7, [x10, #88]
    str x13, [x10, #96]
    str x15, [x10, #104]
    str xzr, [x10, #112]
    dsb sy
    ldr x14, .Lcommit
    str x14, [x10, #120]
    dsb sy
    .global N976nA75EntryPark
N976nA75EntryPark:
.Lpark:
    wfe
    b .Lpark
    .balign 8
.Lmagic:     .quad A75_ENTRY_MAGIC
.Lcommit:    .quad A75_COMMIT
.Lcfg_magic: .quad A75_CONFIG_MAGIC
N976nA75EntryConfig:
.Lconfig:
    .quad A75_CONFIG_MAGIC, 0, 0, 0 /* BSP patches only in its private copy. */
N976nA75EntryEnd:
    .if (N976nA75EntryEnd - N976nA75EntryConfig) != A75_CFG_BYTES
    .error "A75 config size"
    .endif
