/**
 * @file    accel_driver.h
 * @brief   Accelerator ADC driver interface for UBC Solar DRD board.
 *
 * Declares accelerator sensor limits, fault flags, and public APIs for
 * throttle reading and ADC fault reporting.
 */

#ifndef __ACCEL_DRIVER_H__
#define __ACCEL_DRIVER_H__

/* INCLUDES */
#include <stdbool.h>
#include <stdint.h>

#define MAX(a, b) ((a) < (b) ? (b) : (a))
#define MIN(a, b) ((a) < (b) ? (a) : (b))

/* ADC CONFIGURATION DEFINES */
#define ADC_LOWEST_VALID 1700       // Any ADC below this will output 0 DAC. Should be a certain margin above the resting ADC to filter noise
#define ADC_HIGHEST_VALID 2550      // Any ADC above this will output MAX DAC. Should be at or above ADC read when pedal is floored    
#define ADC_LOWER_DEADZONE 900      // Any ADC below this is read as a fault. Should be significantly below lowest valid
#define ADC_UPPER_DEADZONE 3000     // Any ADC above this is read as a fault. Should be significantly above highest valid
#define ADC_MAX_DIFFERENCE 99999

/* Throttle range (pedal position mapping) */
#define ADC_NO_THROTTLE_MAX 630
#define ADC_FULL_THROTTLE_MIN 1350
#define MC_DAC_MAX 1023 // 433 for Cascadia - 1023
#define MC_DAC_MIN 0

/* ERROR FLAGS */
typedef enum
{
    ADC_FAULT_NONE = 0x00,
    ADC1_SENSOR_FAULT = 0x01,
    ADC2_SENSOR_FAULT = 0x02,
    ADC_ERROR_DISAGREEMENT = 0x04,
} AdcError;

/* FUNCTION PROTOTYPES */

/**
 * @brief Called once on start up to calibrate ADC2.
 */
void AccelDriverInit(void);

/**
 * @brief Reads and returns the current throttle value from the accelerator.
 * @return Throttle value as a 16-bit unsigned integer.
 */
uint16_t AccelDriverReadThrottle(void);

/**
 * @brief Returns the last ADC error encountered by the accelerator driver.
 * @return The last ADC error.
 */
AdcError AccelDriverGetAdcError(void);

#endif /* __ACCEL_DRIVER_H__ */