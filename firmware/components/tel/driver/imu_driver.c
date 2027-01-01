/** 
* @file    imu_driver.c
* @brief   reset/boot handling, SH2 feature-enable commands, and sensor report parsing.
*
* This file contains functions for enaleing the IMU sensors, reading from them and transmitting them over CAN
*
* @author Shlok Lande
* @date Aug 19 2026
*/

#include "imu_driver.h"
#include "bitops.h"
#include "main.h"
#include "i2c.h"
#include "imu_app.h"
#include "CAN_comms.h"
#include "telemetry_app.h"
#include "can_driver.h"
#include <stdbool.h>

#define IMU_SENSOR_REPORT_LEN   10
#define IMU_TIME_REPORT_LEN     5
#define SH2_REPORT_BASE_TIME    0xFB
#define IMU_TICKS_PER_MS        10U     //BNO086 measures 0.1ms ticks so 10 ticks = 1ms
#define IMU_AGE_MAX             0xFFFFU
#define IMU_INTN_FLAG           0x01U
#define IMU_INTN_TIMEOUT_MS     100

#define IMU_RESET_PULSE_MS      10
#define IMU_BOOT_WAIT_MS        200
#define IMU_SHTP_HEADER_LEN     4
#define IMU_SHTP_LENGTH_MASK    0x7FFF
#define IMU_RX_BUFFER_LEN       128
#define PACKET_SIZE 21

static uint8_t g_IMU_DRIVER_control_seq = 0;   // per-channel sequence counter SHTP requires on writes
static uint8_t g_IMU_DRIVER_rx_buffer[IMU_RX_BUFFER_LEN];
static uint16_t g_IMU_DRIVER_rx_len;
static volatile uint32_t g_IMU_DRIVER_intn_tick = 0;   // HAL tick when I_INTN last went low

/**
 * @brief Read one pending SHTP packet off the I2C bus into the driver's RX buffer.
 *
 * Peeks the 4-byte SHTP header to determine the packet length, then re-reads
 * the full packet.
 *
 * @return true if a full packet was read successfully, false otherwise
 */
 static bool ImuDriverReadPacket(void);

 /**
 * @brief Read the I_INTN pin; the BNO086 drives it low when an SHTP packet is ready.
 *
 * @return true if a packet is waiting to be read, false otherwise
 */
static bool ImuDriverDataReady(void);

void ImuDriverWaitForData(void)
{
    osThreadFlagsWait(IMU_INTN_FLAG, osFlagsWaitAny, IMU_INTN_TIMEOUT_MS);
}

void ImuInterruptHandler(void)
{
    g_IMU_DRIVER_intn_tick = HAL_GetTick();
    osThreadFlagsSet(TasksIMUHandle, IMU_INTN_FLAG);
}

bool ImuDriverDataReady(void)
{
    return HAL_GPIO_ReadPin(I_INTN_GPIO_Port, I_INTN_Pin) == GPIO_PIN_RESET;
}

bool ImuDriverInit(void)
{
    uint32_t start;

    HAL_GPIO_WritePin(I_NRST_GPIO_Port, I_NRST_Pin, GPIO_PIN_RESET);
    HAL_Delay(IMU_RESET_PULSE_MS);
    HAL_GPIO_WritePin(I_NRST_GPIO_Port, I_NRST_Pin, GPIO_PIN_SET);

    start = HAL_GetTick();
    bool reset_done = false, init_done = false;

    while (!init_done && (HAL_GetTick() - start) < IMU_BOOT_WAIT_MS) {
        if (!ImuDriverDataReady() || !ImuDriverReadPacket()){
            continue;
        }
        
        uint8_t ch = g_IMU_DRIVER_rx_buffer[2];
        uint8_t *p = &g_IMU_DRIVER_rx_buffer[IMU_SHTP_HEADER_LEN];
        if (ch == 1 && p[0] == 0x01) {
            reset_done = true;
        }
        if (ch == SHTP_CHANNEL_CONTROL && p[0] == 0xF1 && (p[2] & 0x7F) == 0x04) {
            init_done = true;
        }
    }
    return init_done;
}

void ImuDriverEnableAccel(void)
{
    uint8_t packet[PACKET_SIZE]; //SHTP header (4 bytes) + SH2 Payload (17 bytes)
    uint16_t total_len = sizeof(packet);

    // --- SHTP header (channel 2 = control) ---
    packet[0] = total_len & 0xFF;
    packet[1] = (total_len >> 8) & 0xFF;
    packet[2] = SHTP_CHANNEL_CONTROL;
    packet[3] = g_IMU_DRIVER_control_seq++;

    // --- SH2 Set Feature Command payload ---
    packet[4]  = SH2_REPORT_SET_FEAATURE_CMD;
    packet[5]  = SH2_REPORT_ACCEL;
    packet[6]  = 0x00;                                   // feature flags
    packet[7]  = 0x00; packet[8]  = 0x00;                // change sensitivity
    packet[9]  = (IMU_ACCEL_REPORT_INTERVAL_US)       & 0xFF;
    packet[10] = (IMU_ACCEL_REPORT_INTERVAL_US >> 8)  & 0xFF;
    packet[11] = (IMU_ACCEL_REPORT_INTERVAL_US >> 16) & 0xFF;
    packet[12] = (IMU_ACCEL_REPORT_INTERVAL_US >> 24) & 0xFF;
    packet[13] = 0x00; packet[14] = 0x00; packet[15] = 0x00; packet[16] = 0x00; // batch interval
    packet[17] = 0x00; packet[18] = 0x00; packet[19] = 0x00; packet[20] = 0x00; // sensor-specific config

    HAL_I2C_Master_Transmit(&hi2c1, IMU_ADDRESS, packet, sizeof(packet), IMU_WAIT_DELAY_MS);
}

void ImuDriverEnableGyro(void)
{
    uint8_t packet[PACKET_SIZE]; 
    uint16_t total_len = sizeof(packet);

    // --- SHTP header (channel 2 = control) ---
    packet[0] = total_len & 0xFF;
    packet[1] = (total_len >> 8) & 0xFF;
    packet[2] = SHTP_CHANNEL_CONTROL;
    packet[3] = g_IMU_DRIVER_control_seq++;

    // --- SH2 Set Feature Command payload ---
    packet[4]  = SH2_REPORT_SET_FEAATURE_CMD;
    packet[5]  = SH2_REPORT_GYRO;
    packet[6]  = 0x00;                                   // feature flags
    packet[7]  = 0x00; packet[8]  = 0x00;                // change sensitivity
    packet[9]  = (IMU_GYRO_REPORT_INTERVAL_US)       & 0xFF;
    packet[10] = (IMU_GYRO_REPORT_INTERVAL_US >> 8)  & 0xFF;
    packet[11] = (IMU_GYRO_REPORT_INTERVAL_US >> 16) & 0xFF;
    packet[12] = (IMU_GYRO_REPORT_INTERVAL_US >> 24) & 0xFF;
    packet[13] = 0x00; packet[14] = 0x00; packet[15] = 0x00; packet[16] = 0x00; // batch interval
    packet[17] = 0x00; packet[18] = 0x00; packet[19] = 0x00; packet[20] = 0x00; // sensor-specific config

    HAL_I2C_Master_Transmit(&hi2c1, IMU_ADDRESS, packet, sizeof(packet), IMU_WAIT_DELAY_MS);
}

void ImuDriverEnableMag(void)
{
    uint8_t packet[PACKET_SIZE];
    uint16_t total_len = sizeof(packet);

    // --- SHTP header (channel 2 = control) ---
    packet[0] = total_len & 0xFF;
    packet[1] = (total_len >> 8) & 0xFF;
    packet[2] = SHTP_CHANNEL_CONTROL;
    packet[3] = g_IMU_DRIVER_control_seq++;

    // --- SH2 Set Feature Command payload ---
    packet[4]  = SH2_REPORT_SET_FEAATURE_CMD;
    packet[5]  = SH2_REPORT_MAG;
    packet[6]  = 0x00;                                   // feature flags
    packet[7]  = 0x00; packet[8]  = 0x00;                // change sensitivity
    packet[9]  = (IMU_MAG_REPORT_INTERVAL_US)       & 0xFF;
    packet[10] = (IMU_MAG_REPORT_INTERVAL_US >> 8)  & 0xFF;
    packet[11] = (IMU_MAG_REPORT_INTERVAL_US >> 16) & 0xFF;
    packet[12] = (IMU_MAG_REPORT_INTERVAL_US >> 24) & 0xFF;
    packet[13] = 0x00; packet[14] = 0x00; packet[15] = 0x00; packet[16] = 0x00; // batch interval
    packet[17] = 0x00; packet[18] = 0x00; packet[19] = 0x00; packet[20] = 0x00; // sensor-specific config

    HAL_I2C_Master_Transmit(&hi2c1, IMU_ADDRESS, packet, sizeof(packet), IMU_WAIT_DELAY_MS);
}

static bool ImuDriverReadPacket(void)
{
    uint8_t header[IMU_SHTP_HEADER_LEN];
    uint16_t packet_len;

    if (HAL_I2C_Master_Receive(&hi2c1, IMU_ADDRESS, header, IMU_SHTP_HEADER_LEN, IMU_WAIT_DELAY_MS) != HAL_OK) {
        return false;
    }

    packet_len = ((header[1] << 8) | header[0]) & IMU_SHTP_LENGTH_MASK;
    if (packet_len == 0) {
        return false;
    }

    g_IMU_DRIVER_rx_len = (packet_len > IMU_RX_BUFFER_LEN) ? IMU_RX_BUFFER_LEN : packet_len;
    return HAL_I2C_Master_Receive(&hi2c1, IMU_ADDRESS, g_IMU_DRIVER_rx_buffer, g_IMU_DRIVER_rx_len, IMU_WAIT_DELAY_MS) == HAL_OK;
}

bool ImuDriverReadReport(ImuAppData *data)
{
    uint16_t offset;
    uint32_t base_time;
    bool updated;

    if (!ImuDriverDataReady()) {
        return false;
    }

    base_time = g_IMU_DRIVER_intn_tick * IMU_TICKS_PER_MS;

    if (!ImuDriverReadPacket()) {
        return false;
    }

    if (g_IMU_DRIVER_rx_buffer[2] != SHTP_CHANNEL_REPORTS) {
        return false;
    }

    offset = IMU_SHTP_HEADER_LEN;
    updated = false;

    while (offset < g_IMU_DRIVER_rx_len) {
        uint8_t *report = &g_IMU_DRIVER_rx_buffer[offset];

        switch (report[0]) {
            case SH2_REPORT_BASE_TIME:  // how long before I_INTN the samples are measured from
            {
                if (offset + IMU_TIME_REPORT_LEN > g_IMU_DRIVER_rx_len)
                    return updated;
                base_time -= (uint32_t)report[1] | ((uint32_t)report[2] << 8) |
                             ((uint32_t)report[3] << 16) | ((uint32_t)report[4] << 24);
                offset += IMU_TIME_REPORT_LEN;
                break;
            }
            case SH2_REPORT_ACCEL:
            {
                if (offset + IMU_SENSOR_REPORT_LEN > g_IMU_DRIVER_rx_len)
                    return updated;
                data->accel.x = (int16_t)(report[5] << 8 | report[4]);
                data->accel.y = (int16_t)(report[7] << 8 | report[6]);
                data->accel.z = (int16_t)(report[9] << 8 | report[8]);
                data->accel.sample_time = base_time + ((report[2] & 0xFC) << 6 | report[3]); // add accel's individual delay to the time delta
                data->accel.new_data = true;
                offset += IMU_SENSOR_REPORT_LEN;
                updated = true;
                break;
            }
            case SH2_REPORT_GYRO:
            {
                if (offset + IMU_SENSOR_REPORT_LEN > g_IMU_DRIVER_rx_len)
                    return updated;
                data->gyro.x = (int16_t)(report[5] << 8 | report[4]);
                data->gyro.y = (int16_t)(report[7] << 8 | report[6]);
                data->gyro.z = (int16_t)(report[9] << 8 | report[8]);
                data->gyro.sample_time = base_time + ((report[2] & 0xFC) << 6 | report[3]);
                data->gyro.new_data = true;
                offset += IMU_SENSOR_REPORT_LEN;
                updated = true;
                break;
            }
            case SH2_REPORT_MAG:
            {
                if (offset + IMU_SENSOR_REPORT_LEN > g_IMU_DRIVER_rx_len)
                    return updated;
                data->mag.x = (int16_t)(report[5] << 8 | report[4]);
                data->mag.y = (int16_t)(report[7] << 8 | report[6]);
                data->mag.z = (int16_t)(report[9] << 8 | report[8]);
                data->mag.sample_time = base_time + ((report[2] & 0xFC) << 6 | report[3]);
                data->mag.new_data = true;
                offset += IMU_SENSOR_REPORT_LEN;
                updated = true;
                break;
            }

            default:
                return updated;
        }
    }

    return updated;
}

void CAN_tx_ag_msg(const CAN_TxHeaderTypeDef *header, float accel, float gyro)
{
	FloatToBytes float_bytes;
    CAN_comms_Tx_msg_t msg = { .header = *header  };

    float_bytes.f = accel;
    for (int i = 0; i < 4; i++)
    {
        msg.data[i] = float_bytes.bytes[i];
    }

    float_bytes.f = gyro;
    for (int i = 0; i < 4; i++)
    {
        msg.data[i + 4] = float_bytes.bytes[i];
    }

    CAN_comms_Add_Tx_message(&msg);
    osDelay(2);
    TelAppTransmitInternalMsg(&msg);
    osDelay(2);
}

void CAN_tx_m_msg(const CAN_TxHeaderTypeDef *header, float mag)
{
    FloatToBytes float_bytes;
    CAN_comms_Tx_msg_t msg = { .header = *header };

    float_bytes.f = mag;
    for (int i = 0; i < 4; i++)
    {
        msg.data[i] = float_bytes.bytes[i];
    }
    CAN_comms_Add_Tx_message(&msg);
    osDelay(2);
    TelAppTransmitInternalMsg(&msg);
    osDelay(2);
}

