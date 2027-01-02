#include "bootloader_fsm.h"
#include "jump_driver.h"

typedef enum {
    UPDATE_REQUEST = 1,
    PENDING = 2,
    WRITING = 3,
    VALIDATING = 4,
    CONFIRMED = 5
} BootloaderStates;

/* STATIC VARIABLES */
static BootloaderStates boot_state;

void bootloader_init() {
    // CAN Init

    // Jump Init
    JumpDriverInit();
}

void bootloader_FSM() {


    // Invalid State
    if (boot_state < 1 || boot_state > 5) return;

    switch (boot_state) {
    case UPDATE_REQUEST:
        // Check the Update Request Flag inside Flash at region 0x08004000 App Header
        if (IsAppValid()) {
            break;
        }
        // ACK the bus

        break;
    case PENDING:
        // 
        
        break;
    case WRITING:
        break;
    case VALIDATING:
        break;
    case CONFIRMED:

        break;
    default:
        break;
    }
}