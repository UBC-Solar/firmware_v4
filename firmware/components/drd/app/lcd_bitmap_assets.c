#include "lcd_bitmap_assets.h"

#include <stddef.h>

#ifdef LOAD_SELECTION_BITMAP
#include "lcd_bitmap_selection.h"
#endif
static const uint8_t test_x_bitmap[8] =
{
    0x81,
    0x42,
    0x24,
    0x18,
    0x18,
    0x24,
    0x42,
    0x81
};

static const LcdBitmapAsset assets[LCD_BITMAP_ASSET_COUNT] =
{
    [LCD_BITMAP_ASSET_TEST_X] =
    {
        .width = 8,
        .height = 8,
        .data = test_x_bitmap
    },

    #ifdef LOAD_SELECTION_BITMAP
    [LCD_BITMAP_ASSET_SELECTION] = {
        .width = LCD_BITMAP_SELECTION_WIDTH,
        .height = LCD_BITMAP_SELECTION_HEIGHT,
        .data = lcd_bitmap_selection
    }
    #endif
};

const LcdBitmapAsset* LcdBitmapGetAsset(LcdBitmapAssetId id)
{
    if (id >= LCD_BITMAP_ASSET_COUNT) {
        return NULL;
    }

    if (!assets[id].data)
    {
        return NULL;
    }

    return &assets[id];
}