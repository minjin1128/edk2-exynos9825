/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef N976N_BUS_ENGINE_H
#define N976N_BUS_ENGINE_H
#include "N976nHsi2c.h"

enum { N976nRetireDone=1, N976nRetireNodev=2 };

/* Only access under the primary WDF interrupt lock. No retained caller buffers.
 * State persists across IRQs; a sleeping PASSIVE caller never services the FIFO. */
typedef struct {
    N976N_HSI_IO Io;
    N976N_HSI_LEASE Lease;
    N976N_HSI_RESULT Report;
    N976N_U64 StartUs, CleanupStartUs, CleanupLastUs;
    int CleanupTimed, RetirePending, GuardTimed;
    N976N_U32 Bytes, ActiveMask, MessageBytes, Finished, Receive, RxMessage, EventRead;
    N976N_U8 Command, Tx[3], Data[480];
} N976N_IRQ_TRANSFER;

void N976nIrqBegin(N976N_IRQ_TRANSFER *T, const N976N_HSI_IO *Io,
    const N976N_HSI_LEASE *Lease, N976N_U8 Command, int Receive,
    const N976N_U8 *Data, N976N_U32 Bytes, int FirstEvent);
int N976nIrqService(N976N_IRQ_TRANSFER *T);
void N976nIrqFinishDeferred(N976N_IRQ_TRANSFER *T);
void N976nIrqAbort(N976N_IRQ_TRANSFER *T, N976N_HSI_STATUS Reason);
#endif
