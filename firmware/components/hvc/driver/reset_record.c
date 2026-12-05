/**
 * @file reset_record.c
 * @brief Why the last boot ended, kept in .noinit RAM across a reset. See reset_record.h.
 */

#include "reset_record.h"

#include <stddef.h>
#include <string.h>

#include "stm32f1xx_hal.h"

// Marks the record as written by this firmware (RAM is random after a power-on)
#define RESET_RECORD_MAGIC 0x52535452UL // "RSTR"

typedef struct
{
    uint32_t magic;
    ResetRecord record;
    uint32_t check; // magic ^ every word of record: catches a half-written or random record
} StoredRecord;

// Not cleared by the startup code (.noinit, linker script): survives a reset
__attribute__((section(".noinit"))) static volatile StoredRecord s_stored;

static ResetRecord s_previous;
static bool s_previous_valid = false;

static uint32_t Checksum(const volatile StoredRecord* stored)
{
    uint32_t sum = stored->magic;
    const volatile uint32_t* words = (const volatile uint32_t*)&stored->record;
    for (size_t i = 0; i < sizeof(ResetRecord) / sizeof(uint32_t); i++)
    {
        sum ^= words[i] + (uint32_t)i;
    }
    return sum;
}

void RESET_RECORD_Init(void)
{
    s_previous_valid = (s_stored.magic == RESET_RECORD_MAGIC) && (s_stored.check == Checksum(&s_stored));
    if (s_previous_valid)
    {
        memcpy(&s_previous, (const void*)&s_stored.record, sizeof(ResetRecord));
    }

    memset((void*)&s_stored, 0, sizeof(s_stored));
    s_stored.magic = RESET_RECORD_MAGIC;
    s_stored.check = Checksum(&s_stored);
}

void RESET_RECORD_Set(ResetRecordCause cause, uint32_t caller_addr, uint32_t d0, uint32_t d1,
                      uint32_t d2, uint32_t d3)
{
    uint32_t primask = __get_PRIMASK();
    __disable_irq();

    if (s_stored.record.cause == RESET_RECORD_NONE)
    {
        s_stored.record.cause = cause;
        s_stored.record.caller_addr = caller_addr & ~1UL; // Drop the Thumb bit
        s_stored.record.detail[0] = d0;
        s_stored.record.detail[1] = d1;
        s_stored.record.detail[2] = d2;
        s_stored.record.detail[3] = d3;
        s_stored.record.cause_tick = HAL_GetTick();
        s_stored.check = Checksum(&s_stored);
    }

    __set_PRIMASK(primask);
}

void RESET_RECORD_Breadcrumb(uint8_t state)
{
    uint32_t primask = __get_PRIMASK();
    __disable_irq();

    s_stored.record.last_state = state;
    s_stored.record.last_tick = HAL_GetTick();
    s_stored.record.passes++;
    s_stored.check = Checksum(&s_stored);

    __set_PRIMASK(primask);
}

void RESET_RECORD_I2cBegin(ResetRecordI2cOp op, uint16_t dev_addr, uint16_t mem_addr,
                           uint16_t size, uint32_t caller_addr)
{
    uint32_t primask = __get_PRIMASK();
    __disable_irq();

    s_stored.record.i2c_op = (uint8_t)op;
    s_stored.record.i2c_in_isr = (__get_IPSR() != 0U) ? 1U : 0U;
    s_stored.record.i2c_dev = dev_addr;
    s_stored.record.i2c_reg = mem_addr;
    s_stored.record.i2c_size = size;
    s_stored.record.i2c_start_tick = HAL_GetTick();
    s_stored.record.i2c_caller = caller_addr & ~1UL;
    s_stored.check = Checksum(&s_stored);

    __set_PRIMASK(primask);
}

void RESET_RECORD_I2cEnd(uint32_t status, uint32_t error_code)
{
    uint32_t primask = __get_PRIMASK();
    __disable_irq();

    s_stored.record.i2c_op = (uint8_t)RESET_RECORD_I2C_NONE;
    s_stored.record.i2c_transfers++;
    if (status != 0U) // HAL_OK
    {
        s_stored.record.i2c_errors++;
        s_stored.record.i2c_last_error = error_code;
        s_stored.record.i2c_last_error_tick = HAL_GetTick();
    }
    s_stored.check = Checksum(&s_stored);

    __set_PRIMASK(primask);
}

const ResetRecord* RESET_RECORD_GetPrevious(void)
{
    return s_previous_valid ? &s_previous : NULL;
}
