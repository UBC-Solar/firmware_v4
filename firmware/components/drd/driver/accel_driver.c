/**
 * @file    accel_driver.c
 * @brief   Accelerator ADC driver implementation for UBC Solar DRD board.
 *
 * Reads accelerator ADC channels, validates pedal sensor data, and converts
 * valid input into a throttle DAC command.
 */

/* INCLUDES */
#include "accel_driver.h"
#include "diagnostic.h"
#include "adc.h"
#include "stm32f1xx_hal_adc.h"
#include <stdbool.h>

/* DEFINES */
#define ADC_2_ACTIVE 0 // activate if ADC2_IN9 is used (second accelerator)
                       // otherwise, solely ADC2_IN8 will be used
#define ADC_READ_TIMEOUT 10 // ms

/* GLOBAL VARIABLES */
static AdcError g_last_error = ADC_FAULT_NONE;

/* PRIVATE FUNCTION DECLARATIONS */
/**
 * @brief Reads a value from the specified ADC peripheral.
 * @param hadc Pointer to the ADC handle structure.
 * @return The ADC conversion result as a 16-bit unsigned integer.
 */
static uint16_t ReadAdc(ADC_HandleTypeDef* hadc, uint32_t channel);
/**
 * @brief Validates the raw ADC readings from both accelerator channels.
 * @param adc1 First ADC channel value.
 * @param adc2 Second ADC channel value.
 * @return True if readings are valid, false otherwise.
 */
static bool ValidateAdcReadings(uint16_t adc1, uint16_t adc2);
/**
 * @brief Normalizes the ADC readings to a DAC value for throttle output.
 * @param adc1 First ADC channel value.
 * @param adc2 Second ADC channel value.
 * @return Normalized DAC value as a 16-bit unsigned integer.
 */
static uint16_t NormalizeToDac(uint16_t adc1, uint16_t adc2);


/* ADC DRIVER FUNCTIONALITY */
void AccelDriverInit() {
    HAL_ADCEx_Calibration_Start(&hadc2); // 
}

static uint16_t ReadAdc(ADC_HandleTypeDef* hadc, uint32_t channel)
{
    ADC_ChannelConfTypeDef config = {
        .Channel = channel,
        .Rank = ADC_REGULAR_RANK_1,
        .SamplingTime = ADC_SAMPLETIME_239CYCLES_5,
    };

    HAL_ADC_ConfigChannel(hadc, &config);
    HAL_ADC_Start(hadc);
    if (HAL_ADC_PollForConversion(hadc, ADC_READ_TIMEOUT) != HAL_OK)
    {
        // Set the appropriate diagnostic flag for ADC timeout
        DiagnosticSetAccelTimeout(true);
        return 0; // Error occurred
    }
    uint32_t val = HAL_ADC_GetValue(hadc);
    HAL_ADC_Stop(hadc);
    return val;
}

uint16_t AccelDriverReadThrottle(void)
{
    g_last_error = ADC_FAULT_NONE;

    uint16_t adc1 = ReadAdc(&hadc2, ADC_CHANNEL_8); // adc1 reads ADC2_IN8
    DiagnosticSetRawADC1(adc1);

    uint16_t adc2 = 0;

    #if ADC_2_ACTIVE
    adc2 = ReadAdc(&hadc2, ADC_CHANNEL_9);
    DiagnosticSetRawADC2(adc2);
    #endif

    if (!ValidateAdcReadings(adc1, adc2))
    {
        return MC_DAC_MIN; // Invalid sensors = no throttle
    }

    return NormalizeToDac(adc1, adc2);
}

/* VALIDATION AND ERROR HANDLING */
AdcError AccelDriverGetAdcError(void) { return g_last_error; }

static bool ValidateAdcReadings(uint16_t adc1, uint16_t adc2)
{
    g_last_error = ADC_FAULT_NONE;

    // Check sensor 1 is in valid range
    if (adc1 < ADC_LOWER_DEADZONE || adc1 > ADC_UPPER_DEADZONE)
    {
        g_last_error |= ADC1_SENSOR_FAULT;
        DiagnosticSetThrottleADCOutOfRange(true);
        return false;
    }

    #if ADC_2_ACTIVE
    // Check sensor 2 is in valid range
    if (adc2 < ADC_LOWER_DEADZONE || adc2 > ADC_UPPER_DEADZONE)
    {
        g_last_error |= ADC2_SENSOR_FAULT;
        DiagnosticSetThrottleADCOutOfRange(true);
        return false;
    }

    // Check sensors agree
    if (abs(adc1 - adc2) > ADC_MAX_DIFFERENCE)
    {
        g_last_error |= ADC_ERROR_DISAGREEMENT;
        DiagnosticSetThrottleADCMismatch(true);
        return false;
    }
    #endif
    //TODO: This is app in driver dont do that
    DiagnosticSetThrottleADCOutOfRange(false);
    DiagnosticSetThrottleADCMismatch(false);

    return true;
}

/* ADC CONVERSION TO DAC */
static uint16_t ConvertToDac(uint16_t adc)
{
    adc = MIN(MAX(adc, ADC_NO_THROTTLE_MAX),
              ADC_FULL_THROTTLE_MIN); // Keep adc val within throttle range
    return ((adc - ADC_NO_THROTTLE_MAX) * MC_DAC_MAX) /
           (ADC_FULL_THROTTLE_MIN -
            ADC_NO_THROTTLE_MAX); // Find ratio between 0 to 1 and then * 1023
}

static uint16_t NormalizeToDac(uint16_t adc1, uint16_t adc2)
{
    #if !ADC_2_ACTIVE
    (void)adc2; // unused adc value
    #endif

    if (adc1 <= ADC_LOWEST_VALID)
    {
        return MC_DAC_MIN;
    }

    if (adc1 >= ADC_HIGHEST_VALID)
    {
        return MC_DAC_MAX;
    }

    // Linear interpolation from ADC range to DAC range
    uint32_t range = (uint32_t)(ADC_HIGHEST_VALID - ADC_LOWEST_VALID);
    uint32_t value = (uint32_t)(adc1 - ADC_LOWEST_VALID);
    uint32_t scaled = (value * MC_DAC_MAX) / range;

    uint16_t dac_value = (uint16_t)(scaled); // MC_DAC_MAC - scaled for cascadia

    // Clamp to valid range
    if (dac_value > MC_DAC_MAX)
    {
        dac_value = MC_DAC_MAX;
    }

    return dac_value;
}