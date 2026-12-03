#pragma once

#include "stm32f1xx_hal.h"
#include "stm32f1xx_hal_i2c.h"

// Time limits for each blocking call, so a stuck bus (Ex. a loose harness, or SDA held low) fails
// the call quickly, instead of hanging or slowing the main loop. A shunt monitor read takes about
// 0.5 ms.
// Bus free: before the call, the bus must go free (the BUSY flag clear) within this time (ms).
// It is normally free already, or within microseconds of the last call's stop condition. With the
// 1 ms tick, the real wait is 1 to 2 ms. HAL's own check after it then passes at once (its fixed
// 25 ms limit is never reached).
#define I2C_BUS_FREE_TIMEOUT_MS 2U
// Transfer: each step of the transfer itself waits at most this long (ms).
#define I2C_TIMEOUT_MS 5U

/**
 * @brief Identifies which read operation is in flight, used to dispatch the RxCplt callback.
 */
typedef enum {
    I2C_IDLE,                 /**< No read in progress. */
    I2C_SHUNT_VOLTAGE, /**< Reading the shunt monitor VSHUNT register. */
} I2C_Read_State;

/**
 * @brief Store the HAL I2C handle and initialise the peripheral.
 * @param _hi2c Pointer to the HAL I2C handle to use for all subsequent transfers.
 */
void I2C_Init(I2C_HandleTypeDef *_hi2c);

/**
 * @brief Blocking master transmit — sends data and waits up to I2C_TIMEOUT_MS for it to complete.
 *        On a failure or timeout, resets the I2C peripheral.
 * @param dev_addr 8-bit I2C device address (7-bit address shifted left by one).
 * @param data Pointer to the byte buffer to transmit.
 * @param size Number of bytes to transmit.
 * @retval HAL_OK Transfer completed successfully.
 * @retval HAL_ERROR HAL reported a peripheral error.
 * @retval other Current HAL_I2C_StateTypeDef value if the bus was not ready.
 */
HAL_StatusTypeDef I2C_MasterTransmit(uint16_t dev_addr, uint8_t *data, uint16_t size);

/**
 * @brief Interrupt-driven master transmit — starts the transfer and returns immediately.
 * @param dev_addr 8-bit I2C device address (7-bit address shifted left by one).
 * @param data Pointer to the byte buffer to transmit.
 * @param size Number of bytes to transmit.
 * @retval HAL_OK Transfer started successfully.
 * @retval HAL_ERROR HAL reported a peripheral error.
 * @retval other Current HAL_I2C_StateTypeDef value if the bus was not ready.
 */
HAL_StatusTypeDef I2C_MasterTransmit_IT(uint16_t dev_addr, uint8_t *data, uint16_t size);

/**
 * @brief Blocking master receive — reads data and waits up to I2C_TIMEOUT_MS for it to complete.
 *        On a failure or timeout, resets the I2C peripheral.
 * @param dev_addr 8-bit I2C device address (7-bit address shifted left by one).
 * @param data Pointer to the buffer to store received bytes.
 * @param size Number of bytes to receive.
 * @retval HAL_OK Transfer completed successfully.
 * @retval HAL_ERROR HAL reported a peripheral error.
 * @retval other Current HAL_I2C_StateTypeDef value if the bus was not ready.
 */
HAL_StatusTypeDef I2C_MasterReceive(uint16_t dev_addr, uint8_t *data, uint16_t size);

/**
 * @brief Interrupt-driven master receive — starts the read and returns immediately.
 * @param dev_addr 8-bit I2C device address (7-bit address shifted left by one).
 * @param data Pointer to the buffer to store received bytes.
 * @param size Number of bytes to receive.
 * @retval HAL_OK Transfer started successfully.
 * @retval HAL_ERROR HAL reported a peripheral error.
 * @retval other Current HAL_I2C_StateTypeDef value if the bus was not ready.
 */
HAL_StatusTypeDef I2C_MasterReceive_IT(uint16_t dev_addr, uint8_t *data, uint16_t size);

/**
 * @brief Blocking memory write — writes bytes to a device register and waits up to
 *        I2C_TIMEOUT_MS. On a failure or timeout, resets the I2C peripheral.
 * @param dev_addr 8-bit I2C device address (7-bit address shifted left by one).
 * @param mem_addr Register address on the target device.
 * @param data Pointer to the byte buffer to write.
 * @param size Number of bytes to write.
 * @retval HAL_OK Write completed successfully.
 * @retval HAL_ERROR HAL reported a peripheral error.
 * @retval other Current HAL_I2C_StateTypeDef value if the bus was not ready.
 */
HAL_StatusTypeDef I2C_MemWrite(uint16_t dev_addr, uint16_t mem_addr, uint8_t *data, uint16_t size);

/**
 * @brief Interrupt-driven memory write — starts the register write and returns immediately.
 * @param dev_addr 8-bit I2C device address (7-bit address shifted left by one).
 * @param mem_addr Register address on the target device.
 * @param data Pointer to the byte buffer to write.
 * @param size Number of bytes to write.
 * @retval HAL_OK Write started successfully.
 * @retval HAL_ERROR HAL reported a peripheral error.
 * @retval other Current HAL_I2C_StateTypeDef value if the bus was not ready.
 */
HAL_StatusTypeDef I2C_MemWrite_IT(
    uint16_t dev_addr,
    uint16_t mem_addr,
    uint8_t *data,
    uint16_t size);

/**
 * @brief Blocking memory read — reads bytes from a device register, waiting up to I2C_TIMEOUT_MS,
 *        then calls the RxCplt callback if the read succeeded.
 *        On a failure or timeout, resets the I2C peripheral.
 * @param dev_addr 8-bit I2C device address (7-bit address shifted left by one).
 * @param mem_addr Register address on the target device.
 * @param data Pointer to the buffer to store received bytes.
 * @param size Number of bytes to read.
 * @param state Tag identifying the read operation, used to dispatch the RxCplt callback.
 * @retval HAL_OK Read completed successfully.
 * @retval HAL_ERROR HAL reported a peripheral error.
 * @retval other Current HAL_I2C_StateTypeDef value if the bus was not ready.
 */
HAL_StatusTypeDef I2C_MemRead(
    uint16_t dev_addr,
    uint16_t mem_addr,
    uint8_t *data,
    uint16_t size,
    I2C_Read_State state);

/**
 * @brief Interrupt-driven memory read — starts the register read and returns immediately.
 * @param dev_addr 8-bit I2C device address (7-bit address shifted left by one).
 * @param mem_addr Register address on the target device.
 * @param data Pointer to the buffer to store received bytes.
 * @param size Number of bytes to read.
 * @param state Tag identifying the read operation, used to dispatch the RxCplt callback.
 * @retval HAL_OK Read started successfully.
 * @retval HAL_ERROR HAL reported a peripheral error.
 * @retval other Current HAL_I2C_StateTypeDef value if the bus was not ready.
 */
HAL_StatusTypeDef I2C_MemRead_IT(
    uint16_t dev_addr,
    uint16_t mem_addr,
    uint8_t *data,
    uint16_t size,
    I2C_Read_State state);

/**
 * @brief Return the current HAL I2C peripheral state.
 * @return Current state of the I2C peripheral (e.g. HAL_I2C_STATE_READY, HAL_I2C_STATE_BUSY).
 */
HAL_I2C_StateTypeDef I2C_GetState(void);

/**
 * @brief Return the tag that identifies the read operation currently in flight.
 * @return Current I2C_Read_State value, or I2C_IDLE if no read is in progress.
 */
I2C_Read_State I2C_GetReadState(void);
