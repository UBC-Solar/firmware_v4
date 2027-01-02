#include "bootloader_fsm.h"

void bootloaderMain() {
    

    for (;;) {
        bootloader_FSM();
    }
}

