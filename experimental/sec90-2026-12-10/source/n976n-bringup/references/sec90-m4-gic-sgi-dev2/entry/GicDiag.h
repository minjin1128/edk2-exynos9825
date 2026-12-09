/* SPDX-License-Identifier: MIT
 * BOOT-only ABI. All fields are aligned 64-bit words. The AP owns its
 * witness except Command and BspInterface, which are written only by the BSP.
 * Commit publishes the immutable raw identity and GIC sample. Ack publishes
 * setup or a frozen cumulative round. No OS mailbox or jump address exists.
 */
#ifndef N976N_GIC_DIAG_H
#define N976N_GIC_DIAG_H
#define GIC_DIAG_CONFIG_MAGIC 0x314346474349474e
#define GIC_DIAG_MAGIC        0x315741474349474e
#define GIC_DIAG_COMMIT       0x31544d434349474e
#define GIC_DIAG_ZERO         1
#define GIC_DIAG_MULTI        2
#define GIC_DIAG_IDENTITY     4
#define GIC_DIAG_SETUP        8
#define GIC_DIAG_FENCE_ERROR  16
#define GIC_DIAG_ARM          3
#define GIC_DIAG_SGI1         5
#define GIC_DIAG_SGI6         6
#define GIC_DIAG_FENCE        7
#define GIC_DIAG_SGI_MASK     0xe0
#define GIC_DIAG_DETAIL_CTLR   0x01
#define GIC_DIAG_DETAIL_PMR    0x02
#define GIC_DIAG_DETAIL_PRIO5  0x04
#define GIC_DIAG_DETAIL_PRIO6  0x08
#define GIC_DIAG_DETAIL_ENABLE 0x10
#define GIC_DIAG_DETAIL_CNTP   0x20
#define GIC_DIAG_DETAIL_CNTV   0x40
#define GIC_DIAG_DETAIL_BSP_IF 0x80

#define GD_MAGIC        0
#define GD_COOKIE       8
#define GD_SELECTOR     16
#define GD_MIDR         24
#define GD_MPIDR        32
#define GD_EL           40
#define GD_SCTLR        48
#define GD_RAW_TARGET   56
#define GD_RAW_CTLR     64
#define GD_RAW_PMR      72
#define GD_STATUS       80
#define GD_READY_CTLR   88
#define GD_READY_PMR    96
#define GD_TARGET       104
#define GD_CNTFRQ       112
#define GD_COMMIT       120
#define GD_TOTAL        128
#define GD_LAST         136
#define GD_COUNT        144
#define GD_BY_ID        272
#define GD_OTHER        400
#define GD_COMMAND      408
#define GD_ACK          416
#define GD_FROZEN       424
#define GD_BSP_IF       432
#define GD_FENCE_IAR    440
#define GD_FENCE_COUNT  456
#define GD_ROUND        472
#define GD_ROUND_BYTES  56
#define GD_READY_EN0    584
#define GD_READY_PRIO1  592
#define GD_READY_TIMER  600
#define GD_SETUP_DETAIL 608
#define GD_BYTES        616

#ifndef __ASSEMBLER__
typedef unsigned long long GIC_DIAG_U64;
typedef struct {
  GIC_DIAG_U64 Magic, Witness, Selector, Cookie;
} GIC_DIAG_CONFIG;
typedef struct {
  GIC_DIAG_U64 Total, LastIar, Count1, Count6, Iar1, Iar6, Other;
} GIC_DIAG_ROUND;
typedef struct {
  GIC_DIAG_U64 Magic, Cookie, Selector, Midr, Mpidr, CurrentEl, Sctlr;
  GIC_DIAG_U64 RawTarget, RawCtlr, RawPmr, Status, ReadyCtlr, ReadyPmr;
  GIC_DIAG_U64 Target, Cntfrq, Commit, Total, LastIar;
  GIC_DIAG_U64 Count[16], LastById[16], Other, Command, Ack, FrozenTotal;
  GIC_DIAG_U64 BspInterface, FenceIar[2], FenceCount[2];
  GIC_DIAG_ROUND Round[2];
  GIC_DIAG_U64 ReadyEn0, ReadyPrio1, ReadyTimer, SetupDetail;
} GIC_DIAG_WITNESS;
#define GD_CHECK(Member, Off) _Static_assert(__builtin_offsetof(GIC_DIAG_WITNESS, Member) == Off, "GIC witness " #Member)
GD_CHECK(Magic,GD_MAGIC); GD_CHECK(Cookie,GD_COOKIE); GD_CHECK(Selector,GD_SELECTOR);
GD_CHECK(Midr,GD_MIDR); GD_CHECK(Mpidr,GD_MPIDR); GD_CHECK(CurrentEl,GD_EL);
GD_CHECK(Sctlr,GD_SCTLR); GD_CHECK(RawTarget,GD_RAW_TARGET); GD_CHECK(RawCtlr,GD_RAW_CTLR);
GD_CHECK(RawPmr,GD_RAW_PMR); GD_CHECK(Status,GD_STATUS); GD_CHECK(ReadyCtlr,GD_READY_CTLR);
GD_CHECK(ReadyPmr,GD_READY_PMR); GD_CHECK(Target,GD_TARGET); GD_CHECK(Cntfrq,GD_CNTFRQ);
GD_CHECK(Commit,GD_COMMIT); GD_CHECK(Total,GD_TOTAL); GD_CHECK(LastIar,GD_LAST);
GD_CHECK(Count,GD_COUNT); GD_CHECK(LastById,GD_BY_ID); GD_CHECK(Other,GD_OTHER);
GD_CHECK(Command,GD_COMMAND); GD_CHECK(Ack,GD_ACK); GD_CHECK(FrozenTotal,GD_FROZEN);
GD_CHECK(BspInterface,GD_BSP_IF); GD_CHECK(FenceIar,GD_FENCE_IAR);
GD_CHECK(FenceCount,GD_FENCE_COUNT); GD_CHECK(Round,GD_ROUND);
GD_CHECK(ReadyEn0,GD_READY_EN0); GD_CHECK(ReadyPrio1,GD_READY_PRIO1);
GD_CHECK(ReadyTimer,GD_READY_TIMER); GD_CHECK(SetupDetail,GD_SETUP_DETAIL);
#undef GD_CHECK
_Static_assert(sizeof(GIC_DIAG_CONFIG)==32 && sizeof(GIC_DIAG_ROUND)==GD_ROUND_BYTES &&
               sizeof(GIC_DIAG_WITNESS)==GD_BYTES, "GIC diagnostic ABI sizes");
#endif
#endif
