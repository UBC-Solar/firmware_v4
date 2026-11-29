/**
 * @file    interrupts.c
 * @brief   Interrupt Service Routines (ISRs) for hardware events
 *
 * This file contains the implementation of all hardware interrupt service routines across
 * all of UBC Solar's boards.
 */

 /* INCLUDES */
#include "interrupts.h"
#include "drive_state.h"
#include "gpio_driver.h"
#include "tasks.h"

/* GPIO INTERRUPT CALLBACKS */
void HAL_GPIO_EXTI_Callback(uint16_t GPIO_Pin) {
    ToggleLedPin(DEBUG_LED0_PORT, DEBUG_LED0_PIN);

    switch (GPIO_Pin)
    {
    case BRAKE_INPUT_PIN:
        // Wake the Drive state task
        osThreadFlagsSet(TasksDriveStateHandle, DRIVE_STATE_BRAKE_FLAG);
        break;

    case DRIVE_NEXT_PIN:
        DriveStateRequestNextState();
        break;

    case DRIVE_PREV_PIN:
        DriveStateRequestPrevState();
        break;
    }
}
