/**
 * @file reset_record.h
 * @brief Why the last boot ended: a record in RAM that survives a reset (not a power cycle).
 *
 * The startup code does not clear the .noinit section (linker script), so values written there
 * before a reset are still there after it.
 * Error paths call RESET_RECORD_Set() right before they hang (Error_Handler(), HardFault), and
 * the main loop calls RESET_RECORD_Breadcrumb() every pass. When the watchdog then resets the
 * HVC, RESET_RECORD_Init() at the next boot keeps a copy for debug_output.c to print.
 * Works in every build; only the printing needs DEBUG.
 */

#ifndef __RESET_RECORD_H__
#define __RESET_RECORD_H__

#include <stdbool.h>
#include <stdint.h>

/**
 * @brief What ended the last boot. The first cause set in a boot wins: an error path that sets a
 *      specific cause before calling Error_Handler() is not overwritten by its generic one.
 */
typedef enum
{
    RESET_RECORD_NONE = 0,            // Nothing recorded: watchdog was a slow pass, or normal reset
    RESET_RECORD_ERROR_HANDLER,       // Error_Handler() from caller_addr
    RESET_RECORD_CAN_TX_QUEUE_FULL,   // CAN_QueueTxMessage(): TX queue full
    RESET_RECORD_CAN_TX_ADD_FAILED,   // tryTransmitFromQueue(): HAL_CAN_AddTxMessage() failed
    RESET_RECORD_HARDFAULT,           // HardFault_Handler()
} ResetRecordCause;

/**
 * @brief Blocking I2C transfer in progress (driver/i2c_driver.c). Still set after a watchdog reset
 *      means the HVC hung inside that transfer.
 */
typedef enum
{
    RESET_RECORD_I2C_NONE = 0,
    RESET_RECORD_I2C_TRANSMIT,
    RESET_RECORD_I2C_RECEIVE,
    RESET_RECORD_I2C_MEM_WRITE,
    RESET_RECORD_I2C_MEM_READ,
} ResetRecordI2cOp;

/**
 * @brief One boot's record. detail[] depends on cause:
 *      CAN_TX_QUEUE_FULL:  push index, pop index, CAN ESR (error counters, bus-off), CAN TSR
 *      CAN_TX_ADD_FAILED:  HAL status, hcan ErrorCode, CAN ESR, CAN TSR
 *      HARDFAULT:          SCB CFSR, SCB HFSR, SCB BFAR, SCB MMFAR
 */
typedef struct
{
    ResetRecordCause cause;
    uint32_t caller_addr;  // Code address that called Error_Handler() / set the cause (0 if none)
    uint32_t detail[4];
    uint32_t cause_tick;   // HAL_GetTick() when the cause was set
    uint32_t last_tick;    // HAL_GetTick() at the last breadcrumb
    uint8_t last_state;    // FSM state at the last breadcrumb (FsmState)
    uint32_t passes;       // Main-loop passes in that boot

    // Blocking I2C transfer in progress (RESET_RECORD_I2cBegin/End); i2c_op NONE if none
    uint8_t i2c_op;          // ResetRecordI2cOp
    uint8_t i2c_in_isr;      // 1 if started from an interrupt (HAL_GetTick() frozen there)
    uint16_t i2c_dev;        // 8-bit device address
    uint16_t i2c_reg;        // Register (Mem ops), else 0
    uint16_t i2c_size;       // Bytes
    uint32_t i2c_start_tick; // HAL_GetTick() when it started
    uint32_t i2c_caller;     // Code address that called the I2C driver
    uint32_t i2c_transfers;  // Blocking transfers finished this boot
    uint32_t i2c_errors;     // ... of which returned something other than HAL_OK
    uint32_t i2c_last_error; // HAL I2C ErrorCode of the last failed transfer
    uint32_t i2c_last_error_tick;
} ResetRecord;

/**
 * @brief Keeps the last boot's record (if valid) for RESET_RECORD_GetPrevious(), then clears it
 *      for this boot. Call once, first thing in HVC_Init().
 */
void RESET_RECORD_Init(void);

/**
 * @brief Records what is about to end this boot. Keeps the first cause set this boot.
 *
 * Safe from interrupts and with interrupts disabled.
 *
 * @param cause What went wrong.
 * @param caller_addr Code address of the caller (__builtin_return_address(0)), or 0.
 * @param d0 Cause-specific detail, see ResetRecord.
 * @param d1 Cause-specific detail.
 * @param d2 Cause-specific detail.
 * @param d3 Cause-specific detail.
 */
void RESET_RECORD_Set(ResetRecordCause cause, uint32_t caller_addr, uint32_t d0, uint32_t d1,
                      uint32_t d2, uint32_t d3);

/**
 * @brief Records where the main loop is. Call once per pass.
 *
 * @param state Current FSM state.
 */
void RESET_RECORD_Breadcrumb(uint8_t state);

/**
 * @brief Marks a blocking I2C transfer as started. Call right before the HAL call.
 *
 * @param op Which transfer.
 * @param dev_addr 8-bit device address.
 * @param mem_addr Register, or 0.
 * @param size Bytes.
 * @param caller_addr Code address that called the I2C driver (__builtin_return_address(0)).
 */
void RESET_RECORD_I2cBegin(ResetRecordI2cOp op, uint16_t dev_addr, uint16_t mem_addr,
                           uint16_t size, uint32_t caller_addr);

/**
 * @brief Marks the transfer started by RESET_RECORD_I2cBegin() as finished.
 *
 * @param status What the HAL call returned.
 * @param error_code HAL I2C ErrorCode after the call.
 */
void RESET_RECORD_I2cEnd(uint32_t status, uint32_t error_code);

/**
 * @brief The last boot's record.
 *
 * @return Pointer to the record, or NULL if there was none (power-on, or not valid).
 */
const ResetRecord* RESET_RECORD_GetPrevious(void);

#endif // __RESET_RECORD_H__
