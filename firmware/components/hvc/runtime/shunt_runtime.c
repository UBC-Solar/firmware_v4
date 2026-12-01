#include "shunt_runtime.h"

#include "debug_io.h"
#include "fsm.h" // FSM_TimerElapsed(), g_ticks
#include "i2c_driver.h"
#include "stm32f1xx_hal_def.h"
#include "stm32f1xx_hal_i2c.h"
#include <stdint.h>

// Raw bytes received from the shunt monitor in big-endian format, sized for the larger INA228 read.
// INA228: buf[0] = bits 23:16 (MSB), buf[1] = bits 15:8, buf[2] = bits 7:0 (LSB).
// INA237: buf[0] = bits 15:8 (MSB), buf[1] = bits 7:0 (LSB); buf[2] unused.
static uint8_t raw_shunt_voltage_buf[3];

// Volatile because written in ISR context (the I2C RxCplt callback) and read in main-loop context.
static volatile int32_t shunt_voltage_nV = 0;
static volatile int32_t shunt_current_mA = 0;
// A good read since the last SHUNT_GetValues(), for CheckShuntReads() (fsm.c)
static volatile bool new_read = false;

// Register writes, called once by SHUNT_Init()
static void Shunt_Write_Config(void);
static void Shunt_Write_ADC_Config(void);
static void Shunt_Write_Diagnostic_Flags(void);
static void Shunt_Write_Over_Voltage(void);
static void Shunt_Write_Under_Voltage(void);

/**
 * @brief Reverse the byte order of a buffer in-place.
 * @param buf Pointer to the buffer to reverse.
 * @param size Number of bytes in the buffer.
 */
static inline void swap_endianness(uint8_t *buf, uint8_t size) {
    for (uint8_t i = 0; i < size / 2; i++) {
        uint8_t temp = buf[i];
        buf[i] = buf[size - 1 - i];
        buf[size - 1 - i] = temp;
    }
}

/**
 * @brief Pack an integer value into a byte buffer in little-endian order.
 * @param buf Pointer to the destination buffer (must be at least @p size bytes).
 * @param value Value to pack.
 * @param size Number of bytes to write.
 */
static inline void pack_buf(uint8_t *buf, uint32_t value, uint8_t size) {
    for (uint8_t i = 0; i < size; i++) {
        buf[i] = (value >> (8 * i)) & 0xFF;
    }
}

/**
 * @brief Initialise the shunt monitor — call once at startup after I2C is ready.
 *        Writes CONFIG, ADC_CONFIG, DIAG_ALRT, SOVL, and SUVL using blocking I2C.
 */
void SHUNT_Init(void) {
    Shunt_Write_Config();
    Shunt_Write_ADC_Config();
    Shunt_Write_Diagnostic_Flags();
    Shunt_Write_Over_Voltage();
    Shunt_Write_Under_Voltage();

    HAL_I2C_StateTypeDef state = I2C_GetState();
    if (state != HAL_I2C_STATE_READY) {
        DEBUG_IO_print("Failed to initiate shunt monitor I2C with state 0x%02X\n\r", state);
    }
}

/**
 * @brief Write the CONFIG register (0x00) to set the ADC range.
 */
static void Shunt_Write_Config(void) {
    // CONFIG register (0x00), 16-bit, reset = 0x0000 Bit 4: ADCRANGE — set according to
    // SHUNT_ADCRANGE define

    uint16_t config = (uint16_t)SHUNT_ADCRANGE << 4;

    uint8_t buf[2];
    pack_buf(buf, config, 2); // Convert config to little-endian byte array
    swap_endianness(buf, 2); // Swap byte order to big-endian for I2C transmission

    I2C_MemWrite(SHUNT_I2C_ADDRESS, SHUNT_REG_CONFIG, buf, 2);

    DEBUG_IO_print("Wrote CONFIG: 0x%04X\n\r", config);
}

/**
 * @brief Write the ADC_CONFIG register (0x01) to set conversion mode, times, and averaging.
 */
static void Shunt_Write_ADC_Config(void) {
    // ADC_CONFIG register (0x01), 16-bit, reset = 0xFB68
    //
    // Bits 15:12  MODE   = 0xA  — continuous shunt voltage only
    // Bits 11:9   VBUSCT = 5    — 1052 µs bus voltage conversion time (not used in this mode)
    // Bits  8:6   VSHCT  = 5    — 1052 µs shunt voltage conversion time
    // Bits  5:3   VTCT   = 5    — 1052 µs temperature conversion time (not used in this mode)
    // Bits  2:0   AVG    = 1    — 4 samples averaged

    // Setup for Continuous shunt voltage measurement, 1052 µs conversion time, 4 samples averaged
    uint16_t adc_config = (0xA << 12) | (5 << 9) | (5 << 6) | (5 << 3) | (1 << 0);

    uint8_t buf[2];
    pack_buf(buf, adc_config, 2);
    swap_endianness(buf, 2);

    I2C_MemWrite(SHUNT_I2C_ADDRESS, SHUNT_REG_ADC_CONFIG, buf, 2);

    DEBUG_IO_print("Wrote ADC_CONFIG: 0x%04X\n\r", adc_config);
}

/**
 * @brief Write the DIAG_ALRT register (0x0B) to configure alert latch and slow-alert behaviour.
 */
static void Shunt_Write_Diagnostic_Flags(void) {
    // DIAG_ALRT register (0x0B), 16-bit, reset = 0x0001
    // Bit 15: ALATCH = 1 - Latches the alert pin until this register is read.
    //         Nothing reads it, so after an alert the pin stays active until the shunt monitor is
    //         power-cycled. Do not add a read of DIAG_ALRT: it releases the latch.
    // Bit 13: SLOWALERT = 1 - Internal alert is done after averaging, not before on every sample
    // Bit  0: MEMSTAT = 1 - reads 1 when trim memory is healthy (reset default).

    uint16_t diag_alert = (1 << 15) | (1 << 13) | (1 << 0);

    uint8_t buf[2];
    pack_buf(buf, diag_alert, 2);
    swap_endianness(buf, 2);

    I2C_MemWrite(SHUNT_I2C_ADDRESS, SHUNT_REG_DIAG_ALRT, buf, 2);

    DEBUG_IO_print("Wrote DIAG_ALRT: 0x%04X\n\r", diag_alert);
}

/**
 * @brief Write the SOVL register (0x0C) to set the shunt overvoltage (overcurrent) threshold.
 */
static void Shunt_Write_Over_Voltage(void) {
    // SOVL register (0x0C), 16-bit, reset = 7FFFh
    // Counts = SHUNT_OVERCURRENT_A (A) × SHUNT_RESISTANCE_NOHMS (nΩ) / fault_LSB_nV (nV/LSB)
    uint16_t sovl =
        (uint16_t)((uint32_t)SHUNT_OVERCURRENT_A * SHUNT_RESISTANCE_NOHMS / SHUNT_FAULT_LSB_NV);

    uint8_t buf[2];
    pack_buf(buf, sovl, 2);
    swap_endianness(buf, 2);

    I2C_MemWrite(SHUNT_I2C_ADDRESS, SHUNT_REG_SOVL, buf, 2);

    DEBUG_IO_print("Wrote SOVL: 0x%04X\n\r", sovl);
}

/**
 * @brief Write the SUVL register (0x0D) to set the shunt undervoltage (reverse-current) threshold.
 */
static void Shunt_Write_Under_Voltage(void) {
    // SUVL register (0x0D), 16-bit, reset = 8000h
    // Counts = (SHUNT_REVERSE_CURRENT_A (A) × SHUNT_RESISTANCE_NOHMS (nΩ) / fault_LSB_nV)
    int16_t suvl =
        -(int16_t)((uint32_t)SHUNT_REVERSE_CURRENT_A * SHUNT_RESISTANCE_NOHMS / SHUNT_FAULT_LSB_NV);

    uint8_t buf[2];
    pack_buf(buf, (uint16_t)suvl, 2);
    swap_endianness(buf, 2);

    I2C_MemWrite(SHUNT_I2C_ADDRESS, SHUNT_REG_SUVL, buf, 2);

    DEBUG_IO_print("Wrote SUVL: 0x%04X\n\r", (uint16_t)suvl);
}

/**
 * @brief Trigger a read of the VSHUNT register.
 *        SHUNT_ProcessShuntVoltage() is called from the I2C RxCplt callback, only if the read
 *        succeeds: a failed read leaves the last values as they were, and sets no new_read.
 */
void SHUNT_ReadShuntVoltage(void) {
    // TODO: test the interrupt-driven read (I2C_MemRead_IT()) and switch to it
    I2C_MemRead(SHUNT_I2C_ADDRESS,
                SHUNT_REG_SHUNT_VOLTAGE,
                raw_shunt_voltage_buf,
                SHUNT_VSHUNT_READ_BYTES,
                I2C_SHUNT_VOLTAGE);
}

/**
 * @brief Convert the raw VSHUNT bytes into engineering units.
 *        Called from HAL_I2C_MemRxCpltCallback — do not call directly.
 */
void SHUNT_ProcessShuntVoltage(void) {
    // Processing the buffer is documented here:
    // https://docs.google.com/document/d/1IN_0Pcg9eEbxtUkUSTO_Nc7S2LKmDKqyU20G1GsCJE0/edit?tab=t.i0huserxy3py

#if SHUNT_MONITOR == SHUNT_MONITOR_INA228
    // INA228 sends bytes big-endian: buf[0]=MSB, buf[1]=MID, buf[2]=LSB.
    // Assemble the buf into an int32_t.
    int32_t raw_value = ((int32_t)raw_shunt_voltage_buf[0] << 16)
                      | ((int32_t)raw_shunt_voltage_buf[1] << 8)
                      |  (int32_t)raw_shunt_voltage_buf[2];

    // VSHUNT bits 23:4 are the 20-bit measurement; bits 3:0 are reserved.
    // Right-shift by 4 to discard the reserved bits.
    raw_value = raw_value >> 4;

    // Sign-extend from 20-bit two's complement to 32-bit
    if (raw_value & 0x80000) {
        raw_value |= 0xFFF00000;
    }
#elif SHUNT_MONITOR == SHUNT_MONITOR_INA237
    // INA237 sends bytes big-endian: buf[0]=MSB, buf[1]=LSB.
    // VSHUNT bits 15:0 are the 16-bit measurement.
    // Casting to int16_t sign-extends the 16-bit two's complement value.
    int32_t raw_value = (int16_t)(((uint16_t)raw_shunt_voltage_buf[0] << 8)
                                 | (uint16_t)raw_shunt_voltage_buf[1]);
#endif // SHUNT_MONITOR

    // Convert counts into nanovolts, multiply first to avoid truncation to zero
    shunt_voltage_nV =
        (int32_t)(((int64_t)raw_value * SHUNT_VSHUNT_LSB_NV_NUM) / SHUNT_VSHUNT_LSB_NV_DEN);

    // nV / nΩ = A; A * 1000 = mA
    shunt_current_mA = (int32_t)(((int64_t)shunt_voltage_nV * 1000) / SHUNT_RESISTANCE_NOHMS);

    new_read = true;
}

/**
 * @brief Return the most recently measured shunt voltage.
 * @return Shunt voltage in nanovolts. Negative values indicate reverse current.
 */
int32_t SHUNT_GetShuntVoltage_nV(void) {
    return shunt_voltage_nV;
}

/**
 * @brief Return the most recently calculated shunt current.
 * @return Current in milliamps. Negative values indicate reverse current.
 */
int32_t SHUNT_GetShuntCurrent_mA(void) {
    return shunt_current_mA;
}

/**
 * @brief Read the shunt monitor when a read is due — call once per pass, from the main loop.
 *        A read is due every SHUNT_READ_INTERVAL_MS.
 *        Uses blocking I2C (about 0.5 ms per read); on other passes it does nothing.
 */
void SHUNT_ProcessReadings(void) {
    if (FSM_TimerElapsed(SHUNT_READ_INTERVAL_MS, &g_ticks.shunt_read)) {
        SHUNT_ReadShuntVoltage(); // Blocking read; SHUNT_ProcessShuntVoltage() converts it
    }
}

/**
 * @brief Get the latest shunt values.
 * @return The values from the last read, in engineering units.
 */
SHUNT_Values SHUNT_GetValues(void) {
    SHUNT_Values values;

    values.voltage_nv = shunt_voltage_nV;
    values.current_ma = shunt_current_mA;
    values.new_read = new_read;
    new_read = false; // Each good read is reported once

    return values;
}

