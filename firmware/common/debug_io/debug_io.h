#ifndef DEBUG_IO_H
#define DEBUG_IO_H

#include <stdint.h>

/**
 * @brief Turns on SWO output (ITM port 0) from the firmware. Call once, right after the system
 *      clock is configured. Without it, output only appears after a debugger/viewer sets up SWO,
 *      and stops after every power cycle. Does nothing unless DEBUG is defined.
 *
 * @param cpu_hz Core clock in Hz (SystemCoreClock).
 * @param swo_hz SWO bit rate in Hz; the viewer must use the same (e.g. 2000000).
 */
void DEBUG_IO_Init(uint32_t cpu_hz, uint32_t swo_hz);


/**
 * @brief Implementation of debug printf output
 * 
 * Handles the actual formatting and transmission of debug messages.
 * Should not be called directly — use DEBUG_IO_PRINT() macro instead.;
 * Open to implementation change, but currently uses SWD SWO for printing.
 * 
 * @param fmt Format string (printf-style)
 * @param ... Variable arguments matching the format string
 * 
 * @internal
 */
void DEBUG_IO_print(const char* fmt, ...);

 /**
 * @brief Generic Macro for printf style debug logging. Users should call this macro for all
 *      printf style printing they wish to do.
 * 
 *
 * @param fmt Format string (printf-style)
 * @param ... Variable arguments matching the format string
 *
 */
#ifdef DEBUG
    #define DEBUG_IO_PRINT(fmt, ...) DEBUG_IO_print(fmt, ##__VA_ARGS__)
#else
    #define DEBUG_IO_PRINT(fmt, ...) do { } while(0)
#endif



#endif // DEBUG_IO_H