/* SPDX-License-Identifier: MIT
 * One private RX page followed by one private Device RW/XN witness page.
 * All paths are stackless. DAIF stays masked; pending IRQ wakes WFI and
 * the AP reads its own physical CPU interface to acknowledge and retire it.
 */
#include "GicDiag.h"
    .text
    .balign 8
    .global N976nGicDiagStart,N976nGicDiagConfig,N976nGicDiagEnd,N976nGicDiagPark
N976nGicDiagStart:
.Lstart:
    mrs x3, CurrentEL
    cmp x3, #4
    b.ne .Lpark
    msr DAIFSet, #15
    mrs x4, SCTLR_EL1
    mov x8, #0x1005
    tst x4, x8
    b.ne .Lpark
    tbnz x4, #25, .Lpark       /* Check EE before the first data load. */
    adr x11, .Lstart
    tst x11, #0xfff
    b.ne .Lpark
    lsr x8, x11, #32
    cbnz x8, .Lpark
    adr x9, .Lconfig
    ldr x8, [x9]
    ldr x14, .Lconfig_magic
    cmp x8, x14
    b.ne .Lpark
    ldr x10, [x9, #8]
    add x11, x11, #4096
    cmp x10, x11
    b.ne .Lpark
    lsr x8, x10, #32
    cbnz x8, .Lpark
    ldr x15, [x9, #16]
    cmp x15, #0x100
    b.eq .Lselector_ok
    cbz x15, .Lpark
    cmp x15, #5
    b.hi .Lpark
.Lselector_ok:
    ldr x12, [x9, #24]
    cbz x12, .Lpark
    ldr x8, [x10, #GD_COMMIT]
    cbnz x8, .Lpark
    /* Only the measured N976N GICv2 MMIO pair. Capture before any write or
     * target filtering, even for zero/multi-bit values and duplicate affinity. */
    mov x16, #0x10100000
    add x16, x16, #0x1000
    add x17, x16, #0x1000
    ldr w19, [x16, #0x800]
    ldr w20, [x17]
    ldr w21, [x17, #4]
    str x19, [x10, #GD_RAW_TARGET]
    str x20, [x10, #GD_RAW_CTLR]
    str x21, [x10, #GD_RAW_PMR]
    and x19, x19, #0xff
    str x19, [x10, #GD_TARGET]
    mov x13, #0
    cbnz x19, .Lnonzero
    orr x13, x13, #GIC_DIAG_ZERO
    b .Lidentity
.Lnonzero:
    sub x8, x19, #1
    tst x8, x19
    b.eq .Lidentity
    orr x13, x13, #GIC_DIAG_MULTI
.Lidentity:
    mrs x1, MPIDR_EL1
    mrs x2, MIDR_EL1
    ubfx x8, x1, #32, #8     /* Aff3 must be zero in every observed pair. */
    cbnz x8, .Lwrong_id
    and x8, x1, #0xffffff
    cmp x15, #0x100
    b.eq .Lm4
    tbz x1, #24, .Lwrong_id
    cmp x8, x15, lsl #8      /* Only the explicit AP1..AP5 cases above. */
    b.ne .Lwrong_id
    ubfx x8, x2, #24, #8
    cmp x8, #0x41
    b.ne .Lwrong_id
    ubfx x8, x2, #4, #12
    cmp x15, #4
    mov x9, #0xd05
    mov x14, #0xd0a
    csel x9, x9, x14, lo
    cmp x8, x9
    b.eq .Lrecord
    b .Lwrong_id
.Lm4:
    tbnz x1, #24, .Lwrong_id
    cmp x8, #0x100
    b.ne .Lwrong_id
    and x8, x2, #0xfffffffffffffff0
    movz x9, #0x0030
    movk x9, #0x531f, lsl #16
    cmp x8, x9
    b.eq .Lrecord
.Lwrong_id:
    orr x13, x13, #GIC_DIAG_IDENTITY
.Lrecord:
    ldr x8, .Lmagic
    str x8, [x10, #GD_MAGIC]
    str x12, [x10, #GD_COOKIE]
    str x15, [x10, #GD_SELECTOR]
    str x2, [x10, #GD_MIDR]
    str x1, [x10, #GD_MPIDR]
    str x3, [x10, #GD_EL]
    str x4, [x10, #GD_SCTLR]
    str x13, [x10, #GD_STATUS]
    mrs x8, CNTFRQ_EL0
    str x8, [x10, #GD_CNTFRQ]
    dsb sy
    ldr x8, .Lcommit
    str x8, [x10, #GD_COMMIT]
    dsb sy
    cbnz x13, .Lpark
    /* Idle with no GIC/timer writes unless BSP has admitted all seven raw
     * samples. SEV after Command publication covers a WFE/load race. */
.Larm_wait:
    ldr x8, [x10, #GD_COMMAND]
    cmp x8, #GIC_DIAG_ARM
    b.eq .Larm
    wfe
    b .Larm_wait
.Larm:
    dsb sy
    mov w22, wzr
    ldr x8, [x10, #GD_BSP_IF]
    cmp x8, #7
    b.ls .Lconfigure
    mov w22, #GIC_DIAG_DETAIL_BSP_IF
    b .Lread_arm             /* Preserve the unmodified interface readings. */
.Lconfigure:
    mov w8, #0xffff0000
    str w8, [x16, #0x180]   /* Disable and clear banked PPIs. */
    str w8, [x16, #0x280]
    mov w8, #0xffffff00
    str w8, [x16, #0xf14]   /* Discard pending SGI5..7 from all senders. */
    mov w8, #GIC_DIAG_SGI_MASK
    str w8, [x16, #0x100]
    mov w8, #0x80808080
    movk w8, #0xc080, lsl #16
    str w8, [x16, #0x404]   /* SGI4..6 = 0x80, fence SGI7 = 0xc0. */
    mov w8, #0xff
    str w8, [x17, #4]
    str wzr, [x17, #8]
    mov w8, #1
    str w8, [x17]
    msr CNTP_CTL_EL0, xzr
    msr CNTV_CTL_EL0, xzr
.Lread_arm:
    dsb sy
    isb
    ldr w8, [x17]
    str x8, [x10, #GD_READY_CTLR]
    ldr w9, [x17, #4]
    str x9, [x10, #GD_READY_PMR]
    ldr w11, [x16, #0x404]
    str x11, [x10, #GD_READY_PRIO1]
    ldr w12, [x16, #0x100]
    str x12, [x10, #GD_READY_EN0]
    mrs x14, CNTP_CTL_EL0
    mrs x15, CNTV_CTL_EL0
    and w14, w14, #1
    and w15, w15, #1
    orr w14, w14, w15, lsl #1
    str x14, [x10, #GD_READY_TIMER]

    /* Each failed predicate owns a bit. Publish the complete set before Ack. */
    mov w15, #0x201         /* Enable=1 and EOImodeNS=0 for EOIR-only retirement. */
    and w8, w8, w15
    cmp w8, #1
    cset w8, ne
    orr w22, w22, w8
    lsr w8, w11, #24        /* Implemented priority of SGI7. */
    cmp w9, w8
    cset w9, ls
    orr w22, w22, w9, lsl #1
    ubfx w9, w11, #8, #8   /* Implemented priority of SGI5. */
    cmp w8, w9
    cset w9, ls
    orr w22, w22, w9, lsl #2
    ubfx w9, w11, #16, #8  /* Implemented priority of SGI6. */
    cmp w8, w9
    cset w9, ls
    orr w22, w22, w9, lsl #3
    and w12, w12, #GIC_DIAG_SGI_MASK
    cmp w12, #GIC_DIAG_SGI_MASK
    cset w12, ne
    orr w22, w22, w12, lsl #4
    orr w22, w22, w14, lsl #5
    str x22, [x10, #GD_SETUP_DETAIL]
    cbz w22, .Lready
    orr x13, x13, #GIC_DIAG_SETUP
    str x13, [x10, #GD_STATUS]
.Lready:
    dsb sy
    mov x8, #GIC_DIAG_ARM
    str x8, [x10, #GD_ACK]
    dsb sy
    cbnz x13, .Lpark
.Lwait:
    dsb sy
    wfi
    ldr w8, [x17, #0xc]
    and w9, w8, #0x3ff
    cmp w9, #1020
    b.hs .Lwait
    str w8, [x17, #0x10]    /* Full IAR, including sending GIC interface. */
    dsb sy
    cmp w9, #GIC_DIAG_FENCE
    b.eq .Lfence
    str x8, [x10, #GD_LAST]
    ldr x11, [x10, #GD_TOTAL]
    add x11, x11, #1
    str x11, [x10, #GD_TOTAL]
    cmp w9, #16
    b.hs .Lother
    add x11, x10, #GD_BY_ID
    str x8, [x11, x9, lsl #3]
    add x11, x10, #GD_COUNT
    ldr x12, [x11, x9, lsl #3]
    add x12, x12, #1
    str x12, [x11, x9, lsl #3]
    cmp w9, #GIC_DIAG_SGI1
    b.eq .Lwait
    cmp w9, #GIC_DIAG_SGI6
    b.eq .Lwait
.Lother:
    ldr x11, [x10, #GD_OTHER]
    add x11, x11, #1
    str x11, [x10, #GD_OTHER]
    b .Lwait
.Lfence:
    dsb sy
    ldr x14, [x10, #GD_COMMAND]
    ldr x11, [x10, #GD_BSP_IF]
    ubfx w12, w8, #10, #3
    cmp x11, x12
    b.ne .Lbad_fence
    ldr x11, [x10, #GD_ACK]
    cmp x14, #1
    b.ne .Lsecond
    cmp x11, #GIC_DIAG_ARM
    b.ne .Lbad_fence
    b .Lseal
.Lsecond:
    cmp x14, #2
    b.ne .Lbad_fence
    cmp x11, #1
    b.ne .Lbad_fence
.Lseal:
    sub x12, x14, #1
    add x11, x10, #GD_FENCE_IAR
    str x8, [x11, x12, lsl #3]
    add x11, x10, #GD_FENCE_COUNT
    ldr x9, [x11, x12, lsl #3]
    cbnz x9, .Lbad_fence
    mov x9, #1
    str x9, [x11, x12, lsl #3]
    mov x9, #GD_ROUND_BYTES
    add x11, x10, #GD_ROUND
    madd x11, x12, x9, x11
    ldr x8, [x10, #GD_TOTAL]
    str x8, [x10, #GD_FROZEN]
    str x8, [x11]
    ldr x8, [x10, #GD_LAST]
    str x8, [x11, #8]
    ldr x8, [x10, #(GD_COUNT + 8 * GIC_DIAG_SGI1)]
    str x8, [x11, #16]
    ldr x8, [x10, #(GD_COUNT + 8 * GIC_DIAG_SGI6)]
    str x8, [x11, #24]
    ldr x8, [x10, #(GD_BY_ID + 8 * GIC_DIAG_SGI1)]
    str x8, [x11, #32]
    ldr x8, [x10, #(GD_BY_ID + 8 * GIC_DIAG_SGI6)]
    str x8, [x11, #40]
    ldr x8, [x10, #GD_OTHER]
    str x8, [x11, #48]
    dsb sy
    str x14, [x10, #GD_ACK]
    dsb sy
    cmp x14, #2
    b.ne .Lwait
    b .Lpark
.Lbad_fence:
    orr x13, x13, #GIC_DIAG_FENCE_ERROR
    str x13, [x10, #GD_STATUS]
    b .Lother
    .global N976nGicDiagPark
N976nGicDiagPark:
.Lpark:
    wfe
    b .Lpark
    .balign 8
.Lmagic: .quad GIC_DIAG_MAGIC
.Lcommit: .quad GIC_DIAG_COMMIT
.Lconfig_magic: .quad GIC_DIAG_CONFIG_MAGIC
N976nGicDiagConfig:
.Lconfig:
    .quad GIC_DIAG_CONFIG_MAGIC, 0, 0, 0
N976nGicDiagEnd:
    .if (N976nGicDiagEnd - N976nGicDiagConfig) != 32
    .error "GIC diagnostic config ABI size"
    .endif
