/* SPDX-License-Identifier: MIT */
#ifndef N976N_TOUCH_OFFLINE_UART_H_
#define N976N_TOUCH_OFFLINE_UART_H_
#include <N976nUartAdmission.h>

STATIC BOOLEAN
UartSharedRangesAdmitted (CONST N976N_UART_ADMISSION *Uart)
{
  return Uart->Magic == N976N_UART_ADMISSION_MAGIC &&
         Uart->Version == 1 && Uart->Size == sizeof (*Uart) &&
         Uart->Profile == N976N_PLATFORM_PROFILE_PHONE &&
         Uart->Admitted == 1 && Uart->Reason == 0 &&
         Uart->Checks == N976N_UART_ADMISSION_CHECKS &&
         Uart->CmuPeric0 == N976N_UART_CMU_PERIC0 &&
         Uart->CmuPeric0Bytes == N976N_UART_CMU_BYTES &&
         Uart->GpioPeric0 == N976N_UART_GPIO_PERIC0 &&
         Uart->GpioPeric0Bytes == 0x1000 &&
         Uart->CmuTop == N976N_UART_CMU_TOP &&
         Uart->CmuTopBytes == N976N_UART_CMU_BYTES;
}
#endif
