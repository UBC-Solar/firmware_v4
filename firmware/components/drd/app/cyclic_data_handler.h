/**
 * @file    cyclic_data_handler.h
 * @brief   Cyclic Data Handler for the DRD Module
 *
 * This header file declares the function prototypes for the getters and setter of the Cyclic datatypes. 
 *
 * @author  Gregory Bian
 * @date    Feb 4 2026
 */


#ifndef CYCLIC_DATA_HANDLER_H
#define CYCLIC_DATA_HANDLER_H

#include <stdint.h>
#include <stdbool.h>

// User Defines
#define MAX_CYCLE_TIME 1000 // Maximum cycle time in milliseconds

/* CYCLIC DATA DRIVE DATA SETTERS */
void CyclicDataSetSpeed(uint32_t speed);
void CyclicDataSetPackCurrent(int32_t current_ma);
void CyclicDataSetPackVoltage(uint32_t voltage_mv);
void CyclicDataSetDriveState(uint8_t state);
void CyclicDataSetSoc(uint8_t soc);

/* CYCLIC DATA TEMPERATURE DATA SETTERS */
void CyclicDataSetMpptATemperature(uint8_t temperature);
void CyclicDataSetMpptBTemperature(uint8_t temperature);
void CyclicDataSetMpptCTemperature(uint8_t temperature);
void CyclicDataSetMpptDTemperature(uint8_t temperature);
void CyclicDataSetBatteryMinTemperature(uint8_t temperature);
void CyclicDataSetBatteryMaxTemperature(uint8_t temperature);
void CyclicDataSetMtrContTemperature(uint8_t temperature);
void CyclicDataSetMtrThermTemperature(uint8_t temperature);

/* CYCLIC DATA DRIVE DATA GETTERS */
uint32_t* CyclicDataGetSpeed(void);
int32_t* CyclicDataGetPackCurrent(void);
uint32_t* CyclicDataGetPackVoltage(void);
uint8_t* CyclicDataGetDriveState(void);
uint8_t* CyclicDataGetSoc(void);

/* CYCLIC DATA TEMPERATURE DATA GETTERS */
uint8_t* CyclicDataGetMpptATemperature(void);
uint8_t* CyclicDataGetMpptBTemperature(void);
uint8_t* CyclicDataGetMpptCTemperature(void);
uint8_t* CyclicDataGetMpptDTemperature(void);
uint8_t* CyclicDataGetBatteryMinTemperature(void);
uint8_t* CyclicDataGetBatteryMaxTemperature(void);
uint8_t* CyclicDataGetMtrContTemperature(void);
uint8_t* CyclicDataGetMtrThermTemperature(void);


#endif // CYCLIC_DATA_HANDLER_H
