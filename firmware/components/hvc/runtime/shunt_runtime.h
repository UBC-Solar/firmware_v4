#pragma once

#include <stdint.h>
#include <stdbool.h>

// SHUNT_MONITOR, SHUNT_ADCRANGE, SHUNT_RESISTANCE_NOHMS, and the fault limits
#include "hvc_defs.h"

// --- Shunt monitor chip selection ---
// Chosen in hvc_defs.h.
// The INA237 and INA228 share a register map; only the VSHUNT register (0x04) differs: INA228 is
// 24-bit (20-bit data), INA237 is 16-bit.

#if !defined(SHUNT_MONITOR) ||                                                                     \
    (SHUNT_MONITOR != SHUNT_MONITOR_INA228 && SHUNT_MONITOR != SHUNT_MONITOR_INA237)
#error "SHUNT_MONITOR must be SHUNT_MONITOR_INA228 or SHUNT_MONITOR_INA237"
#endif // SHUNT_MONITOR validity check

// --- I2C address ---
// Picked by SHUNT_LOCATION (hvc_defs.h): the chip's A1/A0 pins set its 7-bit address.
//   SHUNT_LOCATION_HVC (HVC shunt):           A1=GND, A0=GND is 0b1000000 = 0x40.
//   SHUNT_LOCATION_SHUNT_BOARD (Shunt Board): A1=VS,  A0=VS  is 0b1000101 = 0x45.
// HAL expects the 8-bit form (7-bit << 1).

#if !defined(SHUNT_LOCATION) ||                                                                    \
    (SHUNT_LOCATION != SHUNT_LOCATION_HVC && SHUNT_LOCATION != SHUNT_LOCATION_SHUNT_BOARD)
#error "SHUNT_LOCATION must be SHUNT_LOCATION_HVC or SHUNT_LOCATION_SHUNT_BOARD"
#endif // SHUNT_LOCATION validity check

#if SHUNT_LOCATION == SHUNT_LOCATION_HVC
#define SHUNT_I2C_ADDRESS (0x40 << 1)
#else // (SHUNT_LOCATION == SHUNT_LOCATION_SHUNT_BOARD)
#define SHUNT_I2C_ADDRESS (0x45 << 1)
#endif // SHUNT_LOCATION

// --- Register addresses ---
// Table 7-3.

#define SHUNT_REG_CONFIG       0x00  // Configuration (16-bit)
#define SHUNT_REG_ADC_CONFIG   0x01  // ADC Configuration (16-bit)
#define SHUNT_REG_SHUNT_CAL    0x02  // Shunt Calibration (16-bit)
#define SHUNT_REG_SHUNT_VOLTAGE 0x04  // Shunt Voltage Measurement (INA228: 24-bit, INA237: 16-bit)
#define SHUNT_REG_VBUS         0x05  // Bus Voltage Measurement (24-bit)
#define SHUNT_REG_DIETEMP      0x06  // Temperature Measurement (16-bit)
#define SHUNT_REG_DIAG_ALRT    0x0B  // Diagnostic Flags and Alert (16-bit)
#define SHUNT_REG_SOVL         0x0C  // Shunt Overvoltage Threshold  (overcurrent)
#define SHUNT_REG_SUVL         0x0D  // Shunt Undervoltage Threshold (reverse current)
#define SHUNT_REG_BOVL         0x0E  // Bus Overvoltage Threshold
#define SHUNT_REG_BUVL         0x0F  // Bus Undervoltage Threshold

#if SHUNT_MONITOR == SHUNT_MONITOR_INA228
// VSHUNT is 24-bit; bits 23:4 hold the 20-bit measurement
#define SHUNT_VSHUNT_READ_BYTES  3
#if SHUNT_ADCRANGE == 1
// Shunt voltage LSB expressed as a fraction: 625/8 nV = 78.125 nV
#define SHUNT_VSHUNT_LSB_NV_NUM  625 // Numerator
#define SHUNT_VSHUNT_LSB_NV_DEN  8 // Denominator
#else // (SHUNT_ADCRANGE == 0)
// Shunt voltage LSB: 3125/10 nV = 312.5 nV
#define SHUNT_VSHUNT_LSB_NV_NUM  3125 // Numerator
#define SHUNT_VSHUNT_LSB_NV_DEN  10 // Denominator
#endif // SHUNT_ADCRANGE
#elif SHUNT_MONITOR == SHUNT_MONITOR_INA237
// VSHUNT is 16-bit; all bits hold the measurement
#define SHUNT_VSHUNT_READ_BYTES  2
#if SHUNT_ADCRANGE == 1
// Shunt voltage LSB: 1250 nV = 1.25 µV
#define SHUNT_VSHUNT_LSB_NV_NUM  1250 // Numerator
#define SHUNT_VSHUNT_LSB_NV_DEN  1 // Denominator
#else // (SHUNT_ADCRANGE == 0)
// Shunt voltage LSB: 5000 nV = 5 µV
#define SHUNT_VSHUNT_LSB_NV_NUM  5000 // Numerator
#define SHUNT_VSHUNT_LSB_NV_DEN  1 // Denominator
#endif // SHUNT_ADCRANGE
#endif // SHUNT_MONITOR

// Fault thresholds for SOVL/SUVL threshold register LSB
// ADCRANGE=1: 1250 nV/LSB
// ADCRANGE=0: 5000 nV/LSB
#if SHUNT_ADCRANGE == 1
#define SHUNT_FAULT_LSB_NV     1250
#else // (SHUNT_ADCRANGE == 0)
#define SHUNT_FAULT_LSB_NV     5000
#endif // SHUNT_ADCRANGE

/**
 * @brief Initialise the shunt monitor — call once at startup after I2C is ready.
 *        Writes CONFIG, ADC_CONFIG, DIAG_ALRT, SOVL, and SUVL using blocking I2C.
 */
void SHUNT_Init(void);

/**
 * @brief Trigger a read of the VSHUNT register.
 *        SHUNT_ProcessShuntVoltage() is called from the I2C RxCplt callback, only if the read
 *        succeeds: a failed read leaves the last values as they were, and sets no new_read.
 */
void SHUNT_ReadShuntVoltage(void);

/**
 * @brief Convert the raw VSHUNT bytes into engineering units.
 *        Called from HAL_I2C_MemRxCpltCallback — do not call directly.
 */
void SHUNT_ProcessShuntVoltage(void);

/**
 * @brief Return the most recently measured shunt voltage.
 * @return Shunt voltage in nanovolts. Negative values indicate reverse current.
 */
int32_t SHUNT_GetShuntVoltage_nV(void);

/**
 * @brief Return the most recently calculated shunt current.
 * @return Current in milliamps. Negative values indicate reverse current.
 */
int32_t SHUNT_GetShuntCurrent_mA(void);

/**
 * @brief The shunt monitor's latest reading, in the units it measures.
 */
typedef struct {
    int32_t voltage_nv; // Voltage across the shunt (nV); negative = reverse current
    int32_t current_ma; // Pack current (mA); negative = reverse current (into the pack)
    bool new_read;      // A good read since the last SHUNT_GetValues() (so, this pass)
} SHUNT_Values;

/**
 * @brief Read the shunt monitor when a read is due — call once per pass, from the main loop.
 *        A read is due every SHUNT_READ_INTERVAL_MS.
 *        Uses blocking I2C (about 0.5 ms per read); on other passes it does nothing.
 */
void SHUNT_ProcessReadings(void);

/**
 * @brief Get the latest shunt values.
 * @return The values from the last read, in engineering units.
 */
SHUNT_Values SHUNT_GetValues(void);
