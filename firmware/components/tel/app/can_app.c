/**
 * @file    can_app.c
 * @brief   CAN application implementation for UBC Solar TEL board
 *
 * This file contains the initialization and callback functions for the CAN application, 
 * which handles the reception and processing of CAN messages.
 *
 * @author  Gregory Bian
 * @date    Jun 30 2026
 */

#include "can_driver.h"
#include "can_app.h"
#include "CAN_comms.h"
#include "rtc_app.h"
#include "telemetry_app.h"
#include "canload.h"

/**
 * @brief Can Comms Callback Function for processing received CAN messages.
 * @param CAN_comms_Rx_msg Pointer to the received CAN message structure.
 */
static void CanAppRxCallback(CAN_comms_Rx_msg_t* CAN_comms_Rx_msg);


void CanAppInit(){
    // Initialize CAN Comms RX Callback function 
    CAN_comms_config_t CAN_comms_config_tel = CanDriverInit();
    CAN_comms_config_tel.CAN_comms_Rx_callback = CanAppRxCallback;

    CAN_comms_init(&CAN_comms_config_tel);
}

static void CanAppRxCallback(CAN_comms_Rx_msg_t* CAN_comms_Rx_msg){
	uint32_t CAN_ID = 0;

	if (CAN_comms_Rx_msg == NULL)
	{
		return;
	}

	if(CAN_comms_Rx_msg->header.IDE == CAN_ID_EXT)
	{
		CAN_ID = CAN_comms_Rx_msg->header.ExtId; // Get extended CAN ID
	}
	else
	{
		CAN_ID = CAN_comms_Rx_msg->header.StdId; // Get standard CAN ID
	}
    // RX Functions go here
	CanloadCalculateMessageBits(CAN_comms_Rx_msg->header.DLC, CAN_comms_Rx_msg->header.IDE);
	RtcAppRxHandler(CAN_ID, CAN_comms_Rx_msg->data);
	TelAppTransmitMsg(CAN_comms_Rx_msg);
}

void CAN_tx_canload_msg() {
	CAN_comms_Tx_msg_t CAN_comms_Tx_msg = {
		.data[0] = (uint8_t) CanloadGetBusLoad(),
		.header = CANLOAD_busload
	};  

  CanloadCalculateMessageBits(CAN_comms_Tx_msg.header.DLC, CAN_comms_Tx_msg.header.IDE);
  CAN_comms_Add_Tx_message(&CAN_comms_Tx_msg);
}
