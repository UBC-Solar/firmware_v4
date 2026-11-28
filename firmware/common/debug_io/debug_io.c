#include <stdio.h>
#include <stdarg.h>
#include "debug_io.h"
#include "stm32f1xx_hal.h"

void DEBUG_IO_Init(uint32_t cpu_hz, uint32_t swo_hz)
{
#ifdef DEBUG
    // Turn on SWO from the firmware, so output starts at every boot (power-on included) with no
    // debugger needed to set it up. A probe only has to listen at the same swo_hz.
    DBGMCU->CR = (DBGMCU->CR & ~DBGMCU_CR_TRACE_MODE) | DBGMCU_CR_TRACE_IOEN; // PB3 = TRACESWO, async
    CoreDebug->DEMCR |= CoreDebug_DEMCR_TRCENA_Msk; // Enable trace blocks (ITM, TPIU)
    TPI->SPPR = 2;                                  // SWO protocol: NRZ (UART)
    TPI->ACPR = (cpu_hz / swo_hz) - 1;              // SWO baud = cpu_hz / (ACPR + 1)
    TPI->FFCR = 0x100;                              // Formatter off: raw ITM packets out SWO
    ITM->LAR = 0xC5ACCE55;                          // Unlock ITM registers
    ITM->TCR = (1UL << ITM_TCR_TraceBusID_Pos) | ITM_TCR_SWOENA_Msk | ITM_TCR_SYNCENA_Msk |
               ITM_TCR_ITMENA_Msk;
    ITM->TPR = 0;   // Stimulus ports usable unprivileged
    ITM->TER = 0x1; // Port 0 on (DEBUG_IO_PRINT)
#else
    (void)cpu_hz;
    (void)swo_hz;
#endif
}

int __io_putchar(int ch)
{
    ITM_SendChar((unsigned char)ch);
    return ch;
}

void DEBUG_IO_print(const char* fmt, ...)
{
    va_list args;
    va_start(args, fmt);
    vprintf(fmt, args);
    va_end(args);
    fflush(stdout);
}