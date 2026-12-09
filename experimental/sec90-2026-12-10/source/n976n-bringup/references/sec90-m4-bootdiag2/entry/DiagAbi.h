/* SPDX-License-Identifier: MIT
 * Diagnostic-private offsets. The original CTRL1 witness lives at 0..175.
 * All scalars in the extension are little-endian 64-bit, naturally aligned.
 */
#ifndef N976N_DIAG_ABI_H
#define N976N_DIAG_ABI_H
#define BD_PREFIX        0x380
#define BD_ARRIVAL       0x480
#define BD_VECTOR        0x800
#define BD_IDS           0x200  /* MIDR, MPIDR, ISAR0, ISAR1, PFR0, MMFR0, MMFR1, CTR, DCZID, PFR1, MMFR2 */
#define BD_IDS_DONE      0x258
#define BD_ARR_MIDR      0x260
#define BD_ARR_MPIDR     0x268
#define BD_ARR_MAIL      0x270
#define BD_ARR_DONE      0x278
#define BD_TTBR          0x280  /* Inputs from BSP before SEV and BD_CMD=1. */
#define BD_TCR           0x288
#define BD_MAIR          0x290
#define BD_CMD           0x298  /* 1 start translation; 2,3,4 = low, lower, upper page */
#define BD_ACK           0x2a0  /* 1 = translation armed; 2..4 = selected page translated and armed */
#define BD_ACT_ROOT      0x2a8
#define BD_ACT_TCR       0x2b0
#define BD_ACT_MAIR      0x2b8
#define BD_ACT_SCTLR     0x2c0
#define BD_PAGE0         0x2c8  /* Three vetted absolute page PAs. Each requires separate command. */
#define BD_PAGE1         0x2d0
#define BD_PAGE2         0x2d8
#define BD_ROUNDS        0x2e0  /* Bounded by BD_ROUND_LIMIT. */
#define BD_FINISHED      0x2e8  /* AP sets to page command after final release. */
#define BD_ERROR         0x2f0  /* 1 bad config/regime, 2 translation, 3 request sequence, 4 request data, 5 wait budget */
#define BD_BAD_ROUND     0x2f8
#define BD_BAD_VALUE     0x300
#define BD_PAR           0x308  /* Effective attributes/SH/PA of current page (S1 translation). */
#define BD_ISA_STATE       0x310 /* 0 idle, 1 armed, 2 loaded, 3 UNDEF, 4 unexpected, 5 value mismatch. */
#define BD_ISA_ESR         0x318
#define BD_ISA_ELR         0x320 /* Exception PC minus private code page base, or tested offset on success. */
#define BD_ISA_VALUE       0x328 /* Valid only after an executed load. */
#define BD_ISA_DONE        0x330 /* Published only after VBAR and DAIF are restored. */
#define BD_ISA_SAVED_VBAR  0x338
#define BD_ISA_RESTORED_VBAR 0x340
#define BD_ISA_SAVED_DAIF  0x348
#define BD_ISA_RESTORED_DAIF 0x350
#define BD_AT_STAGE        0x358 /* 0 not attempted, 1 about to issue AT, 2 raw PAR stored. */
#define BD_REG_STEP        0x360 /* 1 initial SCTLR; 2 TTBR/TCR/MAIR; 3 enabled SCTLR recorded. */
#define BD_SCTLR_BEFORE    0x368
#define BD_EXT_END         0x370
#define BD_ISA_CMD         0x10
#define BD_ISA_MARK        0x4953
#define BD_ISA_SENTINEL    0x76543210
#define BD_ID_MARK       0x4944
#define BD_ARR_MARK      0x4152
#define BD_ROUND_LIMIT   4096
#define BD_REQ_DATA      0
#define BD_REQ_SEQ       0x800
#define BD_RSP_DATA      0x400
#define BD_RSP_SEQ       0xc00
#define BD_REQ_XOR       0x5aa5
#define BD_RSP_XOR       0xa55a
#endif
