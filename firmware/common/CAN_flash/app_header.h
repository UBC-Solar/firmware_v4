#ifndef __APP_HEADER_H__
#define __APP_HEADER_H__

#include <stdint.h>

typedef struct
{
    uint32_t ota_flag;  // Set by Application
    uint32_t magic;     // Set by Application
    uint32_t size;      // Set by CAN
    uint32_t crc;       // Set by CAN 
    uint32_t version;   // SEt by CAN
} AppHeaderData;

#endif