/* SPDX-License-Identifier: MIT
 * Entry-only physical layout. BSP must reserve both whole adjacent pages,
 * publish code/config RO/X and initialize the witness page as Device RW/XN.
 */
#ifndef N976N_A75_ENTRY_H
#define N976N_A75_ENTRY_H
#define A75_CONFIG_MAGIC 0x314746433537414e
#define A75_ENTRY_MAGIC  0x31544e453537414e
#define A75_COMMIT       0x314b52413537414e
#define A75_SELECTOR     4
#define A75_RECORD_BYTES 128
#define A75_CFG_BYTES    32
#define A75_STATUS_ID    1
#define A75_STATUS_EL    2

#ifndef __ASSEMBLER__
#include <stdint.h>
#include <stddef.h>
typedef struct {
    uint64_t magic, witness_address, selector, attempt_cookie;
} N976N_A75_CONFIG;
typedef struct {
    uint64_t magic, version, bytes, cookie;
    uint64_t mpidr, midr, current_el, sctlr;
    uint64_t daif, entry_x0, cntfrq, cntvct;
    uint64_t status, selector, reserved, commit;
} N976N_A75_RECORD;
_Static_assert(sizeof(N976N_A75_CONFIG) == A75_CFG_BYTES, "config layout");
_Static_assert(sizeof(N976N_A75_RECORD) == A75_RECORD_BYTES, "record layout");
_Static_assert(offsetof(N976N_A75_RECORD, commit) == 120, "commit must be last");
#endif
#endif
