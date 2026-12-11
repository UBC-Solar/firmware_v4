/**
 * @file    tasks.c
 * @brief   FreeRTOS task implementations for DRD board application logic
 *
 * This file contains the implementation of all FreeRTOS tasks for this board component of UBC Solar
 * firmware. Each task represents a concurrent execution thread that runs indefinitely within the
 * real-time operating system.
 */

/* INCLUDES */
#include "tasks.h"
#include "cmsis_os2.h"
#include "lcd_handler.h"
#include "fault_handler.h"
#include "debug_io.h"
#include "cyclic_data_handler.h"
#include "spi.h"
#include "external_lights.h"
#include "diagnostic.h"
#include "car_configs.h"
#include "mcu_health_driver.h"
#include "iwdg_common.h"


/* DRIVE STATE TASK */
void TasksDriveState(void* argument)
{
    (void)argument; // Unused parameter

    uint32_t motor_controller_count = 0;

    for (;;)
    {
        if ((motor_controller_count % 4) == 0) {
            MotorControlQueryData(); // Motor controller transmit
        }

        osDelay(DRIVE_STATE_FSM_DELAY);
        DriveStateFsmHandler();

        motor_controller_count++;
    }
}

/* SOC CALCULATION TASK */
void TasksCalculateSoc(void *argument)
{
    (void)argument; // Unused parameter

    // Wait for first pack voltage message to init SoC
    osEventFlagsWait(
        calculate_soc_flagHandle,
        SOC_CALCULATE_ON,
        osFlagsWaitAny | osFlagsNoClear,
        osWaitForever
    );

    // TODO: Might be unsafe if load instruction was not done before calling this function
    SocInitSoc();
    uint32_t last_soc_tick = HAL_GetTick();

    // Clear flag for next wait
    osEventFlagsClear(calculate_soc_flagHandle, SOC_CALCULATE_ON);

    for (;;)
    {
        // Wait until calculate SOC flag is set
        osEventFlagsWait(
            calculate_soc_flagHandle,
            SOC_CALCULATE_ON,
            osFlagsWaitAny | osFlagsNoClear,
            osWaitForever
        );

        uint32_t now_tick = HAL_GetTick();
        float time_step_s = (float)(now_tick - last_soc_tick) / 1000.0f;
        last_soc_tick = now_tick;
        if (time_step_s > SOC_MAX_TIME_STEP)
        {
            time_step_s = SOC_MAX_TIME_STEP; //clamp time values
        }

        // Stale HVC current values
        if (CyclicDataGetPackCurrent() == NULL)
        {
            SocSetPackCurrent(0.0f);
        }

        SocPredictThenUpdate(time_step_s);
        uint8_t soc = (uint8_t)(SocGetSoc() * 100);
        CyclicDataSetSoc(soc);

        osEventFlagsClear(calculate_soc_flagHandle, SOC_CALCULATE_ON);

        osDelay(CALCULATE_SOC_DELAY);
    }
}

/* EXTERNAL LIGHTS TASK */
void TasksExternalLights(void* argument)
{
    (void)argument; // Unused parameter

    for (;;)
    {
        ExternalLightsStateMachine();
        osDelay(EXTERNAL_LIGHTS_STATE_MACHINE_DELAY_MS);
    }
}

/* LCD UPDATE TASK */
void TasksLcdUpdate(void *argument)
{
    osDelay(LCD_POWER_UP_DELAY_MS);
    LcdHandlerInit(&hspi1, car_config_speed_kph ? LCD_APP_KPH : LCD_APP_MPH);

    for (;;)
    {
        LcdHandlerPageController();
        osDelay(LCD_HANDLER_UPDATE_DELAY);
    }
}

/* DRD HEARTBEAT TASK */
void TasksTimeSinceStartup(void *argument)
{   
    // McuHealthDriverInit();
    for (;;)
    {
        // Transmit DRD heartbeat over CAN
        DiagnosticTimeSinceBootup();
        DiagnosticSendCommitHash();
        // DiagnosticMcuHealth();
        osDelay(TIME_SINCE_STARTUP_TASK_DELAY);
    }
}

/* DIAGNOSTIC TASK */
void TasksDiagnostic(void *argument)
{
    for (;;)
    {
        DiagnosticTransmit(false);
        osDelay(DIAGNOSTIC_TASK_DELAY);
    }
}

// TODO:
/**
Just leaving a comment so its on our minds: in the future it might be worth making a handful of tasks that run at slower frequencies and then place whatever functionality we need within those tasks.
For example, task_100hz, task_1000hz, etc. This means we would save space on the task stacks/context that we are currently spending on a task that only every runs every 100 ms or even 1s.
However, since we have had no issues, it should be fine for now.
*/

/* FAULT LIGHT FLASH TASK */
void TasksFaultLightFlash(void *argument)
{
    for (;;)
    {
        // Implementation for fault light flash task
        FaultHandlerFlashLED();
        osDelay(FAULT_LIGHT_FLASH_DELAY);
    }
}

void TasksIWDG(void *argument)
{
    DiagnosticSetWatchdogReset(IwdgResetHandle());

    for (;;)
    {
        // Refresh the watchdog PPtimer to prevent reset and transmit diagnostics over CAN
        IwdgRefresh(&hiwdg);
        osDelay(IWDG_TASK_DELAY);
    }
}