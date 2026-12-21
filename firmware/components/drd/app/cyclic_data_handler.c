/**
 * @file    cyclic_data_handler.c
 * @brief   Cyclic Data Handler for the DRD Module
 *
 * This file declares cyclic data for revlevant data relating to the DRD. It defines getter and 
 * setter functions for each datatype for easy handling and processing. 
 *
 * @author  Gregory Bian
 * @date    Feb 4 2026
 */

#include "cyclic_data_handler.h"
#include "cyclic_data.h"
#include <stdint.h>
#include <stdbool.h>
#include "diagnostic.h"
// #include "drive_state.h"

/*--------------------------------------------------------------------------
  CYCLIC DATA DEFINITIONS
--------------------------------------------------------------------------*/
       
/* CYCLIC DATA DRIVE DATA DEFINITIONS */
CYCLIC_DATA(uint32_t, cyclic_speed, MAX_CYCLE_TIME);            // Vehicle speed (km/h)
CYCLIC_DATA(int32_t, cyclic_pack_current, MAX_CYCLE_TIME);      // Battery pack current (mA)
CYCLIC_DATA(uint32_t, cyclic_pack_voltage, MAX_CYCLE_TIME);     // Battery pack voltage (mV)
CYCLIC_DATA(uint8_t, cyclic_drive_state, MAX_CYCLE_TIME);       // Drive state (ie. PARK, FORWARD)
CYCLIC_DATA(uint8_t, cyclic_soc, MAX_CYCLE_TIME);               // State of Charge (SOC %)

/* CYCLIC DATA TEMPERATURE DATA DEFINITIONS */
CYCLIC_DATA(uint8_t, cyclic_mppta_temperature, MAX_CYCLE_TIME); // MPPTA Temperature (°C)
CYCLIC_DATA(uint8_t, cyclic_mpptb_temperature, MAX_CYCLE_TIME); // MPPTB Temperature (°C)
CYCLIC_DATA(uint8_t, cyclic_mpptc_temperature, MAX_CYCLE_TIME); // MPPTC Temperature (°C)
CYCLIC_DATA(uint8_t, cyclic_mpptd_temperature, MAX_CYCLE_TIME); // MPPTD Temperature (°C)
CYCLIC_DATA(uint8_t, cyclic_batt_min_temperature, MAX_CYCLE_TIME);  // Battery Minimum Temp (°C)
CYCLIC_DATA(uint8_t, cyclic_batt_max_temperature, MAX_CYCLE_TIME);  // Battery Maximum Temp(°C)
CYCLIC_DATA(uint8_t, cyclic_mtr_cont_temperature, MAX_CYCLE_TIME);  // Motor Controller Temp (°C)
CYCLIC_DATA(uint8_t, cyclic_mtr_therm_temperature, MAX_CYCLE_TIME); // Motor Thermistor Temp (°C)

/*--------------------------------------------------------------------------
  CYCLIC DATA SETTERS
--------------------------------------------------------------------------*/

/* CYCLIC DATA DRIVE DATA SETTERS */
void CyclicDataSetSpeed(uint32_t speed) { CYCLIC_DATA_SET(cyclic_speed, speed); }
void CyclicDataSetPackCurrent(int32_t current_ma) { CYCLIC_DATA_SET(cyclic_pack_current, current_ma); }
void CyclicDataSetPackVoltage(uint32_t voltage_mv) { CYCLIC_DATA_SET(cyclic_pack_voltage, voltage_mv); }
void CyclicDataSetDriveState(uint8_t state) { CYCLIC_DATA_SET(cyclic_drive_state, state); }
void CyclicDataSetSoc(uint8_t soc) { CYCLIC_DATA_SET(cyclic_soc, soc); }

/* CYCLIC DATA TEMPERATURE DATA SETTERS */
void CyclicDataSetMpptATemperature(uint8_t temperature) { CYCLIC_DATA_SET(cyclic_mppta_temperature, temperature); }
void CyclicDataSetMpptBTemperature(uint8_t temperature) { CYCLIC_DATA_SET(cyclic_mpptb_temperature, temperature); }
void CyclicDataSetMpptCTemperature(uint8_t temperature) { CYCLIC_DATA_SET(cyclic_mpptc_temperature, temperature); }
void CyclicDataSetMpptDTemperature(uint8_t temperature) { CYCLIC_DATA_SET(cyclic_mpptd_temperature, temperature); }
void CyclicDataSetBatteryMinTemperature(uint8_t temperature) { CYCLIC_DATA_SET(cyclic_batt_min_temperature, temperature); }
void CyclicDataSetBatteryMaxTemperature(uint8_t temperature) { CYCLIC_DATA_SET(cyclic_batt_max_temperature, temperature); }
void CyclicDataSetMtrContTemperature(uint8_t temperature) { CYCLIC_DATA_SET(cyclic_mtr_cont_temperature, temperature); }
void CyclicDataSetMtrThermTemperature(uint8_t temperature) { CYCLIC_DATA_SET(cyclic_mtr_therm_temperature, temperature); }

/*--------------------------------------------------------------------------
  CYCLIC DATA GETTERS
--------------------------------------------------------------------------*/

/* CYCLIC DATA DRIVE DATA GETTERS */
uint32_t* CyclicDataGetSpeed(void) { 
    DiagnosticSetSpeedTimeout(CYCLIC_DATA_GET(cyclic_speed) == NULL ? true : false);
    return CYCLIC_DATA_GET(cyclic_speed); 
} 
int32_t* CyclicDataGetPackCurrent(void) { 
    DiagnosticSetCurrentTimeout(CYCLIC_DATA_GET(cyclic_pack_current) == NULL ? true : false);
    return CYCLIC_DATA_GET(cyclic_pack_current); 
}
uint32_t* CyclicDataGetPackVoltage(void) { 
    DiagnosticSetVoltageTimeout(CYCLIC_DATA_GET(cyclic_pack_voltage) == NULL ? true : false);
    return CYCLIC_DATA_GET(cyclic_pack_voltage); 
}
uint8_t* CyclicDataGetDriveState(void)
{
    if (CyclicDataGetSpeed() == NULL)
    {
        DiagnosticSetDriveStateTimeout(true);
        return NULL; // Stale data for drive state
    }
    else
    {
        DiagnosticSetDriveStateTimeout(CYCLIC_DATA_GET(cyclic_drive_state) == NULL ? true : false);
        return CYCLIC_DATA_GET(cyclic_drive_state);
    }
}
uint8_t* CyclicDataGetSoc(void)
{
    if ((CyclicDataGetPackVoltage() == NULL) || (CyclicDataGetPackCurrent() == NULL))
    {
        DiagnosticSetSocTimeout(true);
        return NULL;
    }
    else
    {
        DiagnosticSetSocTimeout(CYCLIC_DATA_GET(cyclic_soc) == NULL ? true : false);
        return CYCLIC_DATA_GET(cyclic_soc);
    }
}

/* CYCLIC DATA TEMPERATURE DATA GETTERS */
uint8_t* CyclicDataGetMpptATemperature(void) { return CYCLIC_DATA_GET(cyclic_mppta_temperature); }
uint8_t* CyclicDataGetMpptBTemperature(void) { return CYCLIC_DATA_GET(cyclic_mpptb_temperature); }
uint8_t* CyclicDataGetMpptCTemperature(void) { return CYCLIC_DATA_GET(cyclic_mpptc_temperature); }
uint8_t* CyclicDataGetMpptDTemperature(void) { return CYCLIC_DATA_GET(cyclic_mpptd_temperature); }
uint8_t* CyclicDataGetBatteryMinTemperature(void) { return CYCLIC_DATA_GET(cyclic_batt_min_temperature); }
uint8_t* CyclicDataGetBatteryMaxTemperature(void) { return CYCLIC_DATA_GET(cyclic_batt_max_temperature); }
uint8_t* CyclicDataGetMtrContTemperature(void) { return CYCLIC_DATA_GET(cyclic_mtr_cont_temperature); }
uint8_t* CyclicDataGetMtrThermTemperature(void) { return CYCLIC_DATA_GET(cyclic_mtr_therm_temperature); }