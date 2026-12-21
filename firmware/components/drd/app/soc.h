/**
 * @file    soc.h
 * @brief   State-of-Charge (SOC) estimation module for UBC Solar DRD board
 *
 * This header declares the public API for the SOC estimation module, which uses an Extended Kalman Filter (EKF)
 * to estimate battery state-of-charge and related parameters based on voltage and current measurements.
 */

#ifndef __SOC_H__
#define __SOC_H__

/* INCLUDES */
#include <stdint.h>

/* DEFINES */
#define SOC_MAX_TIME_STEP (1.0f)            // s, clamps time frames so stale data is not read for a large period

/* FUNCTION DECLARATIONS */
/**
 * @brief Set the latest measured total pack voltage for the SOC estimator.
 * @param voltage_v Measured total pack voltage (V)
 */
void SocSetPackVoltage(float voltage_v);

/**
 * @brief Set the latest measured pack current for the SOC estimator.
 * @param current_a Measured pack current (A). positive = discharging & negative = charging 
 **/
void SocSetPackCurrent(float current_a);

/**
 * @brief Run the SOC prediction and update step with the latest set voltage and current.
 * @param time_step Time step for EKF update (s)
 */
void SocPredictThenUpdate(float time_step);

/**
 * @brief Get the current estimated state-of-charge (SOC).
 * @return SOC value (0.0 to 1.1)
 */
float SocGetSoc(void);

/**
 * @brief Get the last predicted terminal voltage from the EKF.
 * @return Predicted voltage (V)
 */
float SocGetVoltage(void);

/**
 * @brief Get the current estimated capacitor voltage (Uc) from the EKF state.
 * @return Uc value (V)
 */
float SocGetUc(void);

/**
 * @brief Initialize the SOC state from the latest pack voltage.
 */
void SocInitSoc(void);

#endif //__SOC_H__
