/**
 * @file    diagnostic.c
 * @brief   Diagnostic data management for UBC Solar's DRD Module
 *
 * This file is used to declare and send CAN messages for diagnostic and heartbeat data for the DRD Module.
 *
 * @author  Gregory Bian
 * @date    Feb 4 2026
 */


/*	Includes	*/
#include "CAN_comms.h"
#include "can_driver.h"
#include "git_version.h"
#include "diagnostic.h"
#include "lcd_handler.h"
#include "drive_state.h"
#include "gpio_driver.h"
#include "soc.h"
#include "mcu_health_driver.h"

/* Static Variables */
static uint32_t g_time_since_bootup = 0;
DiagnosticDRD g_diagnostics = {0};

/***************** Diagnostic Setters *****************/

void DiagnosticSetRawADC1(uint16_t raw_adc1){
    g_diagnostics.raw_adc1 = raw_adc1;
}

void DiagnosticSetRawADC2(uint16_t raw_adc2){
    g_diagnostics.raw_adc2 = raw_adc2;
}

void DiagnosticSetMechBrakePressed(bool pressed){
    g_diagnostics.flags.mech_brake_pressed = pressed;
}

void DiagnosticSetRegenEnabled(bool enabled){
    g_diagnostics.flags.regen_enabled = enabled;
}

void DiagnosticSetThrottleADCOutOfRange(bool out_of_range){
    g_diagnostics.flags.throttle_ADC_out_of_range = out_of_range;
    LcdHandlerSetMotorThrottleAdcOutOfRange(out_of_range);
}

void DiagnosticSetThrottleADCMismatch(bool mismatch){
    g_diagnostics.flags.throttle_ADC_mismatch = mismatch;
    LcdHandlerSetMotorThrottleAdcMismatch(mismatch);
}  

void DiagnosticSetWatchdogReset(bool reset){
    g_diagnostics.flags.watchdog_reset = reset;
    LcdHandlerSetDrdWatchdogReset(reset);
}

void DiagnosticSetMotorCommFault(bool fault){
    g_diagnostics.flags.motor_comm_fault = fault;
}   

void DiagnosticSetMcuOvertemp(bool fault){
    g_diagnostics.flags.mcu_overtemp_fault = fault;
    LcdHandlerSetDrdMcuOvertemp(fault);
}   

void DiagnosticSetMcuUnderVolt(bool fault){
    g_diagnostics.flags.mcu_undervolt_fault = fault;
    LcdHandlerSetDrdMcuUndervolt(fault);
}   

void DiagnosticSetSpeedTimeout(bool timeout){
    g_diagnostics.cyclic_flags.speed_timeout = timeout;
    LcdHandlerSetDrdSpeedTimeoutWarning(timeout);
}

void DiagnosticSetDriveStateTimeout(bool timeout){
    g_diagnostics.cyclic_flags.drive_state_timeout = timeout;
    LcdHandlerSetDrdDriveStateTimeoutWarning(timeout);
}

void DiagnosticSetSocTimeout(bool timeout){
    g_diagnostics.cyclic_flags.soc_timeout = timeout;
    LcdHandlerSetDrdSocTimeoutWarning(timeout);
}

void DiagnosticSetVoltageTimeout(bool timeout){
    g_diagnostics.cyclic_flags.voltage_timeout = timeout;
    LcdHandlerSetDrdPackVoltageTimeoutWarning(timeout);
}

void DiagnosticSetCurrentTimeout(bool timeout){
    g_diagnostics.cyclic_flags.current_timeout = timeout;
    LcdHandlerSetDrdCurrentTimeoutWarning(timeout);
}

void DiagnosticSetAccelTimeout(bool timeout){
    g_diagnostics.cyclic_flags.accel_timeout = timeout;
    LcdHandlerSetDrdAccelTimeoutWarning(timeout);
}

void DiagnosticTimeSinceBootup()
{
    g_time_since_bootup++;
    CAN_comms_Tx_msg_t time_since_bootup_can_tx = {
        .data[0] = (g_time_since_bootup & 0x000000FFU) >> 0,
        .data[1] = (g_time_since_bootup & 0x0000FF00U) >> 8,
        .data[2] = (g_time_since_bootup & 0x00FF0000U) >> 16,
        .data[3] = (g_time_since_bootup & 0xFF000000U) >> 24,
        .header = time_since_bootup_can_header,
    };
    GpioDriverToggleDebugLed();
    CAN_comms_Add_Tx_message(&time_since_bootup_can_tx);
}

void DiagnosticSendCommitHash()
{
    CAN_comms_Tx_msg_t commit_hash_can_tx = {
        .header = commit_hash_can_header,
    };
    GitVersionPackCan(commit_hash_can_tx.data);
    CAN_comms_Add_Tx_message(&commit_hash_can_tx);
}

void DiagnosticTransmit(bool from_ISR)
{
    CAN_comms_Tx_msg_t msg;
    msg.header = drd_diagnostic_header;

    msg.data[0] = (g_diagnostics.raw_adc1 & 0xFF);
    msg.data[1] = (g_diagnostics.raw_adc1 >> 8);
    msg.data[2] = (g_diagnostics.raw_adc2 & 0xFF);
    msg.data[3] = (g_diagnostics.raw_adc2 >> 8);
    msg.data[4] = g_diagnostics.flags.all_flags;
    msg.data[5] = DriveStateGetDriveState() & 0xFF;
    msg.data[6] = g_diagnostics.cyclic_flags.cyclic_data_all_flags;
    msg.data[7] = (uint8_t)(SocGetSoc() * 100.0f);

    if (from_ISR)
    {
        CAN_comms_Add_Tx_messageISR(&msg);
    }
    else
    {
        CAN_comms_Add_Tx_message(&msg);
    }
}

void DiagnosticInit(void) {
    McuHealthDriverInit();
}

void DiagnosticMcuHealth(void) {
    uint16_t vdd_mv = DRD_Read_Vdd();
    int16_t  temp_c = DRD_Read_Temp();

    DiagnosticSetMcuOvertemp(temp_c > MAX_TEMP_C);
    DiagnosticSetMcuUnderVolt(vdd_mv < MIN_VOLT_MV);

    CAN_comms_Tx_msg_t msg = {
        .header  = drd_mcu_health_header,
        .data[0] = (uint8_t)(vdd_mv & 0xFFU),
        .data[1] = (uint8_t)((vdd_mv >> 8) & 0xFFU),
        .data[2] = (uint8_t)((uint16_t)temp_c & 0xFFU),
        .data[3] = (uint8_t)(((uint16_t)temp_c >> 8) & 0xFFU),
        .data[4] = CAN_comms_get_tec(),
        .data[5] = CAN_comms_get_rec()
    };
    CAN_comms_Add_Tx_message(&msg);
}