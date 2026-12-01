#include "can_driver.h"
#include "can_messages.h"

#include "gpio_driver.h"
#include "main.h"
#include "stm32f1xx_hal_def.h"
#include "debug_io.h"
#include <stdint.h>

CAN_Driver_t CAN_driver;

static void tryTransmitFromQueue(void);

/**
 * @brief Moves queued messages into the free TX mailboxes, oldest first, until the queue is empty
 *        or no mailbox is free.
 *
 * A message HAL refuses is dropped and counted (tx_dropped), so it cannot block the queue.
 * Called from CAN_QueueTxMessage() (CAN interrupts off) and from the CAN interrupts.
 */
static void tryTransmitFromQueue(void) {
    while ((CAN_driver.tx_queue_pop_index != CAN_driver.tx_queue_push_index) &&
           (HAL_CAN_GetTxMailboxesFreeLevel(CAN_driver.can_handle) > 0U)) {
        uint32_t mailbox;
        CAN_TxMessage_t *next_message =
            (CAN_TxMessage_t*)&CAN_driver.tx_queue[CAN_driver.tx_queue_pop_index];

        if (HAL_CAN_AddTxMessage(CAN_driver.can_handle, &next_message->tx_header,
                                 next_message->data, &mailbox) != HAL_OK) {
            CAN_driver.tx_dropped++;
        }
        CAN_driver.tx_queue_pop_index =
            (CAN_driver.tx_queue_pop_index + 1U) % CAN_TX_QUEUE_CAPACITY;
    }
}

/**
 * @brief Queues a message to send over CAN, and sends it right away if a TX mailbox is free.
 *
 * Non-blocking: the message is copied into the queue before this returns, and the CAN interrupts
 * send the rest of the queue, in order, as mailboxes free up.
 * If the queue is full, the message is dropped and counted (tx_dropped). A full queue means the
 * bus is not taking messages (Ex. no other board to acknowledge them), which is not a reason to
 * stop the HVC.
 * Call from main-loop code only.
 *
 * @param message Message to queue.
 */
void CAN_QueueTxMessage(CAN_TxMessage_t *message) {
    // Start critical section. Every CAN interrupt runs HAL_CAN_IRQHandler(), which also refills
    // the TX mailboxes from the queue, so all three are turned off while the queue changes.
    HAL_NVIC_DisableIRQ(USB_HP_CAN1_TX_IRQn);
    HAL_NVIC_DisableIRQ(USB_LP_CAN1_RX0_IRQn);
    HAL_NVIC_DisableIRQ(CAN1_RX1_IRQn);

    uint32_t next_push_index = (CAN_driver.tx_queue_push_index + 1U) % CAN_TX_QUEUE_CAPACITY;

    if (next_push_index == CAN_driver.tx_queue_pop_index) {
        CAN_driver.tx_dropped++; // Queue full
    } else {
        volatile CAN_TxMessage_t *next_free_queue_slot =
            &CAN_driver.tx_queue[CAN_driver.tx_queue_push_index];
        memcpy((uint8_t *) next_free_queue_slot, (uint8_t *) message, sizeof(CAN_TxMessage_t));
        CAN_driver.tx_queue_push_index = next_push_index;
    }

    tryTransmitFromQueue();

    // End critical section
    HAL_NVIC_EnableIRQ(USB_HP_CAN1_TX_IRQn);
    HAL_NVIC_EnableIRQ(USB_LP_CAN1_RX0_IRQn);
    HAL_NVIC_EnableIRQ(CAN1_RX1_IRQn);
}

/**
 * @brief Reads the CAN peripheral's error state and the driver's error counts.
 *
 * Call once per pass, from HVC_Main(). Bus-offs are counted by comparing with the last call, so a
 * bus-off that starts and ends between two calls (about 3 ms with AutoBusOff) is not counted.
 *
 * @return This pass's CAN status.
 */
CAN_Status CAN_GetStatus(void) {
    static bool was_bus_off = false; // bus_off at the last call
    static uint32_t bus_off_count = 0U;
    uint32_t esr = CAN_driver.can_handle->Instance->ESR; // Error status register
    CAN_Status status;

    status.tec = (uint8_t)((esr & CAN_ESR_TEC) >> CAN_ESR_TEC_Pos);
    status.rec = (uint8_t)((esr & CAN_ESR_REC) >> CAN_ESR_REC_Pos);
    status.error_passive = ((esr & CAN_ESR_EPVF) != 0U);
    status.bus_off = ((esr & CAN_ESR_BOFF) != 0U);
    status.last_error_code = (uint8_t)((esr & CAN_ESR_LEC) >> CAN_ESR_LEC_Pos);

    if (status.bus_off && !was_bus_off) {
        bus_off_count++;
    }
    was_bus_off = status.bus_off;
    status.bus_off_count = bus_off_count;

    status.tx_dropped = CAN_driver.tx_dropped;
    status.tx_failed = CAN_driver.tx_failed;
    status.rx_lost = CAN_driver.rx_lost;

    return status;
}

/**
 * @brief Configure bxCAN filters for a list of standard 11-bit IDs.
 *
 * Filter Information (see page 664 onward of stm32f103 reference manual)
 *
 * In ARM, CAN subsystem known as bxCAN (basic-extended)
 * 14 configurable filter banks (STM32F103 has only one CAN interface)
 * Each filter bank consists of two, 32-bit registers, CAN_FxR0 and CAN_FxR1 Filter scale: a filter
 * bank contains either two 32-bit filters registers (currently implemented),
 *               or four 16 bit filters registers
 * Filter mode: choose between mask and list mode
 *  - Mask mode:
 *      - Use FilterMask (first 32-bit reg) to mark each bit of CAN ID as "must match" or
 *        "don't care"
 *      - Use FilterId (second 32-bit reg) to provide the bit pattern to "match" against
 *  - List mode (currently implemented):
 *      - incoming ID must match exactly to what is specified in the filters
 *      - note we have two 32-bit registers, "FilterMask" and "FilterId", per bank. These are
 *        instead repurposed to contain two separate, complete filter IDs to match against
 * For a 32 bit filter register, [31:21] map to STID [10:0], other bits we don't care about.
 *
 * Other V3 CAN driver documentation:
 *  - Filter mask mode explanation: https://www.microchip.com/forums/m456043.aspx
 *  - Guide on filter config: https://controllerstech.com/can-protocol-in-stm32/
 *
 * @param handle CAN handle for the peripheral being configured.
 * @param std_ids Array of standard 11-bit CAN IDs to accept.
 * @param count Number of IDs in std_ids.
 * @return Number of filter banks used, which is also the first free bank for CAN_InitExtFilter().
 */
uint32_t CAN_InitFilterList(CAN_HandleTypeDef *handle, const uint16_t *std_ids, size_t count) {
    const uint32_t max_ids = CAN_FILTER_NUM_BANKS * CAN_FILTER_NUM_ID_PER_BANK;

    if ((handle == NULL) || (std_ids == NULL) || (count == 0U) || (count > max_ids)) {
        Error_Handler();
    }

    CAN_FilterTypeDef filter_config;
    size_t id_index = 0U;
    uint32_t bank_index = 0U;

    while ((id_index < count) && (bank_index < CAN_FILTER_NUM_BANKS)) {
        // If even number of IDs, put each ID in a separate register If odd number of IDs, the last
        // bank will contain two duplicate IDs
        uint16_t id_first = std_ids[id_index];
        uint16_t id_second = id_first;
        if ((id_index + 1U) < count) {
            id_second = std_ids[id_index + 1U];
        }

        filter_config.FilterActivation = CAN_FILTER_ENABLE;
        filter_config.SlaveStartFilterBank = CAN_FILTER_NUM_BANKS;

        // FIFO assignment: determines which FIFO (0 or 1) to store received messages.
        // Here we'll "try to" evenly distribute the received messages.
        filter_config.FilterBank = bank_index;
        filter_config.FilterFIFOAssignment = (bank_index % 2) ? CAN_FILTER_FIFO0 : CAN_FILTER_FIFO1;
        filter_config.FilterMode = CAN_FILTERMODE_IDLIST;
        filter_config.FilterScale = CAN_FILTERSCALE_32BIT;

        // Bitshift 5: the filter uses the 11 most-significant bits of the 16-bit value as the ID
        filter_config.FilterIdHigh = (uint16_t)((id_first & 0x7FFU) << 5);
        filter_config.FilterIdLow = 0U;

        // Bitshift 5, same as above
        filter_config.FilterMaskIdHigh = (uint16_t)((id_second & 0x7FFU) << 5);
        filter_config.FilterMaskIdLow = 0U;

        if (HAL_CAN_ConfigFilter(handle, &filter_config) != HAL_OK) {
            Error_Handler();
        }

        id_index += CAN_FILTER_NUM_ID_PER_BANK;
        bank_index += 1U;
    }

    return bank_index;
}

/**
 * @brief Configure one bxCAN filter bank to accept a single extended 29-bit ID.
 *
 * 32-bit list mode register layout: [31:21] STID[10:0] / EXID[28:18], [20:3] EXID[17:0],
 * [2] IDE, [1] RTR, [0] 0. The ID is placed in both list slots of the bank.
 *
 * @param handle CAN handle for the peripheral being configured.
 * @param ext_id Extended 29-bit CAN ID to accept (data frames only).
 * @param filter_bank Filter bank to use; must not overlap the banks used by CAN_InitFilterList().
 */
void CAN_InitExtFilter(CAN_HandleTypeDef *handle, uint32_t ext_id, uint32_t filter_bank) {
    if ((handle == NULL) || (filter_bank >= CAN_FILTER_NUM_BANKS) || (ext_id > 0x1FFFFFFFU)) {
        Error_Handler();
    }

    CAN_FilterTypeDef filter_config;
    uint32_t filter_reg = (ext_id << 3) | CAN_ID_EXT | CAN_RTR_DATA;

    filter_config.FilterActivation = CAN_FILTER_ENABLE;
    filter_config.SlaveStartFilterBank = CAN_FILTER_NUM_BANKS;
    filter_config.FilterBank = filter_bank;
    filter_config.FilterFIFOAssignment = CAN_FILTER_FIFO0;
    filter_config.FilterMode = CAN_FILTERMODE_IDLIST;
    filter_config.FilterScale = CAN_FILTERSCALE_32BIT;
    filter_config.FilterIdHigh = (filter_reg >> 16) & 0xFFFFU;
    filter_config.FilterIdLow = filter_reg & 0xFFFFU;
    filter_config.FilterMaskIdHigh = (filter_reg >> 16) & 0xFFFFU;
    filter_config.FilterMaskIdLow = filter_reg & 0xFFFFU;

    if (HAL_CAN_ConfigFilter(handle, &filter_config) != HAL_OK) {
        Error_Handler();
    }
}

/**
 * @brief Initialize CAN data, configures interrupts, and starts the CAN hardware
 * NOTE: filters should be configured before calling this function
 *
 * Call this function once before sending any CAN messages
 */
void CAN_Init(CAN_HandleTypeDef *handle) {
    memset((uint8_t *) &CAN_driver, 0, sizeof(CAN_driver));

    CAN_driver.can_handle = handle;

    // Interrupts: a TX mailbox finished (sent or failed), a message received, and a message lost
    // because its RX FIFO was full (counted in HAL_CAN_ErrorCallback())
    if (HAL_CAN_ActivateNotification(CAN_driver.can_handle,
                                      CAN_IT_TX_MAILBOX_EMPTY |
                                      CAN_IT_RX_FIFO0_MSG_PENDING |
                                      CAN_IT_RX_FIFO1_MSG_PENDING |
                                      CAN_IT_RX_FIFO0_OVERRUN |
                                      CAN_IT_RX_FIFO1_OVERRUN) != HAL_OK) {
        Error_Handler();
    }

    HAL_CAN_Start(CAN_driver.can_handle);
}

/**
 * @brief Reads one received message from an RX FIFO and passes it to CAN_Messages_HandleRx().
 *
 * Called from HAL_CAN_RxFifo0MsgPendingCallback() and HAL_CAN_RxFifo1MsgPendingCallback() (CAN RX
 * interrupts).
 * A read that fails is counted (rx_lost) and skipped.
 *
 * @param fifo_num CAN_FILTER_FIFO0 or CAN_FILTER_FIFO1.
 */
void CAN_RecievedMessageCallback(uint32_t fifo_num) {
    CAN_RxMessage_t new_rx_message;
    if (HAL_CAN_GetRxMessage(
        CAN_driver.can_handle,
        fifo_num,
        (CAN_RxHeaderTypeDef *) &new_rx_message.rx_header,
        (uint8_t *) new_rx_message.data) != HAL_OK) {
        CAN_driver.rx_lost++;
        return;
    }

    new_rx_message.timestamp = HAL_GetTick();

    CAN_Messages_HandleRx(&new_rx_message);
}

void HAL_CAN_RxFifo0MsgPendingCallback(CAN_HandleTypeDef *hcan) {
    CAN_RecievedMessageCallback(CAN_FILTER_FIFO0);
}

void HAL_CAN_RxFifo1MsgPendingCallback(CAN_HandleTypeDef *hcan) {
    CAN_RecievedMessageCallback(CAN_FILTER_FIFO1);
}

void HAL_CAN_TxMailbox0CompleteCallback(CAN_HandleTypeDef *hcan) {
    CAN_TxCompleteCallback();
}

void HAL_CAN_TxMailbox1CompleteCallback(CAN_HandleTypeDef *hcan) {
    CAN_TxCompleteCallback();
}

void HAL_CAN_TxMailbox2CompleteCallback(CAN_HandleTypeDef *hcan) {
    CAN_TxCompleteCallback();
}

void HAL_CAN_TxMailbox0AbortCallback(CAN_HandleTypeDef *hcan) {
    CAN_TxCompleteCallback();
}

void HAL_CAN_TxMailbox1AbortCallback(CAN_HandleTypeDef *hcan) {
    CAN_TxCompleteCallback();
}

void HAL_CAN_TxMailbox2AbortCallback(CAN_HandleTypeDef *hcan) {
    CAN_TxCompleteCallback();
}

/**
 * @brief Refills the TX mailboxes from the queue after a mailbox frees up.
 *
 * Called from the TX mailbox complete and abort callbacks above, and from HAL_CAN_ErrorCallback()
 * after a failed send (CAN interrupts).
 */
void CAN_TxCompleteCallback(void) {
    tryTransmitFromQueue(); // Does nothing if the queue is empty
}

/**
 * @brief Counts the CAN errors HAL reports, and refills the TX mailboxes after a failed send.
 *
 * HAL calls this from the CAN interrupts.
 * Retransmission is off (cube can.c), so each message gets one try. A send that gets no ACK (Ex.
 * no other board on the bus), hits a bus error, or loses arbitration frees its mailbox and lands
 * here instead of in a complete callback. Each one is counted (tx_failed), and the queue refills
 * the mailbox, so the queue keeps moving.
 * A message lost because its RX FIFO was full is counted as rx_lost.
 * Then clears HAL's error code: HAL only ever adds bits to it, so without clearing, each error
 * would be counted again on every later call.
 *
 * @param hcan CAN handle the errors are for.
 */
void HAL_CAN_ErrorCallback(CAN_HandleTypeDef *hcan) {
    uint32_t error = HAL_CAN_GetError(hcan);

    // 1. Failed sends: at most one per mailbox
    uint32_t tx_failed_now = 0U;
    if ((error & (HAL_CAN_ERROR_TX_TERR0 | HAL_CAN_ERROR_TX_ALST0)) != 0U) {
        tx_failed_now++;
    }
    if ((error & (HAL_CAN_ERROR_TX_TERR1 | HAL_CAN_ERROR_TX_ALST1)) != 0U) {
        tx_failed_now++;
    }
    if ((error & (HAL_CAN_ERROR_TX_TERR2 | HAL_CAN_ERROR_TX_ALST2)) != 0U) {
        tx_failed_now++;
    }
    CAN_driver.tx_failed += tx_failed_now;

    // 2. Received messages lost to a full RX FIFO
    if ((error & HAL_CAN_ERROR_RX_FOV0) != 0U) {
        CAN_driver.rx_lost++;
    }
    if ((error & HAL_CAN_ERROR_RX_FOV1) != 0U) {
        CAN_driver.rx_lost++;
    }

    // 3. Clear, then send from the queue into the mailboxes the failed sends freed
    HAL_CAN_ResetError(hcan);
    if (tx_failed_now > 0U) {
        CAN_TxCompleteCallback();
    }
}
