/**
 * @file    interrupts.c
 * @brief   Interrupt Service Routines (ISRs) for hardware events
 *
 * This file contains the implementation of all hardware interrupt service routines across
 * all of UBC Solar's boards.
 */

#include "usart.h"
#include "telemetry_driver.h"
#include "main.h"
#include "imu_driver.h"

void HAL_GPIO_EXTI_Callback(uint16_t GPIO_Pin)
{
    switch (GPIO_Pin)
    {
        case I_INTN_Pin:
            ImuInterruptHandler();
            break;

        default:
            break;
    }
}

void HAL_UART_TxCpltCallback(UART_HandleTypeDef *huart)
{
    if (huart->Instance == UART4 || huart->Instance == USART2)
    {
        osSemaphoreRelease(usart1_tx_semaphore);
    }
}

