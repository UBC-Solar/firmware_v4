#ifndef LCD_BITMAP_ASSETS_H
#define LCD_BITMAP_ASSETS_H

#include <stdint.h>

typedef enum
{
    LCD_BITMAP_ASSET_TEST_X = 0,
    LCD_BITMAP_ASSET_SELECTION,
    LCD_BITMAP_ASSET_COUNT
} LcdBitmapAssetId;

typedef struct
{
    uint8_t width;
    uint8_t height;
    const uint8_t* data;
} LcdBitmapAsset;

const LcdBitmapAsset* LcdBitmapGetAsset(LcdBitmapAssetId id);

#endif