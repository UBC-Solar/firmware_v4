#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <math.h>
#include <float.h>
#include <string.h>
#include <shunt_runtime.h>

#include "stm32f1xx_hal.h"
#include "can.h"

#include "hvc_main.h"

/**
 * CAN Protocol & STM32F103 constants
 */
#define CAN_MAX_DATAFRAME_BYTES 8U
#define NUM_CAN_TX_MAILBOXES 3U
#define CAN_FILTER_NUM_BANKS 14U
#define CAN_FILTER_NUM_ID_PER_BANK 2U

/** 
 * Maximum number of CAN messages allowed at once inside the CAN queue.
 * Change as needed to accomodate all CAN messages transmitted around the same time
 */
#define CAN_TX_QUEUE_CAPACITY 32U

/** 
 * CAN types
 */
typedef struct {
    CAN_TxHeaderTypeDef tx_header;
    uint8_t data[CAN_MAX_DATAFRAME_BYTES];
} CAN_TxMessage_t;

typedef struct {
    CAN_RxHeaderTypeDef rx_header;
    uint8_t data[CAN_MAX_DATAFRAME_BYTES];
    uint32_t timestamp;
} CAN_RxMessage_t;

typedef struct {
    CAN_HandleTypeDef *can_handle;
    volatile CAN_TxMessage_t tx_queue[CAN_TX_QUEUE_CAPACITY];
    volatile uint32_t tx_queue_push_index;
    volatile uint32_t tx_queue_pop_index;
    volatile CAN_RxMessage_t rx_message_0x450;

    // Error counts since startup, written by CAN_QueueTxMessage() and the CAN interrupts.
    // Read through CAN_GetStatus().
    volatile uint32_t tx_dropped; // Never sent: TX queue full, or HAL refused the message
    volatile uint32_t tx_failed;  // Sent once, not delivered: no ACK, bus error, or lost arbitration
    volatile uint32_t rx_lost;    // Not received: RX FIFO overrun, or reading the FIFO failed
} CAN_Driver_t;

/**
 * @brief The CAN peripheral's error state and the driver's error counts, from one CAN_GetStatus().
 *
 * TEC and REC are the CAN error counters every node keeps: each failed send or receive raises them,
 * each good one lowers them. Above 127 the node is error passive (it stops sending error frames
 * that would disturb the other boards); above 255 transmit errors it goes bus-off (it leaves the
 * bus, and AutoBusOff brings it back after at least 128 x 11 recessive bits, about 3 ms).
 * Counts are since startup.
 */
typedef struct {
    uint8_t  tec;             // Transmit error counter
    uint8_t  rec;             // Receive error counter
    bool     error_passive;   // TEC or REC above 127
    bool     bus_off;         // TEC above 255: off the bus until AutoBusOff brings it back
    // Type of the last bus error: 0 none, 1 stuff, 2 form, 3 ACK (no other board acknowledged),
    // 4 bit recessive, 5 bit dominant, 6 CRC, 7 set by software
    uint8_t  last_error_code;
    uint32_t bus_off_count;   // Times bus_off turned on, seen by CAN_GetStatus()
    uint32_t tx_dropped;      // Never sent: TX queue full, or HAL refused the message
    uint32_t tx_failed;       // Sent once, not delivered: no ACK, bus error, or lost arbitration
    uint32_t rx_lost;         // Not received: RX FIFO overrun, or reading the FIFO failed
} CAN_Status;

/**
 * Functions
 */
uint32_t CAN_InitFilterList(CAN_HandleTypeDef *handle, const uint16_t *std_ids, size_t count);
void CAN_InitExtFilter(CAN_HandleTypeDef *handle, uint32_t ext_id, uint32_t filter_bank);
void CAN_Init(CAN_HandleTypeDef *handle);

void CAN_QueueTxMessage(CAN_TxMessage_t *message);

// HVC message functions (CAN_Send*) are declared in can_messages.h

CAN_Status CAN_GetStatus(void);

void CAN_RecievedMessageCallback(uint32_t fifo_num);

void CAN_TxCompleteCallback(void);
