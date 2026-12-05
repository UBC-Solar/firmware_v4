/**
 * @file    diagnostic.h
 * @brief   MDI diagnostic flags.
 */

#ifndef DIAGNOSTIC_H_
#define DIAGNOSTIC_H_

#include <stdbool.h>
#include <stdint.h>

#define MOTOR_OVER_TEMP_SET_C 100
#define MCU_UNDER_VOLTAGE_MV 3000 // ~9% under 3.3 V
// Advisory only: uncalibrated die temp can be off by up to ~30 degC (see mcu_health_driver.h),
// so don't put this bit in fault logic until the board's MCU_TEMP_OFFSET_C is calibrated
#define MCU_OVER_TEMP_SET_C 85

typedef union {
    struct {
        volatile bool mdi_crash_iwdg : 1;
        volatile bool mdi_voltage_over_threshold : 1;
        volatile bool mdi_motor_over_temp : 1;
        volatile bool mdi_rtd_fault : 1;
        volatile bool mdi_rtd_comm_error : 1;
        // MCU bits only update on a good read: while mdi_mcu_adc_read_fail is set they hold
        // their last value (same as mdi_motor_over_temp during an RTD fault)
        volatile bool mdi_mcu_under_voltage : 1;
        volatile bool mdi_mcu_over_temp : 1;
        volatile bool mdi_mcu_adc_read_fail : 1;
        volatile bool mdi_dac_i2c_error : 1;
    } bits;
    volatile uint8_t raw;
} MdiDiagnosticFlags;

/**
 * @brief Resets all diagnostic flags to their default cleared state.
 */
void DiagnosticInit(void);

/**
 * @brief Sets or clears the watchdog crash diagnostic bit.
 * @param has_crash true when an IWDG crash/reset is detected.
 */
void DiagnosticSetIwdgCrash(bool has_crash);

/**
 * @brief Sets or clears the voltage threshold diagnostic bit.
 * @param is_over_threshold true when voltage is above configured threshold.
 */
void DiagnosticSetVoltageOverThreshold(bool is_over_threshold);

/**
 * @brief Sends the time-since-boot diagnostic frame over CAN.
 */
void DiagnosticSendTimeSinceBootup(void);

/**
 * @brief Sends the git commit hash the firmware was built from over CAN.
 */
void DiagnosticSendCommitHash(void);

/**
 * @brief Reads RTD temperature, updates RTD/thermal flags, and transmits motor-temp CAN.
 */
void DiagnosticSendRtdTemp(void);

/**
 * @brief Reads MCU supply voltage and die temperature, updates MCU under-voltage/over-temp
 *        flags, and transmits MCU-health CAN (uint16 mV, int16 degC).
 */
void DiagnosticSendMcuHealth(void);

/**
 * @brief Sends packed diagnostic flag bits over CAN.
 */
void DiagnosticSendFlags(void);

#endif /* DIAGNOSTIC_H_ */
