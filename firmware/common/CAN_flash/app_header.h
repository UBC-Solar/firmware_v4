#ifndef __APP_HEADER_H__
#define __APP_HEADER_H__

#include "flash_layout.h"

typedef struct
{
    uint32_t ota_flag;
    uint32_t magic;
    uint32_t size;
    uint32_t crc;
    uint32_t version;
} AppHeaderData;



#endif