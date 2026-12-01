/**
 * @file can_messages.c
 * @brief HVC CAN messages: builds and queues HVC TX messages, and handles received messages.
 *
 * TX MESSAGES fills each message the HVC sends (ID, length, data) and queues it on the CAN driver.
 * RX MESSAGES turns each received message into g_shared values and fault flags for the FSM.
 * The message IDs, and what else to update when a message changes, are in can_messages.h.
 */

#include "can_messages.h"

// Standard library
#include <stdbool.h>
#include <stdint.h>
#include <string.h>

// Common
#include "git_version.h"

// Drivers
#include "reset_driver.h" // RESET_GetRecord()

// HVC app
#include "debug_output.h"
#include "fsm.h"
#include "hvc_defs.h"

// One function per TX message, called by CAN_Messages_SendAll()
static void SendHeartbeat(void);
static void SendCommitHash(void);
static void SendState(void);
static void SendFaults(void);
static void SendWarnings(void);
static void SendShuntCurrent(void);
static void SendLvCurrent(void);
static void SendSuppVoltage(void);
static void SendDcdcTemp(void);
static void SendMotorPrecharge(void);
static void SendMpptPrecharge(void);
static void SendCanStatus(void);
static void SendResetCause(void);

// Helpers
static uint32_t CapCount(uint32_t count, uint32_t max);

// ==== TX messages ====
// Every message the HVC sends.
// FSM_Run() calls CAN_Messages_SendAll() every pass, which sends the periodic ones when their
// interval is up.
// LvPowerup() sends the LV power-up request itself.
// Each Send*() function builds one message and queues it; the CAN driver sends it from the queue.

/**
 * @brief Sends every periodic HVC CAN message whose interval has elapsed.
 *
 * Heartbeat, commit hash, and CAN status every HVC_HEARTBEAT_INTERVAL_MS, and the reset cause with
 * them while in STATE_FAULT.
 * Shunt current every SHUNT_CURRENT_TX_INTERVAL_MS.
 * State, faults, warnings, and other measurements every CAN_TX_INTERVAL_MS.
 * Call from FSM_Run() every pass.
 *
 * Side effects: updates g_ticks.hvc_heartbeat, g_ticks.shunt_current_tx, and g_ticks.can_tx.
 */
void CAN_Messages_SendAll(void) {
    if (FSM_TimerElapsed(HVC_HEARTBEAT_INTERVAL_MS, &g_ticks.hvc_heartbeat)) {
        SendHeartbeat();
        SendCommitHash();
        SendCanStatus();
        if (g_state == STATE_FAULT) {
            SendResetCause();
        }
    }

    if (FSM_TimerElapsed(SHUNT_CURRENT_TX_INTERVAL_MS, &g_ticks.shunt_current_tx)) {
        SendShuntCurrent();
    }

    if (FSM_TimerElapsed(CAN_TX_INTERVAL_MS, &g_ticks.can_tx)) {
        SendState();
        SendFaults();
        SendWarnings();
        SendLvCurrent();
        SendSuppVoltage();
        SendDcdcTemp();
        SendMotorPrecharge();
        SendMpptPrecharge();
    }
}

/**
 * @brief Sends the HVC heartbeat (HEARTBEAT_ID) so other boards can tell the HVC is alive.
 *
 * Contains a counter that increases by 1 on every send.
 */
static void SendHeartbeat(void) {
    static uint32_t heartbeat_count = 0U;
    CAN_TxMessage_t tx_message = {0};

    tx_message.tx_header.StdId = HEARTBEAT_ID;
    tx_message.tx_header.DLC = 4;

    tx_message.data[0] = (heartbeat_count >> 24) & 0xFF;
    tx_message.data[1] = (heartbeat_count >> 16) & 0xFF;
    tx_message.data[2] = (heartbeat_count >> 8)  & 0xFF;
    tx_message.data[3] = (heartbeat_count)       & 0xFF;

    CAN_QueueTxMessage(&tx_message);
    heartbeat_count++;
}

/**
 * @brief Sends the git commit hash of this build (COMMIT_HASH_ID).
 *
 * Lets you confirm over CAN which firmware is flashed.
 * Data is packed by GitVersionPackCan().
 */
static void SendCommitHash(void) {
    CAN_TxMessage_t tx_message = {0};

    tx_message.tx_header.StdId = COMMIT_HASH_ID;
    tx_message.tx_header.DLC = GIT_VERSION_CAN_DLC;

    GitVersionPackCan(tx_message.data);

    CAN_QueueTxMessage(&tx_message);
}

/**
 * @brief Sends the current FSM state (STATE_ID).
 */
static void SendState(void) {
    CAN_TxMessage_t tx_message = {0};

    tx_message.tx_header.StdId = STATE_ID;
    tx_message.tx_header.DLC = 1;

    tx_message.data[0] = (uint8_t)g_state;

    CAN_QueueTxMessage(&tx_message);
}

/**
 * @brief Sends every fault flag (FAULT_ID), one bit per flag.
 *
 * Bits follow FaultFlags (hvc_types.h) in order, starting at data[0] bit 7.
 * data[2] bits 3-0 are free.
 */
static void SendFaults(void) {
    CAN_TxMessage_t tx_message = {0};

    tx_message.tx_header.StdId = FAULT_ID;
    tx_message.tx_header.DLC = 3;

    tx_message.data[0] = (g_fault_flags.estop << 7) |
                        (g_fault_flags.imd_fault << 6) |
                        (g_fault_flags.mst_fault << 5) |
                        (g_fault_flags.mst_unhealthy << 4) |
                        (g_fault_flags.overcurrent << 3) |
                        (g_fault_flags.reverse_current << 2) |
                        (g_fault_flags.dist_fault << 1) |
                        (g_fault_flags.watchdog_fired << 0);

    tx_message.data[1] = (g_fault_flags.dcdc_overtemp << 7) |
                        (g_fault_flags.tel_startup_timeout << 6) |
                        (g_fault_flags.mst_handshake_timeout << 5) |
                        (g_fault_flags.mst_status_check_timeout << 4) |
                        (g_fault_flags.open_discharge_relay_timeout << 3) |
                        (g_fault_flags.motor_precharge_timeout << 2) |
                        (g_fault_flags.mppt_precharge_timeout << 1) |
                        (g_fault_flags.lv_powerup_timeout << 0);

    tx_message.data[2] = (g_fault_flags.tel_heartbeat_timeout << 7) |
                        (g_fault_flags.mst_heartbeat_timeout << 6) |
                        (g_fault_flags.dist_heartbeat_timeout << 5) |
                        (g_fault_flags.shunt_read_timeout << 4);

    CAN_QueueTxMessage(&tx_message);
}

/**
 * @brief Sends every warning flag (WARNING_ID), one bit per flag.
 *
 * Bits follow WarningFlags (hvc_types.h) in order, starting at data[0] bit 7.
 * After them, data[0] bit 4 is BENCH_OVERRIDES_ON (hvc_defs.h): a bench override is on in this
 * build.
 * A separate message from FAULT_ID: DIST treats any non-zero byte in FAULT_ID as a fault.
 */
static void SendWarnings(void) {
    CAN_TxMessage_t tx_message = {0};

    tx_message.tx_header.StdId = WARNING_ID;
    tx_message.tx_header.DLC = 1;

    tx_message.data[0] = (g_warning_flags.dcdc_dropout << 7) |
                        (g_warning_flags.supp_dropout << 6) |
                        (g_warning_flags.shunt_stale << 5) |
                        (BENCH_OVERRIDES_ON << 4);

    CAN_QueueTxMessage(&tx_message);
}

/**
 * @brief Sends the HV current measured by the shunt (SHUNT_CURRENT_ID).
 *
 * Current is in mA, from g_shared.shunt (read by shunt_runtime every SHUNT_READ_INTERVAL_MS).
 * Negative means reverse current (charging the pack).
 */
static void SendShuntCurrent(void) {
    int32_t current_ma = g_shared.shunt.current_ma;
    CAN_TxMessage_t tx_message = {0};

    tx_message.tx_header.StdId = SHUNT_CURRENT_ID;
    tx_message.tx_header.DLC = 4;

    tx_message.data[0] = (current_ma >> 24) & 0xFF;
    tx_message.data[1] = (current_ma >> 16) & 0xFF;
    tx_message.data[2] = (current_ma >> 8)  & 0xFF;
    tx_message.data[3] = (current_ma)       & 0xFF;

    CAN_QueueTxMessage(&tx_message);
}

/**
 * @brief Sends the LV current (LV_CURRENT_ID).
 *
 * Current is in mA, from g_shared.adc (converted in adc_runtime).
 */
static void SendLvCurrent(void) {
    int16_t lv_current_ma = (int16_t)g_shared.adc.lv_current_ma;
    CAN_TxMessage_t tx_message = {0};

    tx_message.tx_header.StdId = LV_CURRENT_ID;
    tx_message.tx_header.DLC = 2;

    tx_message.data[0] = (lv_current_ma >> 8) & 0xFF;
    tx_message.data[1] = (lv_current_ma)      & 0xFF;

    CAN_QueueTxMessage(&tx_message);
}

/**
 * @brief Sends the supplemental battery voltage (SUPP_VOLTAGE_ID).
 *
 * Voltage is in mV, from g_shared.adc (converted in adc_runtime).
 */
static void SendSuppVoltage(void) {
    uint32_t supp_mv = (uint32_t)g_shared.adc.supp_mv;
    CAN_TxMessage_t tx_message = {0};

    tx_message.tx_header.StdId = SUPP_VOLTAGE_ID;
    tx_message.tx_header.DLC = 4;

    tx_message.data[0] = (supp_mv >> 24) & 0xFF;
    tx_message.data[1] = (supp_mv >> 16) & 0xFF;
    tx_message.data[2] = (supp_mv >> 8)  & 0xFF;
    tx_message.data[3] = (supp_mv)       & 0xFF;

    CAN_QueueTxMessage(&tx_message);
}

/**
 * @brief Sends the DCDC thermistor temperature (DCDC_TEMP_ID).
 *
 * Temperature is in milli-degrees C, from g_shared.adc (converted in adc_runtime).
 */
static void SendDcdcTemp(void) {
    int32_t dcdc_temp_mc = g_shared.adc.dcdc_temp_mc;
    CAN_TxMessage_t tx_message = {0};

    tx_message.tx_header.StdId = DCDC_TEMP_ID;
    tx_message.tx_header.DLC = 4;

    tx_message.data[0] = (dcdc_temp_mc >> 24) & 0xFF;
    tx_message.data[1] = (dcdc_temp_mc >> 16) & 0xFF;
    tx_message.data[2] = (dcdc_temp_mc >> 8)  & 0xFF;
    tx_message.data[3] = (dcdc_temp_mc)       & 0xFF;

    CAN_QueueTxMessage(&tx_message);
}

/**
 * @brief Sends the motor precharge voltage (MOTOR_PRECHARGE_ID).
 *
 * HV-side voltage in mV, from g_shared.adc (converted in adc_runtime).
 */
static void SendMotorPrecharge(void) {
    int32_t motor_precharge_mv = g_shared.adc.motor_precharge_mv;
    CAN_TxMessage_t tx_message = {0};

    tx_message.tx_header.StdId = MOTOR_PRECHARGE_ID;
    tx_message.tx_header.DLC = 4;

    tx_message.data[0] = (motor_precharge_mv >> 24) & 0xFF;
    tx_message.data[1] = (motor_precharge_mv >> 16) & 0xFF;
    tx_message.data[2] = (motor_precharge_mv >> 8)  & 0xFF;
    tx_message.data[3] = (motor_precharge_mv)       & 0xFF;

    CAN_QueueTxMessage(&tx_message);
}

/**
 * @brief Sends the MPPT precharge voltage (MPPT_PRECHARGE_ID).
 *
 * HV-side voltage in mV, from g_shared.adc (converted in adc_runtime).
 */
static void SendMpptPrecharge(void) {
    int32_t mppt_precharge_mv = g_shared.adc.mppt_precharge_mv;
    CAN_TxMessage_t tx_message = {0};

    tx_message.tx_header.StdId = MPPT_PRECHARGE_ID;
    tx_message.tx_header.DLC = 4;

    tx_message.data[0] = (mppt_precharge_mv >> 24) & 0xFF;
    tx_message.data[1] = (mppt_precharge_mv >> 16) & 0xFF;
    tx_message.data[2] = (mppt_precharge_mv >> 8)  & 0xFF;
    tx_message.data[3] = (mppt_precharge_mv)       & 0xFF;

    CAN_QueueTxMessage(&tx_message);
}

/**
 * @brief Sends the HVC's CAN error state and error counts (CAN_STATUS_ID).
 *
 * From this pass's g_shared.can (CAN_GetStatus(), can_driver.c), where each value is explained.
 * Counts are since startup, and stop at their field's maximum instead of wrapping to 0.
 *
 * Byte layout (big-endian):
 *  - [0]   TEC, transmit error counter
 *  - [1]   REC, receive error counter
 *  - [2:3] TX dropped: never sent (queue full, or HAL refused it)
 *  - [4:5] TX failed: sent once, not delivered (no ACK, bus error, or lost arbitration)
 *  - [6]   RX lost: RX FIFO overrun, or reading the FIFO failed
 *  - [7]   bit 7 error passive, bit 6 bus-off, bits 5-3 bus-off count, bits 2-0 last error code
 *          (0 none, 1 stuff, 2 form, 3 ACK, 4 bit recessive, 5 bit dominant, 6 CRC,
 *          7 set by software)
 */
static void SendCanStatus(void) {
    CAN_Status can = g_shared.can;
    uint16_t tx_dropped = (uint16_t)CapCount(can.tx_dropped, UINT16_MAX);
    uint16_t tx_failed = (uint16_t)CapCount(can.tx_failed, UINT16_MAX);
    CAN_TxMessage_t tx_message = {0};

    tx_message.tx_header.StdId = CAN_STATUS_ID;
    tx_message.tx_header.DLC = 8;

    tx_message.data[0] = can.tec;
    tx_message.data[1] = can.rec;
    tx_message.data[2] = (tx_dropped >> 8) & 0xFF;
    tx_message.data[3] = (tx_dropped)      & 0xFF;
    tx_message.data[4] = (tx_failed >> 8)  & 0xFF;
    tx_message.data[5] = (tx_failed)       & 0xFF;
    tx_message.data[6] = (uint8_t)CapCount(can.rx_lost, UINT8_MAX);
    tx_message.data[7] = (uint8_t)((can.error_passive << 7) |
                                   (can.bus_off << 6) |
                                   (CapCount(can.bus_off_count, 7U) << 3) |
                                   (can.last_error_code & 0x7U));

    CAN_QueueTxMessage(&tx_message);
}

/**
 * @brief Sends why the HVC last reset, and what it was doing (RESET_CAUSE_ID).
 *
 * From the reset record read at startup (RESET_GetRecord(), reset_driver.h, where each value is
 * explained). Sent only in STATE_FAULT, where a watchdog reset or a safe stop lands.
 *
 * Byte layout (big-endian):
 *  - [0]   Cause: 0 power-on, 1 watchdog (hang), 2 Error_Handler, 3 HardFault, 4 MemManage,
 *          5 BusFault, 6 UsageFault, 7 NMI (RESET_Cause order)
 *  - [1]   FsmState of the pass that was running
 *  - [2:3] Blocking I2C call in progress: device address << 8 | register; 0 = none
 *  - [4:7] Detail: Error_Handler's caller address, or SCB->CFSR for a CPU fault; 0 otherwise
 */
static void SendResetCause(void) {
    RESET_Record record = RESET_GetRecord();
    CAN_TxMessage_t tx_message = {0};

    tx_message.tx_header.StdId = RESET_CAUSE_ID;
    tx_message.tx_header.DLC = 8;

    tx_message.data[0] = (uint8_t)record.cause;
    tx_message.data[1] = record.fsm_state;
    tx_message.data[2] = (record.i2c_call >> 8) & 0xFF;
    tx_message.data[3] = (record.i2c_call)      & 0xFF;
    tx_message.data[4] = (record.detail >> 24)  & 0xFF;
    tx_message.data[5] = (record.detail >> 16)  & 0xFF;
    tx_message.data[6] = (record.detail >> 8)   & 0xFF;
    tx_message.data[7] = (record.detail)        & 0xFF;

    CAN_QueueTxMessage(&tx_message);
}

/**
 * @brief Sends the LV power-up request (LV_POWERUP_REQUEST_ID).
 *
 * LvPowerup() resends this every LV_POWERUP_RETRY_MS until LV_POWERUP_ACK_ID comes back.
 */
void CAN_Messages_SendLvPowerupRequest(void) {
    static uint32_t request_count = 0U; // Requests sent so far, for the debug output
    CAN_TxMessage_t tx_message = {0};

    tx_message.tx_header.StdId = LV_POWERUP_REQUEST_ID;
    tx_message.tx_header.DLC = 1;

    tx_message.data[0] = 1U;

    CAN_QueueTxMessage(&tx_message);
    request_count++;
    PRINT_CAN("LV power-up request sent (try %lu)", (unsigned long)request_count);
}

/**
 * @brief Sends the charger control message (CHARGER_CONTROL_ID, extended) to the HK-MF-103-32.
 *
 * Monitoring() sends this once per charger status message, only with CHARGE_BATTERY.
 *
 * Byte layout (big-endian, 0.1 unit/bit):
 *  - [0:1] max charging voltage, 0.1 V/bit (MAX_CHARGING_VOLTAGE_MV / 100)
 *  - [2:3] max charging current, 0.1 A/bit (MAX_CHARGING_CURRENT_MA / 100)
 *  - [4]   charger switch: 0 = close output (charge), 1 = open output (output ramps down to 0)
 *  - [5]   charger enable: 0 = standby, ignore byte 4; 1 = act on byte 4
 *  - [6:7] reserved, not sent (DLC = 6, same as v3 ECU)
 *
 * @warning The byte 4/5 meanings above are from the v3 ECU code. v3's brightside.dbc says instead:
 *          byte 4 = 0 start, 1 close output, 2 stop (sleep); byte 5 = 0 charging mode, 1 heating
 *          mode (output on without sensing the battery). Confirm against the charger datasheet.
 *
 * @note Ported from firmware_v3 ECU. The first message is sent with enable = 0 and every message
 *       after that with enable = 1, matching the v3 start-up sequence.
 */
void CAN_Messages_SendChargerControl(void) {
    static uint8_t charger_enable = 0U;
    const uint8_t charger_switch = 0U; // For now the charger is always outputting
    CAN_TxMessage_t tx_message = {0};

    tx_message.tx_header.ExtId = CHARGER_CONTROL_ID;
    tx_message.tx_header.IDE = CAN_ID_EXT;
    tx_message.tx_header.RTR = CAN_RTR_DATA;
    tx_message.tx_header.DLC = 6;

    // The charger takes 0.1 V and 0.1 A per bit: mV / 100 and mA / 100
    const uint16_t voltage_dv = (uint16_t)(MAX_CHARGING_VOLTAGE_MV / 100U);
    const uint16_t current_da = (uint16_t)(MAX_CHARGING_CURRENT_MA / 100U);

    tx_message.data[0] = (voltage_dv >> 8) & 0xFF;
    tx_message.data[1] = (voltage_dv)      & 0xFF;
    tx_message.data[2] = (current_da >> 8) & 0xFF;
    tx_message.data[3] = (current_da)      & 0xFF;
    tx_message.data[4] = charger_switch;
    tx_message.data[5] = charger_enable;

    CAN_QueueTxMessage(&tx_message);
    charger_enable = 1U;
}

// --- Helpers ---

/**
 * @brief Caps a count at max, so a count too big for its message field reads as full instead of
 *        wrapping to a small number.
 *
 * @param count Count to send.
 * @param max   Largest value the message field holds.
 * @return count, or max if count is bigger.
 */
static uint32_t CapCount(uint32_t count, uint32_t max) {
    return (count > max) ? max : count;
}

// --- Template ---

/**
 * @brief Template for a new TX message. Copy it, then set the ID, DLC, and data.
 */
void CAN_Messages_SendMessageTemplate(void) {
    CAN_TxMessage_t tx_message = {0};

    // Note: replace with actual values
    tx_message.tx_header.StdId = 0x0U;
    tx_message.tx_header.DLC = 0;

    // Note: modify tx_message.data

    CAN_QueueTxMessage(&tx_message);
}

// ==== RX messages ====
// What the HVC does with each message it receives.
// The CAN driver calls CAN_Messages_HandleRx() from the CAN receive interrupt, so it only writes
// g_shared and g_fault_flags; the FSM acts on them in the main loop.
// CAN_RX_IDS lists the IDs the RX filters let in.

// Every ID CAN_Messages_HandleRx() handles, in RX CAN IDS order.
// Keep the two in sync: an ID missing here is dropped by the RX filters, so the handler never
// sees it.
const uint16_t CAN_RX_IDS[] = {
    TEL_HEARTBEAT_ID,
    DIST_HEARTBEAT_ID,
    DIST_FAULT_ID,
    LV_POWERUP_ACK_ID,
    MST_HEARTBEAT_ID,
    MST_VOLT_SUMMARY_ID,
};

/**
 * @brief Acts on a received CAN message based on its ID.
 *
 * Called by the CAN driver from the RX FIFO interrupt, after the frame has been read from hardware.
 * Also called by the faked boards in tests.c (main loop).
 *
 * Side effects: writes g_shared (received flags, MST status, pack voltage, charger status) and
 * g_fault_flags.
 *
 * @param rx_message The received message.
 */
void CAN_Messages_HandleRx(const CAN_RxMessage_t *rx_message) {
    // HAL only fills StdId for standard frames and ExtId for extended frames; the other is garbage
    if (rx_message->rx_header.IDE == CAN_ID_EXT) {
        if (rx_message->rx_header.ExtId == CHARGER_STATUS_ID) {
            // Layout in DEBUG_Output_ChargerStatus() (debug_output.c)
            memcpy((uint8_t *)g_shared.charger_status_data, rx_message->data,
                   sizeof(g_shared.charger_status_data));
            g_shared.charger_status_received = true;
        }
        return;
    }

    switch (rx_message->rx_header.StdId) {
        case TEL_HEARTBEAT_ID:
            g_shared.tel_heartbeat_received = true;
            break;
        case DIST_HEARTBEAT_ID:
            g_shared.dist_heartbeat_received = true;
            break;
        case DIST_FAULT_ID:
            g_fault_flags.dist_fault = true;
            break;
        case LV_POWERUP_ACK_ID:
            g_shared.lv_powerup_received = true;
            break;
        case MST_HEARTBEAT_ID:
            g_shared.mst_heartbeat_received = true;
            g_shared.mst_healthy =
                (rx_message->data[4] == 0) &&
                ((rx_message->data[5] & 1) == 0);
            break;
        case MST_VOLT_SUMMARY_ID:
            g_shared.mst_pack_voltage_mv = (int32_t)(
                (uint32_t)rx_message->data[0] |
                (uint32_t)rx_message->data[1] << 8 |
                (uint32_t)rx_message->data[2] << 16 |
                (uint32_t)rx_message->data[3] << 24);
            break;
        default:
            break;
    }
}
