/* SPDX-License-Identifier: MIT
 * Private page companion. Stubs occupy the architected vector slots;
 * helpers in the gaps are reached only by explicit branches.
 * No input supplied through the PSCI context is used as a pointer.
 */
#include "DiagAbi.h"
    .text
    .p2align 3
    .global N976nDiagExtraStart
    .global N976nDiagExtraArrival
    .global N976nDiagExtraEnd
    .global N976nDiagVectors
    .global N976nDiagArrival
    .global N976nDiagLdapr
    .global N976nDiagSentinel
N976nDiagExtraStart:
    mrs     x1, CurrentEL
    cmp     x1, #4
    b.ne    .Lprefix_stop
    mrs     x1, SCTLR_EL1
    tbnz    x1, #25, .Lprefix_stop
    mov     x2, #0x1005
    tst     x1, x2
    b.ne    .Lprefix_stop
    adr     x9, .
    and     x9, x9, #-4096
    add     x10, x9, #4096
    ldr     x2, [x10, #168]        /* CTRL1 W_PARKED (ABI v3). */
    cbnz    x2, .Lprefix_stop
    ldr     x2, [x10, #BD_IDS_DONE]
    cbnz    x2, .Lprefix_stop
    mrs     x2, MIDR_EL1
    mrs     x3, MPIDR_EL1
    str     x2, [x10, #BD_IDS]
    str     x3, [x10, #(BD_IDS+8)]
    mrs     x2, ID_AA64ISAR0_EL1
    mrs     x3, ID_AA64ISAR1_EL1
    str     x2, [x10, #(BD_IDS+16)]
    str     x3, [x10, #(BD_IDS+24)]
    mrs     x2, ID_AA64PFR0_EL1
    mrs     x3, ID_AA64MMFR0_EL1
    str     x2, [x10, #(BD_IDS+32)]
    str     x3, [x10, #(BD_IDS+40)]
    mrs     x2, ID_AA64MMFR1_EL1
    mrs     x3, CTR_EL0
    str     x2, [x10, #(BD_IDS+48)]
    str     x3, [x10, #(BD_IDS+56)]
    mrs     x2, DCZID_EL0
    mrs     x3, ID_AA64PFR1_EL1
    str     x2, [x10, #(BD_IDS+64)]
    str     x3, [x10, #(BD_IDS+72)]
    mrs     x2, ID_AA64MMFR2_EL1
    str     x2, [x10, #(BD_IDS+80)]
    mov     x2, #BD_ID_MARK
    dsb     sy
    str     x2, [x10, #BD_IDS_DONE]
    dsb     sy
    br      x9                    /* Entire unchanged CTRL1 entry at page+0. */
.Lprefix_stop:
    wfe
    b       .Lprefix_stop

    .space BD_ARRIVAL-BD_PREFIX-(.-N976nDiagExtraStart), 0
N976nDiagExtraArrival:
N976nDiagArrival:
    adr     x9, .
    and     x9, x9, #-4096
    add     x10, x9, #4096
    mrs     x2, MIDR_EL1
    mrs     x3, MPIDR_EL1
    str     x2, [x10, #BD_ARR_MIDR]
    str     x3, [x10, #BD_ARR_MPIDR]
    str     x0, [x10, #BD_ARR_MAIL]
    mov     x2, #BD_ARR_MARK
    dsb     sy
    str     x2, [x10, #BD_ARR_DONE]
    dsb     sy
.Lwait_translation:
    ldr     x1, [x10, #BD_CMD]
    cbnz    x1, .Ltranslation_cmd
    wfe
    b       .Lwait_translation
.Ltranslation_cmd:
    cmp     x1, #BD_ISA_CMD
    b.ne    .Lcheck_translation
    ldr     x2, [x10, #BD_ISA_STATE]
    cbnz    x2, .Lhold_cmd
    bl      .Lprobe
.Lhold_cmd:
    ldr     x1, [x10, #BD_CMD]
    cmp     x1, #BD_ISA_CMD
    b.ne    .Lcheck_translation
    wfe
    b       .Lhold_cmd
.Lcheck_translation:
    ldr     x2, [x10, #BD_ISA_DONE]
    mov     x3, #BD_ISA_MARK
    cmp     x2, x3
    b.ne    .Lbad_regime
    cmp     x1, #1
    b.ne    .Lbad_regime
    dmb     sy
    /* BSP has pinned and verified the identity code, Device witness and WB
     * working leaves in its active EL1 4K TTBR0 regime before issuing CMD.
     * Keep the AP's native SCTLR controls, enabling M/C/I only.
     */
    ldr     x18, [x10, #BD_TTBR]
    ldr     x19, [x10, #BD_TCR]
    ldr     x20, [x10, #BD_MAIR]
    mrs     x21, SCTLR_EL1
    str     x21, [x10, #BD_SCTLR_BEFORE]
    mov     x2, #1
    dsb     sy
    str     x2, [x10, #BD_REG_STEP]
    cbz     x18, .Lbad_regime
    tbnz    x21, #25, .Lbad_regime
    mov     x22, #0x1005
    tst     x21, x22
    b.ne    .Lbad_regime
    dsb     sy
    msr     MAIR_EL1, x20
    msr     TCR_EL1, x19
    msr     TTBR0_EL1, x18
    isb
    tlbi    vmalle1
    ic      iallu
    dsb     sy
    isb
    mrs     x1, TTBR0_EL1
    mrs     x2, TCR_EL1
    mrs     x3, MAIR_EL1
    str     x1, [x10, #BD_ACT_ROOT]
    str     x2, [x10, #BD_ACT_TCR]
    str     x3, [x10, #BD_ACT_MAIR]
    mov     x4, #2
    dsb     sy
    str     x4, [x10, #BD_REG_STEP]
    cmp     x1, x18
    ccmp    x2, x19, #0, eq
    ccmp    x3, x20, #0, eq
    b.ne    .Lbad_regime
    orr     x21, x21, x22
    msr     SCTLR_EL1, x21
    isb
    mrs     x3, SCTLR_EL1
    str     x3, [x10, #BD_ACT_SCTLR]
    mov     x4, #3
    dsb     sy
    str     x4, [x10, #BD_REG_STEP]
    and     x3, x3, x22
    cmp     x3, x22
    b.ne    .Lbad_regime
    mov     x25, #1
    dsb     sy
    str     x25, [x10, #BD_ACK]
    dsb     sy
.Lwait_trial:
    ldr     x1, [x10, #BD_CMD]
    cmp     x1, x25
    b.ne    .Ltrial
    wfe
    b       .Lwait_trial
.Ltrial:
    add     x25, x25, #1
    cmp     x1, x25
    b.ne    .Lbad_regime
    cmp     x25, #4
    b.hi    .Lend
    dmb     sy
    str     xzr, [x10, #BD_AT_STAGE]
    dsb     sy
    sub     x8, x25, #2
    add     x7, x10, #BD_PAGE0
    ldr     x11, [x7, x8, lsl #3]
    cbz     x11, .Lbad_regime
    tst     x11, #4095
    b.ne    .Lbad_regime
    ldr     x12, [x10, #BD_ROUNDS]
    cbz     x12, .Lbad_regime
    cmp     x12, #BD_ROUND_LIMIT
    b.hi    .Lbad_regime
    /* Check translation and reported attributes before the first data access.
     * The BSP admits only dedicated identity RAM pages. The high probes also
     * require independent platform scope approval from the BSP.
     */
    mov     x4, #1
    str     x4, [x10, #BD_AT_STAGE]
    dsb     sy
    at      s1e1w, x11
    isb
    mrs     x2, PAR_EL1
    str     x2, [x10, #BD_PAR]
    mov     x4, #2
    dsb     sy
    str     x4, [x10, #BD_AT_STAGE]
    dsb     sy
    tbnz    x2, #0, .Lbad_translation
    ubfx    x3, x2, #12, #36
    cmp     x11, x3, lsl #12
    b.ne    .Lbad_translation
    lsr     x3, x2, #56
    cmp     x3, #255
    b.ne    .Lbad_translation
    ubfx    x3, x2, #7, #2
    cmp     x3, #3
    b.ne    .Lbad_translation
    add     x13, x11, #BD_REQ_SEQ
    add     x14, x11, #BD_RSP_SEQ
    mov     x15, #1
    mov     x19, #BD_REQ_XOR
    mov     x20, #BD_RSP_XOR
    dsb     sy
    str     x25, [x10, #BD_ACK]
    dsb     sy
.Lround:
    mov     x16, #0x10000000   /* Counter access at AP EL1 need not be enabled. */
.Lrequest:
    ldar    x17, [x13]
    cmp     x17, x15
    b.eq    .Lread_data
    b.hi    .Lbad_sequence
    subs    x16, x16, #1
    b.ne    .Lrequest
    mov     x2, #5
    b       .Lreport_value
.Lread_data:
    ldr     x17, [x11, #BD_REQ_DATA]
    eor     x18, x15, x19
    cmp     x17, x18
    b.ne    .Lbad_data
    eor     x18, x15, x20
    str     x18, [x11, #BD_RSP_DATA]
    stlr    x15, [x14]
    add     x15, x15, #1
    cmp     x15, x12
    b.ls    .Lround
    dsb     sy
    str     x25, [x10, #BD_FINISHED]
    dsb     sy
    b       .Lwait_trial
.Lbad_sequence:
    mov     x2, #3
    b       .Lreport_value
.Lbad_data:
    mov     x2, #4
.Lreport_value:
    str     x15, [x10, #BD_BAD_ROUND]
    str     x17, [x10, #BD_BAD_VALUE]
    b       .Lreport_error
.Lbad_translation:
    mov     x2, #2
    b       .Lreport_error
.Lbad_regime:
    mov     x2, #1
.Lreport_error:
    dsb     sy
    str     x2, [x10, #BD_ERROR]
    dsb     sy
.Lend:
    wfe
    b       .Lend
/* EL1 translation remains off for this fixed, aligned, read-only RAM
 * operand. Preserve the diagnostic caller's exception state and masks.
 * x9/x10 are the page and its private witness. No stack is required.
 */
    .macro slot n, target
    .space BD_VECTOR-BD_PREFIX+128*\n-(.-N976nDiagExtraStart), 0
    b       \target
    .endm
    .space BD_VECTOR-BD_PREFIX-(.-N976nDiagExtraStart), 0
N976nDiagVectors:
.LN976nDiagVectors:
    slot 0, .Lsync
.Lprobe:
    mrs     x14, DAIF
    msr     DAIFSet, #15
    mrs     x15, VBAR_EL1
    mrs     x16, ELR_EL1
    mrs     x17, SPSR_EL1
    mrs     x18, ESR_EL1
    str     x14, [x10, #BD_ISA_SAVED_DAIF]
    str     x15, [x10, #BD_ISA_SAVED_VBAR]
    adr     x2, .LN976nDiagVectors
    msr     VBAR_EL1, x2
    isb
    mrs     x3, VBAR_EL1
    cmp     x3, x2
    b.ne    .Lbad_vbar
    mov     x2, #1
    str     x2, [x10, #BD_ISA_STATE]
    dsb     sy
    adr     x8, .LN976nDiagSentinel
    b       .LN976nDiagLdapr

    slot 1, .Lfatal
N976nDiagLdapr:
.LN976nDiagLdapr:
    .inst   0xb8bfc108               /* LDAPR W8, [X8] */
    str     x8, [x10, #BD_ISA_VALUE]
    adr     x3, .LN976nDiagLdapr
    sub     x3, x3, x9
    str     x3, [x10, #BD_ISA_ELR]
    mov     w2, #(BD_ISA_SENTINEL & 0xffff)
    movk    w2, #(BD_ISA_SENTINEL >> 16), lsl #16
    cmp     x8, x2
    mov     x2, #2
    mov     x3, #5
    csel    x2, x2, x3, eq
    b       .Lrestore

    slot 2, .Lfatal
.Lsync:
    mrs     x3, ESR_EL1
    mrs     x4, ELR_EL1
    adr     x5, .LN976nDiagLdapr
    cmp     x4, x5
    b.ne    .Lfatal
    lsr     x5, x3, #26             /* EC=0: architected unknown instruction. */
    cbnz    x5, .Lfatal
    ldr     x5, [x10, #BD_ISA_STATE]
    cmp     x5, #1
    b.ne    .Lfatal
    str     x3, [x10, #BD_ISA_ESR]
    sub     x4, x4, x9
    str     x4, [x10, #BD_ISA_ELR]
    adr     x4, .Lrecover
    msr     ELR_EL1, x4
    eret

    slot 3, .Lfatal
.Lrecover:
    mov     x2, #3
.Lrestore:
    msr     VBAR_EL1, x15
    msr     ELR_EL1, x16
    msr     SPSR_EL1, x17
    msr     ESR_EL1, x18
    isb
    mrs     x3, VBAR_EL1
    str     x3, [x10, #BD_ISA_RESTORED_VBAR]
    cmp     x3, x15
    b.ne    .Lbad_vbar
    msr     DAIF, x14
    isb
    mrs     x3, DAIF
    str     x3, [x10, #BD_ISA_RESTORED_DAIF]
    cmp     x3, x14
    b.ne    .Lbad_vbar
    str     x2, [x10, #BD_ISA_STATE]
    dsb     sy
    mov     x2, #BD_ISA_MARK
    str     x2, [x10, #BD_ISA_DONE]
    dsb     sy
    sev
    ret

    slot 4, .Lsync
.Lfatal:
    mrs     x3, ESR_EL1
    str     x3, [x10, #BD_ISA_ESR]
    mrs     x3, ELR_EL1
    sub     x3, x3, x9
    str     x3, [x10, #BD_ISA_ELR]
.Lbad_vbar:
    mov     x3, #4
    dsb     sy
    str     x3, [x10, #BD_ISA_STATE]
    dsb     sy
    sev
    b       .Lend
    .balign 4
N976nDiagSentinel:
.LN976nDiagSentinel:
    .word   BD_ISA_SENTINEL
    slot 5, .Lfatal
    slot 6, .Lfatal
    slot 7, .Lfatal
    slot 8, .Lfatal
    slot 9, .Lfatal
    slot 10, .Lfatal
    slot 11, .Lfatal
    slot 12, .Lfatal
    slot 13, .Lfatal
    slot 14, .Lfatal
    slot 15, .Lfatal
N976nDiagExtraEnd:
