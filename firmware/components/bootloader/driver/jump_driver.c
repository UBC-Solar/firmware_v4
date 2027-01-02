#include "main.h"
#include "jump_driver.h"
#include "flash_layout.h"
#include "bootloader_data.h"


// C sorcery to create a pointer to function type called pFunction return void and parameter void
typedef void (*pFunction)(void);

void JumpToApplication(void) {
    uint32_t appStack;
    uint32_t appResetHandler;
    pFunction appEntry;

    /* Read application stack pointer */
    appStack = *(volatile uint32_t*) APP_START_ADDR;

    // Read reset handler address. This is stored at 4 bits offset in the Vector Table. 
    // That memory address stores a memory address for the Reset Handler subroutine. See startup_stm32f103xe.s for more details
    appResetHandler = *(volatile uint32_t*)(APP_START_ADDR + 4);
    appEntry = (pFunction)appResetHandler;

    /* Disable interrupts */
    __disable_irq();

    /* Stop SysTick */
    SysTick->CTRL = 0;
    SysTick->LOAD = 0;
    SysTick->VAL = 0;

    /* Set main stack pointer to application stack pointer*/
    __set_MSP(appStack);

    /* Jump to application reset handler */
    appEntry();
}
