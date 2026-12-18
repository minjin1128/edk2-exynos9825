/* SPDX-License-Identifier: MIT */
#ifndef N976N_TOUCH_OFFLINE_H_
#define N976N_TOUCH_OFFLINE_H_
#include <Base.h>

/* A frozen receipt for this boot only. Grants no hardware access. */
#define N976N_TOUCH_OFFLINE_GUID \
  { 0x1edf4e26, 0x738b, 0x418f, {0x89, 0xe6, 0x62, 0x23, 0x5a, 0xf0, 0x66, 0x31} }
#define N976N_TOUCH_OFFLINE_MAGIC 0x314D5754U
#define N976N_TOUCH_OFFLINE_RAILS 1U
#define N976N_TOUCH_OFFLINE_PANEL 2U

typedef struct {
  UINT32 Magic;
  UINT32 Bytes;
  UINT32 Reason;
  UINT32 LdoBefore;
} N976N_TOUCH_OFFLINE;
STATIC_ASSERT (sizeof (N976N_TOUCH_OFFLINE) == 16, "Touch offline receipt");
#endif
