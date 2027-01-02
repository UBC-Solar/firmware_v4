
#include "flash_layout.h"
#include "flash_driver.h"
#include "bootloader_data.h"
#include "app_header.h"

static const AppHeaderData *g_app_hdr;

void JumpDriverInit(){
    // Declare a pointer to the Flash region containing the App Header
    g_app_hdr = (const AppHeaderData *)APP_HEADER_ADDR;
}

int IsAppValid(void) {
    // Checks for Validity
    /* 1. Magic */
    if (g_app_hdr->magic != BOOTLOADER_MAGIC_NUMBER) {
        return 1;
    }
    /* 2. Reset handler sanity */
    uint32_t reset_handler = *(uint32_t *)(APP_START_ADDR + 4);
    if ((reset_handler & 0xFF000000) != 0x08000000) {
        return 2;
    }

    /* 3. */

    return 0;
}