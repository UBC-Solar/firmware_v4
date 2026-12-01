#include "reset_driver.h"

// Standard library
#include <stdbool.h>
#include <stdint.h>

// Marks DR1 as a cause the safe stop wrote, so a leftover or random value is never read as one.
// DR1 = RESET_RECORD_MAGIC | cause.
#define RESET_RECORD_MAGIC 0xA500U
#define RESET_RECORD_MAGIC_MASK 0xFF00U

static RESET_Record record; // The record from the last run, read by RESET_Init()

static void EnableBackupAccess(void);

/**
 * @brief Turns on the backup registers' clocks and allows writing to them.
 *
 * Writes are blocked after every reset. Safe to call again: it only sets bits.
 */
static void EnableBackupAccess(void) {
    __HAL_RCC_PWR_CLK_ENABLE();
    __HAL_RCC_BKP_CLK_ENABLE();
    HAL_PWR_EnableBkUpAccess();
}

/**
 * @brief Reads the reset record left by the last run, then clears it for this run.
 *
 * Call first in HVC_Init(): before any I2C call writes a breadcrumb, and before FSM_Init() clears
 * the reset flags.
 * Cause: the one the safe stop saved, if any. Otherwise RESET_CAUSE_WATCHDOG if the watchdog reset
 * the HVC (a hang), otherwise RESET_CAUSE_POWER_ON.
 */
void RESET_Init(void) {
    EnableBackupAccess();

    uint32_t saved_cause = BKP->DR1;
    bool watchdog_reset = ((RCC->CSR & RCC_CSR_IWDGRSTF) != 0U);

    if ((saved_cause & RESET_RECORD_MAGIC_MASK) == RESET_RECORD_MAGIC) {
        record.cause = (RESET_Cause)(saved_cause & 0xFFU);
        record.detail = ((BKP->DR3 & 0xFFFFU) << 16) | (BKP->DR2 & 0xFFFFU);
    } else if (watchdog_reset) {
        record.cause = RESET_CAUSE_WATCHDOG;
        record.detail = 0U;
    } else {
        record.cause = RESET_CAUSE_POWER_ON;
        record.detail = 0U;
    }

    // Breadcrumbs only mean something if the HVC was running when it reset
    if (record.cause != RESET_CAUSE_POWER_ON) {
        record.fsm_state = (uint8_t)(BKP->DR4 & 0xFFU);
        record.i2c_call = (uint16_t)(BKP->DR5 & 0xFFFFU);
    } else {
        record.fsm_state = 0U;
        record.i2c_call = 0U;
    }

    BKP->DR1 = 0U;
    BKP->DR2 = 0U;
    BKP->DR3 = 0U;
    BKP->DR4 = 0U;
    BKP->DR5 = 0U;
}

/**
 * @brief Returns the reset record RESET_Init() read at startup.
 *
 * @return Why the last reset happened, and what the HVC was doing.
 */
RESET_Record RESET_GetRecord(void) {
    return record;
}

/**
 * @brief Saves the FSM state of this pass. Called by FSM_Run() every pass, before the state runs.
 *
 * @param state The current FsmState.
 */
void RESET_SaveFsmState(uint8_t state) {
    BKP->DR4 = state;
}

/**
 * @brief Saves which blocking I2C call is starting. Called by i2c_driver.c before each one.
 *
 * @param dev_addr 8-bit I2C device address.
 * @param mem_addr Register address on the device (0 for calls without one).
 */
void RESET_SaveI2cCall(uint16_t dev_addr, uint16_t mem_addr) {
    BKP->DR5 = ((dev_addr & 0xFFU) << 8) | (mem_addr & 0xFFU);
}

/**
 * @brief Clears the I2C call saved by RESET_SaveI2cCall(). Called by i2c_driver.c after each one.
 */
void RESET_ClearI2cCall(void) {
    BKP->DR5 = 0U;
}

/**
 * @brief Saves why the HVC is stopping. Called by the safe stop (HVC_SafeStop(), hvc_main.c).
 *
 * Turns on backup access itself: the safe stop can run before RESET_Init() (a setup call failing
 * in cube main.c).
 *
 * @param cause  Why the HVC is stopping.
 * @param detail Error_Handler(): its caller's address. CPU faults: SCB->CFSR.
 */
void RESET_SaveCause(RESET_Cause cause, uint32_t detail) {
    EnableBackupAccess();

    BKP->DR2 = detail & 0xFFFFU;
    BKP->DR3 = (detail >> 16) & 0xFFFFU;
    BKP->DR1 = RESET_RECORD_MAGIC | ((uint32_t)cause & 0xFFU); // Last: marks the record complete
}

/**
 * @brief Starts the watchdog, so the HVC resets after a safe stop.
 *
 * After MX_IWDG_Init() the watchdog is already running and this does nothing.
 * Before it (a setup call failing in cube main.c), the watchdog starts with its reset settings
 * (prescaler 4, reload 4095: about 0.4 s).
 * Once started, the watchdog cannot be stopped.
 */
void RESET_StartWatchdog(void) {
    WRITE_REG(IWDG->KR, IWDG_KEY_ENABLE);
}
