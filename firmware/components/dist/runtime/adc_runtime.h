/**
 * @file adc_runtime.h
 * @brief eFuse and TEL currents in A, converted from the ADC driver's raw readings.
 *
 * CAN_Messages_SendAll() calls ADC_Runtime_ProcessReadings() each time it sends the currents
 * (every CURRENTS_TX_INTERVAL_MS) and stores ADC_Runtime_GetValues() in g_shared.adc.
 */

#pragma once

/**
 * @brief ADC channels converted to the currents they measure, in A.
 *
 * The first five are the eFuse load currents; tel_A is the TEL rail's current sensor.
 * Kept in A, unrounded, so can_messages.c packs each CAN field from the exact value.
 * Can be slightly negative from sensor offset.
 */
typedef struct {
    float drd_A;        // DRD eFuse load current
    float mdi_A;        // MDI eFuse load current
    float spare_ctrl_A; // SPARE_CTRL eFuse load current
    float spare_mux_A;  // SPARE_MUX eFuse load current
    float spare_A;      // SPARE eFuse load current
    float tel_A;        // TEL rail current (ACS70331)
} ADC_Values;

void ADC_Runtime_ProcessReadings(void);
ADC_Values ADC_Runtime_GetValues(void);
