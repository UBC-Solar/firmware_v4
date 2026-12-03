#include "i2c_driver.h"

#include <stdbool.h>
#include <stdint.h>

#include "debug_io.h"
#include "reset_driver.h"
#include "stm32f1xx_hal_def.h"
#include "stm32f1xx_hal_i2c.h"
#include "uart_driver.h"
#include "shunt_runtime.h"

static I2C_HandleTypeDef *hi2c;

I2C_Read_State current_i2c_read_state = I2C_IDLE;

static HAL_StatusTypeDef StartBlockingCall(uint16_t dev_addr, uint16_t mem_addr);
static HAL_StatusTypeDef FinishBlockingCall(HAL_StatusTypeDef status);

/**
 * @brief Starts a blocking call: saves it in the reset record, then waits for the bus to be free.
 *
 * HAL waits up to a fixed 25 ms for a busy bus before each call, so a stuck bus would block every
 * call for 25 ms. This waits at most I2C_BUS_FREE_TIMEOUT_MS instead, and fails the call if the bus
 * is still busy; FinishBlockingCall() then resets the peripheral, like any other failed call.
 * Only the main loop calls the blocking functions, so nothing else uses the bus meanwhile.
 *
 * @param dev_addr 8-bit I2C device address (saved in the reset record).
 * @param mem_addr Register address (saved in the reset record; 0 for a plain transmit or receive).
 * @retval HAL_OK The bus is free: start the call.
 * @retval HAL_BUSY The bus stayed busy: skip the call.
 */
static HAL_StatusTypeDef StartBlockingCall(uint16_t dev_addr, uint16_t mem_addr) {
    RESET_SaveI2cCall(dev_addr, mem_addr);

    uint32_t start_ms = HAL_GetTick();
    while (__HAL_I2C_GET_FLAG(hi2c, I2C_FLAG_BUSY) == SET) {
        if (HAL_GetTick() - start_ms >= I2C_BUS_FREE_TIMEOUT_MS) {
            return HAL_BUSY;
        }
    }
    return HAL_OK;
}

/**
 * @brief Ends a blocking call: clears its reset record entry, and resets the I2C peripheral if the
 *        call failed.
 *
 * A failed or timed-out call can leave the peripheral stuck busy, so every later call would fail
 * too. HAL_I2C_DeInit() then HAL_I2C_Init() resets it (software reset, then the same settings), so
 * the next call starts clean.
 * A device holding SDA low is not freed by this.
 *
 * @param status The HAL call's result.
 * @return status, unchanged.
 */
static HAL_StatusTypeDef FinishBlockingCall(HAL_StatusTypeDef status) {
    RESET_ClearI2cCall();

    if (status != HAL_OK) {
        HAL_I2C_DeInit(hi2c);
        HAL_I2C_Init(hi2c);
    }
    return status;
}

/**
 * @brief Store the HAL I2C handle and initialise the peripheral.
 * @param _hi2c Pointer to the HAL I2C handle to use for all subsequent transfers.
 */
void I2C_Init(I2C_HandleTypeDef *_hi2c) {
    hi2c = _hi2c;

    HAL_I2C_Init(hi2c);
}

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
HAL_StatusTypeDef I2C_MasterTransmit(uint16_t dev_addr, uint8_t *data, uint16_t size) {
    if (HAL_I2C_GetState(hi2c) != HAL_I2C_STATE_READY) {
        DEBUG_IO_print("I2C is not ready, cannot start new transmit operation. I2C State: %02X\n\r",
                       (uint8_t)HAL_I2C_GetState(hi2c));
        return HAL_I2C_GetState(hi2c);
    }

    HAL_StatusTypeDef status = StartBlockingCall(dev_addr, 0U);
    if (status == HAL_OK) {
        status = HAL_I2C_Master_Transmit(hi2c, dev_addr, data, size, I2C_TIMEOUT_MS);
    }
    return FinishBlockingCall(status);
}

/**
 * @brief Interrupt-driven master transmit — starts the transfer and returns immediately.
 * @param dev_addr 8-bit I2C device address (7-bit address shifted left by one).
 * @param data Pointer to the byte buffer to transmit.
 * @param size Number of bytes to transmit.
 * @retval HAL_OK Transfer started successfully.
 * @retval HAL_ERROR HAL reported a peripheral error.
 * @retval other Current HAL_I2C_StateTypeDef value if the bus was not ready.
 */
HAL_StatusTypeDef I2C_MasterTransmit_IT(uint16_t dev_addr, uint8_t *data, uint16_t size) {
    if (HAL_I2C_GetState(hi2c) != HAL_I2C_STATE_READY) {
        DEBUG_IO_print("I2C is not ready, cannot start new transmit operation. I2C State: %02X\n\r",
                       (uint8_t)HAL_I2C_GetState(hi2c));
        return HAL_I2C_GetState(hi2c);
    }

    return HAL_I2C_Master_Transmit_IT(hi2c, dev_addr, data, size);
}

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
HAL_StatusTypeDef I2C_MasterReceive(uint16_t dev_addr, uint8_t *data, uint16_t size) {
    if (HAL_I2C_GetState(hi2c) != HAL_I2C_STATE_READY) {
        DEBUG_IO_print("I2C is not ready, cannot start new receive operation. I2C State: %02X\n\r",
                       (uint8_t)HAL_I2C_GetState(hi2c));
        return HAL_I2C_GetState(hi2c);
    }

    HAL_StatusTypeDef status = StartBlockingCall(dev_addr, 0U);
    if (status == HAL_OK) {
        status = HAL_I2C_Master_Receive(hi2c, dev_addr, data, size, I2C_TIMEOUT_MS);
    }
    return FinishBlockingCall(status);
}

/**
 * @brief Interrupt-driven master receive — starts the read and returns immediately.
 * @param dev_addr 8-bit I2C device address (7-bit address shifted left by one).
 * @param data Pointer to the buffer to store received bytes.
 * @param size Number of bytes to receive.
 * @retval HAL_OK Transfer started successfully.
 * @retval HAL_ERROR HAL reported a peripheral error.
 * @retval other Current HAL_I2C_StateTypeDef value if the bus was not ready.
 */
HAL_StatusTypeDef I2C_MasterReceive_IT(uint16_t dev_addr, uint8_t *data, uint16_t size) {
    if (HAL_I2C_GetState(hi2c) != HAL_I2C_STATE_READY) {
        DEBUG_IO_print("I2C is not ready, cannot start new receive operation. I2C State: %02X\n\r",
                       (uint8_t)HAL_I2C_GetState(hi2c));
        return HAL_I2C_GetState(hi2c);
    }

    return HAL_I2C_Master_Receive_IT(hi2c, dev_addr, data, size);
}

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
HAL_StatusTypeDef I2C_MemWrite(uint16_t dev_addr, uint16_t mem_addr, uint8_t *data, uint16_t size) {
    if (HAL_I2C_GetState(hi2c) != HAL_I2C_STATE_READY) {
        DEBUG_IO_print("I2C is not ready, cannot start new MemWrite operation. I2C State: %02X\n\r",
                       (uint8_t)HAL_I2C_GetState(hi2c));
        return HAL_I2C_GetState(hi2c);
    }

    HAL_StatusTypeDef status = StartBlockingCall(dev_addr, mem_addr);
    if (status == HAL_OK) {
        status = HAL_I2C_Mem_Write(
            hi2c, dev_addr, mem_addr, I2C_MEMADD_SIZE_8BIT, data, size, I2C_TIMEOUT_MS);
    }
    return FinishBlockingCall(status);
}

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
    uint16_t size) {
    if (HAL_I2C_GetState(hi2c) != HAL_I2C_STATE_READY) {
        DEBUG_IO_print("I2C not ready, cannot start new MemWrite operation. I2C State: %02X\n\r",
                       (uint8_t)HAL_I2C_GetState(hi2c));
        return HAL_I2C_GetState(hi2c);
    }

    return HAL_I2C_Mem_Write_IT(hi2c, dev_addr, mem_addr, I2C_MEMADD_SIZE_8BIT, data, size);
}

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
    I2C_Read_State state) {
    if (HAL_I2C_GetState(hi2c) != HAL_I2C_STATE_READY) {
        DEBUG_IO_print("I2C is not ready, cannot start new MemRead operation. I2C State: %02X\n\r",
                       (uint8_t)HAL_I2C_GetState(hi2c));
        return HAL_I2C_GetState(hi2c);
    }

    current_i2c_read_state = state;

    HAL_StatusTypeDef status = StartBlockingCall(dev_addr, mem_addr);
    if (status == HAL_OK) {
        status = HAL_I2C_Mem_Read(
            hi2c, dev_addr, mem_addr, I2C_MEMADD_SIZE_8BIT, data, size, I2C_TIMEOUT_MS);
    }
    status = FinishBlockingCall(status);

    if (status == HAL_OK) {
        HAL_I2C_MemRxCpltCallback(hi2c); // Called by hand: a blocking read has no interrupt
    } else {
        current_i2c_read_state = I2C_IDLE; // data holds nothing new, so nothing to process
    }

    return status;
}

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
    I2C_Read_State state) {
    if (HAL_I2C_GetState(hi2c) != HAL_I2C_STATE_READY) {
        DEBUG_IO_print("I2C is not ready, cannot start new MemRead operation. I2C State: %02X\n\r",
                       (uint8_t)HAL_I2C_GetState(hi2c));
        return HAL_I2C_GetState(hi2c);
    }

    current_i2c_read_state = state;

    return HAL_I2C_Mem_Read_IT(hi2c, dev_addr, mem_addr, I2C_MEMADD_SIZE_8BIT, data, size);
}

/**
 * @brief Return the current HAL I2C peripheral state.
 * @return Current state of the I2C peripheral (e.g. HAL_I2C_STATE_READY, HAL_I2C_STATE_BUSY).
 */
HAL_I2C_StateTypeDef I2C_GetState(void) {
    return HAL_I2C_GetState(hi2c);
}

/**
 * @brief Return the tag that identifies the read operation currently in flight.
 * @return Current I2C_Read_State value, or I2C_IDLE if no read is in progress.
 */
I2C_Read_State I2C_GetReadState(void) {
    return current_i2c_read_state;
}

/**
 * @brief HAL callback invoked when a memory read transfer completes.
 * @param _hi2c Pointer to the HAL I2C handle that completed the transfer.
 */
void HAL_I2C_MemRxCpltCallback(I2C_HandleTypeDef *_hi2c) {
    if (_hi2c == hi2c) {
        switch (current_i2c_read_state) {
            case I2C_SHUNT_VOLTAGE:
                SHUNT_ProcessShuntVoltage();
                break;
            default:
                break;
        }

        current_i2c_read_state = I2C_IDLE; // Reset state after processing
    }
}

/**
 * @brief HAL callback invoked when an I2C transfer error occurs.
 * @param hi2c Pointer to the HAL I2C handle that encountered the error.
 */
void HAL_I2C_ErrorCallback(I2C_HandleTypeDef *hi2c){
    DEBUG_IO_print("I2C Error Callback triggered. I2C State: %02X\n\r",
                   (uint8_t)HAL_I2C_GetState(hi2c));
    current_i2c_read_state = I2C_IDLE; // Reset state on error
}
