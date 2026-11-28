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

// Max polls of the ITM FIFO per character: about 20 us at 72 MHz (2 SWO characters at 2 MHz).
#define DEBUG_IO_ITM_MAX_POLLS 300U

/**
 * @brief Sends one character on ITM port 0 without ever blocking the caller.
 *
 * Replaces CMSIS ITM_SendChar(), which waits forever for FIFO space: if the SWO output stops
 * draining (e.g. a J-Link disconnect leaves ITM on but trace off), that wait would stall the main
 * loop until the watchdog fires. Here the wait is bounded; on timeout the character is dropped and
 * later characters are dropped at once (no wait) until the FIFO has space again, so a dead SWO
 * link costs a few lost debug characters, never control-loop time.
 */
int __io_putchar(int ch)
{
    static int stalled = 0;

    if (((ITM->TCR & ITM_TCR_ITMENA_Msk) == 0U) || ((ITM->TER & 1UL) == 0U))
    {
        return ch; // ITM or port 0 off: nothing is listening, drop
    }

    uint32_t polls = stalled ? 1U : DEBUG_IO_ITM_MAX_POLLS;
    while (polls-- > 0U)
    {
        if (ITM->PORT[0U].u32 != 0UL) // FIFO has space
        {
            ITM->PORT[0U].u8 = (uint8_t)ch;
            stalled = 0;
            return ch;
        }
    }

    stalled = 1; // Timed out: drop this and skip the wait until the FIFO drains again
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