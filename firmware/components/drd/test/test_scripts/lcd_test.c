/**
 * @file    LcdTest.c
 * @brief   LCD test implementation for UBC Solar DRD board
 *
 * This file contains test functions that set up mock data for each LCD page.
 * These functions are used for testing and debugging LCD functionality.
 *
 * @author  Gregory Bian
 * @date    Mar 12 2026
 */

#include "lcd_test.h"
#include "lcd_handler.h"
#include "lcd_app.h"
#include "cyclic_data_handler.h"
#include <stdbool.h>
#include <stdint.h>
#include <drive_state.h>

static uint32_t g_lcdtest_speed = 0;
static uint8_t g_lcdtest_soc = 0;
static uint8_t g_lcdtest_faultcount = 0;
static uint8_t g_lcdtest_warningcount = 0;
static uint8_t g_lcdtest_temperature = 0;
static int32_t g_lcd_pack_current = -3000000; 


void LcdTestInit(){
    LcdTestDebugPage();
    // LcdTestFaultsPage();
    // LcdTestWarningsPage();
    LcdTestTemperaturePage();
}

void LcdTestDebugPage(void)
{
    /**
     * Sets up test data for DRIVE_PAGE
     * - Speed
     * - SOC
     * - Pack Current: 50A
     * - Pack Voltage: 48V
     */
    CyclicDataSetSpeed(g_lcdtest_speed);
    CyclicDataSetSoc(g_lcdtest_soc);
    CyclicDataSetPackCurrent(g_lcd_pack_current);
    CyclicDataSetPackVoltage(1000); 

    g_lcdtest_speed = (g_lcdtest_speed % 101) + 1;
    g_lcdtest_soc = (g_lcdtest_soc % 101) + 1;
    g_lcd_pack_current += 100000;
    if(g_lcd_pack_current >= 5400000){
        g_lcd_pack_current = -3000000;
    }
}

void LcdTestFaultsPage(void)
{
    /**
     * Sets up test data for FAULTS_PAGE
     * - MST faults
     * - Motor faults 
     * - All faults set to true for visible display
     */

    /* Set all faults to true for visible test display */

    switch(g_lcdtest_faultcount){
        // Input 8 faults with delay
        case 1:
            break;
        case 2:
            LcdHandlerSetMstCommFail(true);
            break;
        case 3:
            LcdHandlerSetMstSelfCheckFail(true);
            break;
        case 4:
            LcdHandlerSetMstCellVoltHigh(true);
            break;
        case 5:
            LcdHandlerSetMstCellVoltLow(true);
            break;
        case 6:
            LcdHandlerSetMstCellTempHigh(true);
            break;
        case 7:
            LcdHandlerSetMstCellTempLow(true);
            break;
        case 8:
            break;
        case 9: // Clear 8 faults
            break;
        case 10:
            break;
        case 11:
            break;
        case 12:
            break;
        case 13:
            break;
        case 14:
            LcdHandlerSetMotorSystemFault(true);
            break;
        case 15:
            LcdHandlerSetMotorOvercurrentFault(true);
            break;
        case 16:
            LcdHandlerSetMotorOvervoltageFault(true);
            break;
        case 17:
            LcdHandlerSetMotorFetThermistorError(true);
            break;
        case 18: // clear 3 faults
            break;
        case 19:
            LcdHandlerSetMotorCommFault(true);
            break;
        case 20:
            LcdHandlerSetMotorThrottleAdcOutOfRange(true);
            break;
        case 21:
            LcdHandlerSetMotorThrottleAdcMismatch(true);
            break;
        case 22: // clear all faults
            LcdHandlerSetMstCommFail(false);
            LcdHandlerSetMstSelfCheckFail(false);
            LcdHandlerSetMstCellVoltHigh(false);
            LcdHandlerSetMstCellVoltLow(false);
            LcdHandlerSetMstCellTempHigh(false);
            LcdHandlerSetMstCellTempLow(false);
            LcdHandlerSetMotorSystemFault(false);
            LcdHandlerSetMotorOvercurrentFault(false);
            LcdHandlerSetMotorOvervoltageFault(false);
            LcdHandlerSetMotorFetThermistorError(false);
            LcdHandlerSetMotorCommFault(false);
            LcdHandlerSetMotorThrottleAdcOutOfRange(false);
            LcdHandlerSetMotorThrottleAdcMismatch(false);
            break;
    }
    g_lcdtest_faultcount = (g_lcdtest_faultcount % 23) + 1;
    
}

void LcdTestWarningsPage(void)
{
    /**
     * Sets up test data for WARNINGS_PAGE
     * - All warnings set with alternating true/false pattern
     */
    
    switch (g_lcdtest_warningcount){
        case 1:
            LcdHandlerSetLowVoltWarning(true);
            break;
        case 2:
            LcdHandlerSetHighVoltWarning(true);
            break;
        case 3:
            LcdHandlerSetLowTempWarning(true);
            break;
        case 4:
            LcdHandlerSetLowVoltWarning(false);
            LcdHandlerSetHighVoltWarning(false);
            LcdHandlerSetLowTempWarning(false);
            break;
        case 5:
            LcdHandlerSetHighTempWarning(true);
            break;
        case 6:
            break;
        case 7:
            break;
        case 8:
            LcdHandlerSetHighTempWarning(false);
            break;            
        case 9:
            break;
        case 10:
            LcdHandlerSetLowVoltWarning(true);
            LcdHandlerSetHighVoltWarning(true);
            LcdHandlerSetLowTempWarning(true);
            LcdHandlerSetHighTempWarning(true);
            break;
        case 11:
            LcdHandlerSetLowVoltWarning(false);
            LcdHandlerSetHighVoltWarning(false);
            LcdHandlerSetLowTempWarning(false);
            LcdHandlerSetHighTempWarning(false);
            break;
    }
}

void LcdTestTemperaturePage(void)
{
    /**
     * Sets up test data for TEMPERATURE_PAGE
     * - 8 temperature sensors with values from 1-100
     * - MPPTA
     * - MPPTB
     * - MPPTC
     * - MPPTD
     * - BATT_MIN
     * - BATT_MAX
     * - MOTOR_CONT
     * - MOTOR_THERM
     */
    CyclicDataSetMpptATemperature(g_lcdtest_temperature);
    CyclicDataSetMpptBTemperature(g_lcdtest_temperature);
    CyclicDataSetMpptCTemperature(g_lcdtest_temperature);
    CyclicDataSetMpptDTemperature(g_lcdtest_temperature);
    CyclicDataSetBatteryMinTemperature(g_lcdtest_temperature);
    CyclicDataSetBatteryMaxTemperature(g_lcdtest_temperature);
    CyclicDataSetMtrContTemperature(g_lcdtest_temperature);
    CyclicDataSetMtrThermTemperature(g_lcdtest_temperature);

    g_lcdtest_temperature = (g_lcdtest_temperature % 101) + 1;
}