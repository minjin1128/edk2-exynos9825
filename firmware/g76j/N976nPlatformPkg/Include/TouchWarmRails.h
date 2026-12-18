/* SPDX-License-Identifier: MIT */
#ifndef N976N_TOUCH_WARM_RAILS_H_
#define N976N_TOUCH_WARM_RAILS_H_

/* S2MPS19 LDO19: 0.7 V + 0x2c * 25 mV = 1.8 V; LDO27:
 * 1.8 V + 0x30 * 25 mV = 3.0 V. Bits 7:6 must both be normal ON.
 * This is a regulator control-byte observation, not a voltage measurement. */
#define N976N_TOUCH_WARM_LDOS 0xF0ECU
#define N976N_TOUCH_WARM_READS 6U

STATIC inline BOOLEAN TouchRailLeaseValid (UINT32 Before, UINT32 Enabled,
  UINT32 Requests, UINT32 Responses)
{
  if (Responses != Requests) return FALSE;
  if (Before == N976N_TOUCH_WARM_LDOS)
    return Enabled == Before && Requests == N976N_TOUCH_WARM_READS;
  return (Before & 0xFFFFC0C0U) == 0 && Enabled == (Before | 0xC0C0U) && Requests == 8;
}

#endif
