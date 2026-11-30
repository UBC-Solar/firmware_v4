/**
 * @file can_messages.c
 * @brief DIST CAN messages: builds and queues DIST TX messages, and handles received messages.
 *
 * TX MESSAGES fills each message the DIST sends (ID, length, data) and queues it on the CAN driver.
 * RX MESSAGES turns each received message into g_shared values and fault flags for the FSM.
 * The message IDs, and what else to update when a message changes, are in can_messages.h.
 */

#include "can_messages.h"

// Standard library
#include <stdbool.h>
#include <stdint.h>

// Common
#include "git_version.h"

// Runtime
#include "adc_runtime.h"

// DIST app
#include "dist_defs.h"
#include "fsm.h"

// One function per TX message, called by CAN_Messages_SendAll()
static void SendHeartbeat(void);
static void SendFault(void);
static void SendCurrents(void);
static void SendTelCurrent(void);
static void SendBranchNumber(void);
static void SendCommitHash(void);

// Packing helpers
static uint8_t AmpsTo5mA(float current_A);
static uint16_t AmpsToMilliampsU16(float current_A);

// ==== TX messages ====
// Every message the DIST sends.
// FSM_Run() calls CAN_Messages_SendAll() every pass, which sends the periodic ones when their
// interval is up.
// EnableEfuses() also sends the LV power-up acknowledge itself.
// Each Send*() function builds one message and queues it; the CAN driver sends it from the queue.

/**
 * @brief Sends every periodic DIST CAN message whose interval has elapsed.
 *
 * Heartbeat every HEARTBEAT_INTERVAL_MS.
 * LV power-up acknowledge every LV_POWERUP_ACK_INTERVAL_MS, in every state.
 * Currents every CURRENTS_TX_INTERVAL_MS, read from the ADC into g_shared.adc just before.
 * Branch number and commit hash every BRANCH_NUMBER_INTERVAL_MS.
 * Fault every FAULT_TX_INTERVAL_MS, in every state (all zero until STATE_FAULT).
 * Call from FSM_Run() every pass.
 *
 * Side effects: updates the periodic-task timers in g_ticks; updates g_shared.adc.
 */
void CAN_Messages_SendAll(void) {
    if (FSM_TimerElapsed(HEARTBEAT_INTERVAL_MS, &g_ticks.heartbeat)) {
        SendHeartbeat();
    }

    // TODO: sent in every state, even before the HVC asks for LV power, so the HVC's wait for it in
    // STATE_LV_POWERUP passes straight away. Kept from the old firmware; decide if it should only
    // be sent once the eFuses are on.
    if (FSM_TimerElapsed(LV_POWERUP_ACK_INTERVAL_MS, &g_ticks.lv_powerup_ack)) {
        CAN_Messages_SendLvPowerupAck();
    }

    if (FSM_TimerElapsed(CURRENTS_TX_INTERVAL_MS, &g_ticks.currents_tx)) {
        // The ADC is only read when the currents are sent: a read is six blocking conversions
        ADC_Runtime_ProcessReadings();
        g_shared.adc = ADC_Runtime_GetValues();

        SendCurrents();
        SendTelCurrent();
    }

    if (FSM_TimerElapsed(BRANCH_NUMBER_INTERVAL_MS, &g_ticks.branch_number)) {
        SendBranchNumber();
        SendCommitHash();
    }

    // In every state, as the DBC's DISTFault says. Needs an HVC that only faults on a non-zero
    // FAULT_ID message: an HVC that faults on any FAULT_ID frame faults as soon as the DIST boots.
    if (FSM_TimerElapsed(FAULT_TX_INTERVAL_MS, &g_ticks.fault_tx)) {
        SendFault();
    }
}

/**
 * @brief Sends the LV power-up acknowledge (LV_POWERUP_ACK_ID), data[0] = 0x01.
 *
 * Tells the HVC the LV boards are powered.
 */
void CAN_Messages_SendLvPowerupAck(void) {
    CAN_TxMessage_t tx_message = {0};

    tx_message.tx_header.StdId = LV_POWERUP_ACK_ID;
    tx_message.tx_header.DLC = 1;

    tx_message.data[0] = 0x01U;

    CAN_QueueTxMessage(&tx_message);
}

/**
 * @brief Sends the DIST heartbeat (HEARTBEAT_ID) so other boards can tell the DIST is alive.
 *
 * Contains a counter that increases by 1 on every send, MSB first.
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
 * @brief Sends the DIST fault message (FAULT_ID): one bit per fault cause.
 *
 * Layout from the sunlink DBC (DISTFault), LSB first:
 *   bit 0 DRD eFuse, 1 MDI eFuse, 2 SPARE eFuse, 3 SPARE_CTRL eFuse, 4 ESTOP, 5 HVC fault.
 *   Bits 6-7 are free.
 * All zero until STATE_FAULT; then the causes latched on entering it (g_shared.fault_causes), so
 * later flags, such as the HVC faulting because the DIST did, don't show up as causes.
 */
static void SendFault(void) {
    const FaultFlags *causes = &g_shared.fault_causes;
    CAN_TxMessage_t tx_message = {0};

    tx_message.tx_header.StdId = FAULT_ID;
    tx_message.tx_header.DLC = 1;

    if (g_shared.fault_causes_latched) {
        tx_message.data[0] = (causes->drd_fuse << 0) |
                             (causes->mdi_fuse << 1) |
                             (causes->spare_fuse << 2) |
                             (causes->spare_ctrl_fuse << 3) |
                             (causes->estop << 4) |
                             (causes->hvc_fault << 5);
    }

    CAN_QueueTxMessage(&tx_message);
}

/**
 * @brief Sends the five eFuse load currents (LV_CURRENTS_ID), one byte each.
 *
 * Each byte is the current in 5 mA steps, so 0-1275 mA (see AmpsTo5mA()).
 * Order: DRD, MDI, SPARE_CTRL, SPARE_MUX, SPARE.
 * Currents are from g_shared.adc (converted in adc_runtime.c).
 */
static void SendCurrents(void) {
    CAN_TxMessage_t tx_message = {0};

    tx_message.tx_header.StdId = LV_CURRENTS_ID;
    tx_message.tx_header.DLC = 5;

    tx_message.data[0] = AmpsTo5mA(g_shared.adc.drd_A);
    tx_message.data[1] = AmpsTo5mA(g_shared.adc.mdi_A);
    tx_message.data[2] = AmpsTo5mA(g_shared.adc.spare_ctrl_A);
    tx_message.data[3] = AmpsTo5mA(g_shared.adc.spare_mux_A);
    tx_message.data[4] = AmpsTo5mA(g_shared.adc.spare_A);

    CAN_QueueTxMessage(&tx_message);
}

/**
 * @brief Sends the TEL rail current (TEL_CURRENT_ID), in mA, MSB first.
 */
static void SendTelCurrent(void) {
    uint16_t current_ma = AmpsToMilliampsU16(g_shared.adc.tel_A);
    CAN_TxMessage_t tx_message = {0};

    tx_message.tx_header.StdId = TEL_CURRENT_ID;
    tx_message.tx_header.DLC = 2;

    tx_message.data[0] = (current_ma >> 8) & 0xFF;
    tx_message.data[1] = (current_ma)      & 0xFF;

    CAN_QueueTxMessage(&tx_message);
}

/**
 * @brief Sends the firmware branch number (BRANCH_NUMBER_ID), data[0] = DIST_BRANCH_NUMBER.
 */
static void SendBranchNumber(void) {
    CAN_TxMessage_t tx_message = {0};

    tx_message.tx_header.StdId = BRANCH_NUMBER_ID;
    tx_message.tx_header.DLC = 1;

    tx_message.data[0] = DIST_BRANCH_NUMBER;

    CAN_QueueTxMessage(&tx_message);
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

// --- Packing helpers ---

/**
 * @brief Packs a current into one byte of 5 mA steps, clamped to 0-255 (0-1275 mA).
 *
 * Rounds down to the 5 mA step below, as the pre-refactor firmware did.
 * A slightly negative reading (sensor offset) packs as 0.
 *
 * @param current_A Current in A.
 * @return Current / 5 mA, clamped to a byte.
 */
static uint8_t AmpsTo5mA(float current_A) {
    float steps = current_A * 1000.0f / 5.0f;

    if (steps < 0.0f) {
        return 0U;
    }
    if (steps > 255.0f) {
        return UINT8_MAX;
    }
    return (uint8_t)steps;
}

/**
 * @brief Converts a current to whole mA, clamped to 0-65535 mA for a 16-bit CAN field.
 *
 * Rounds to the nearest mA.
 * A slightly negative reading (sensor offset) packs as 0.
 *
 * @param current_A Current in A.
 * @return The current in mA, clamped to 16 bits.
 */
static uint16_t AmpsToMilliampsU16(float current_A) {
    float milliamps = (current_A * 1000.0f) + 0.5f;

    if (milliamps < 0.0f) {
        return 0U;
    }
    if (milliamps > 65535.0f) {
        return UINT16_MAX;
    }
    return (uint16_t)milliamps;
}

// ==== RX messages ====
// What the DIST does with each message it receives.
// The CAN driver calls CAN_Messages_HandleRx() from the CAN receive interrupt, so it only writes
// g_shared and g_fault_flags; the FSM acts on them in the main loop.
// CAN_RX_IDS lists the IDs the RX filters let in.

// Every ID CAN_Messages_HandleRx() handles, in RX CAN IDS order.
// Keep the two in sync: an ID missing here is dropped by the RX filters, so the handler never
// sees it.
const uint16_t CAN_RX_IDS[] = {
    HVC_FAULT_ID,
    LV_POWERUP_REQUEST_ID,
};

/**
 * @brief Acts on a received CAN message based on its ID.
 *
 * Called by the CAN driver from the RX FIFO interrupt, after the frame has been read from hardware.
 *
 * Side effects: may set g_shared.lv_powerup_received or g_fault_flags.hvc_fault.
 *
 * @param rx_message The received message.
 */
void CAN_Messages_HandleRx(const CAN_RxMessage_t *rx_message) {
    // HAL only fills StdId for standard frames; the DIST receives no extended frames
    if (rx_message->rx_header.IDE != CAN_ID_STD) {
        return;
    }

    switch (rx_message->rx_header.StdId) {
        case HVC_FAULT_ID:
            // Any non-zero byte means the HVC has a fault
            for (uint32_t i = 0U; i < rx_message->rx_header.DLC; i++) {
                if (rx_message->data[i] != 0U) {
                    g_fault_flags.hvc_fault = true;
                    break;
                }
            }
            break;

        case LV_POWERUP_REQUEST_ID:
            // Bit 0 set: the HVC asks the DIST to power the LV boards
            if (rx_message->data[0] & 0x01U) {
                g_shared.lv_powerup_received = true;
            }
            break;

        default:
            break;
    }
}
