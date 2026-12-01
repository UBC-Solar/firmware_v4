/**
 * @file reset_driver.h
 * @brief Reset record: why the HVC last reset, and what it was doing, kept in the STM32's backup
 *        registers.
 *
 * The backup registers keep their values through a reset (watchdog, CPU fault, reset pin), and are
 * lost only when the board loses power.
 * While the HVC runs, it keeps breadcrumbs there: the FSM state of each pass
 * (RESET_SaveFsmState(), from FSM_Run()) and the blocking I2C call in progress
 * (RESET_SaveI2cCall(), from i2c_driver.c). The safe stop (HVC_SafeStop(), hvc_main.c) adds the
 * cause (RESET_SaveCause()).
 * RESET_Init() reads the record once at startup, then clears it for this run.
 *
 * Backup registers used: DR1 cause (with RESET_RECORD_MAGIC), DR2-DR3 detail, DR4 FSM state,
 * DR5 I2C call.
 */

#pragma once

// Standard library
#include <stdint.h>

// HAL and CubeMX
#include "stm32f1xx_hal.h"

/**
 * @brief Why the HVC last reset.
 *
 * Sent in RESET_CAUSE_ID (can_messages.c): changing the order changes the CAN values.
 */
typedef enum {
    RESET_CAUSE_POWER_ON = 0,  // Power-up, or a reset with no record (Ex. the reset pin)
    RESET_CAUSE_WATCHDOG,      // A pass took longer than the watchdog timeout (a hang)
    RESET_CAUSE_ERROR_HANDLER, // Error_Handler(): a setup call failed
    RESET_CAUSE_HARD_FAULT,    // CPU fault handlers, cube stm32f1xx_it.c
    RESET_CAUSE_MEM_MANAGE,
    RESET_CAUSE_BUS_FAULT,
    RESET_CAUSE_USAGE_FAULT,
    RESET_CAUSE_NMI,
} RESET_Cause;

/**
 * @brief The reset record as RESET_Init() found it: why the last reset happened, and what the HVC
 *        was doing.
 *
 * fsm_state and i2c_call are 0 after RESET_CAUSE_POWER_ON (nothing was running).
 */
typedef struct {
    RESET_Cause cause;
    // RESET_CAUSE_ERROR_HANDLER: address Error_Handler() was called from (look it up in the .map
    // or with addr2line). CPU faults: SCB->CFSR, the fault status register. Otherwise 0.
    uint32_t detail;
    uint8_t  fsm_state; // FsmState of the pass that was running
    // Blocking I2C call in progress: device address (8-bit) << 8 | register; 0 = none
    uint16_t i2c_call;
} RESET_Record;

void RESET_Init(void);
RESET_Record RESET_GetRecord(void);

// Breadcrumbs, written while the HVC runs
void RESET_SaveFsmState(uint8_t state);
void RESET_SaveI2cCall(uint16_t dev_addr, uint16_t mem_addr);
void RESET_ClearI2cCall(void);

// Used by the safe stop
void RESET_SaveCause(RESET_Cause cause, uint32_t detail);
void RESET_StartWatchdog(void);
