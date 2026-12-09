/* SPDX-License-Identifier: MIT
 * Entry-only physical layout. BSP must reserve both whole adjacent pages,
 * publish code/config RO/X and initialize the witness page as Device RW/XN.
 */
#ifndef N976N_M4_ENTRY_H
#define N976N_M4_ENTRY_H
#define M4_CONFIG_MAGIC 0x3130474643344d4e
#define M4_ENTRY_MAGIC  0x3130544e45344d4e
#define M4_COMMIT       0x3130444e45344d4e
#define M4_SELECTOR     0x100
#define M4_MIDR_MODEL   0x531f0030
#define M4_RECORD_BYTES 128
#define M4_CFG_BYTES    32
#define M4_STATUS_ID    1
#define M4_STATUS_EL    2

#ifndef __ASSEMBLER__
#include <stdint.h>
#include <stddef.h>
typedef struct {
    uint64_t magic, witness_address, selector, attempt_cookie;
} N976N_M4_CONFIG;
typedef struct {
    uint64_t magic, version, bytes, cookie;
    uint64_t mpidr, midr, current_el, sctlr;
    uint64_t daif, entry_x0, cntfrq, cntvct;
    uint64_t status, selector, reserved, commit;
} N976N_M4_RECORD;
_Static_assert(sizeof(N976N_M4_CONFIG) == M4_CFG_BYTES, "config layout");
_Static_assert(sizeof(N976N_M4_RECORD) == M4_RECORD_BYTES, "record layout");
_Static_assert(offsetof(N976N_M4_RECORD, commit) == 120, "commit must be last");
#endif
#endif
