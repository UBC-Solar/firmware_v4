/**
 * @file hvc_main.h
 * @brief HVC entry points for cube: init, one pass of the main loop, and the safe stop.
 *
 * Everything the HVC does starts from the first two: cube main.c calls HVC_Init() once before its
 * main loop, then HVC_Main() every pass of it.
 * HVC_SafeStop() is where Error_Handler() and the CPU fault handlers end.
 */

#pragma once

// HAL and CubeMX
#include "stm32f1xx_hal.h" // The peripheral handle types (UART_HandleTypeDef, ...)

// Drivers
#include "reset_driver.h" // RESET_Cause

// Called from cube main.c

void HVC_Init(
    UART_HandleTypeDef *uart2,
    ADC_HandleTypeDef *adc1,
    TIM_HandleTypeDef *adc_trigger_tim3,
    TIM_HandleTypeDef *fan_pwm_tim4,
    I2C_HandleTypeDef *shunt_i2c1,
    CAN_HandleTypeDef *can);
void HVC_Main(void);

// Called from Error_Handler() (cube main.c) and the CPU fault handlers (cube stm32f1xx_it.c)
void HVC_SafeStop(RESET_Cause cause, uint32_t detail);
