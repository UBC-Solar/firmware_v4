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

static const uint8_t digit_0_bitmap[5] =
{
    0x3E, 0x51, 0x49, 0x45, 0x3E
};

static const uint8_t digit_1_bitmap[5] =
{
    0x00, 0x42, 0x7F, 0x40, 0x00
};

static const uint8_t digit_2_bitmap[5] =
{
    0x42, 0x61, 0x51, 0x49, 0x46
};

static const uint8_t digit_3_bitmap[5] =
{
    0x41, 0x49, 0x49, 0x49, 0x36
};

static const uint8_t digit_4_bitmap[5] =
{
    0x18, 0x14, 0x12, 0x7F, 0x10
};

static const uint8_t digit_5_bitmap[5] =
{
    0x4F, 0x49, 0x49, 0x49, 0x31
};

static const uint8_t digit_6_bitmap[5] =
{
    0x3E, 0x49, 0x49, 0x49, 0x30
};

static const uint8_t digit_7_bitmap[5] =
{
    0x01, 0x71, 0x09, 0x05, 0x03
};

static const uint8_t digit_8_bitmap[5] =
{
    0x36, 0x49, 0x49, 0x49, 0x36
};

static const uint8_t digit_9_bitmap[5] =
{
    0x06, 0x49, 0x49, 0x49, 0x3E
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
    },
    #endif

    [LCD_BITMAP_ASSET_DIGIT_0] =
    {
        .width = 5,
        .height = 7,
        .data = digit_0_bitmap
    },

    [LCD_BITMAP_ASSET_DIGIT_1] =
    {
        .width = 5,
        .height = 7,
        .data = digit_1_bitmap
    },

    [LCD_BITMAP_ASSET_DIGIT_2] =
    {
        .width = 5,
        .height = 7,
        .data = digit_2_bitmap
    },

    [LCD_BITMAP_ASSET_DIGIT_3] =
    {
        .width = 5,
        .height = 7,
        .data = digit_3_bitmap
    },

    [LCD_BITMAP_ASSET_DIGIT_4] =
    {
        .width = 5,
        .height = 7,
        .data = digit_4_bitmap
    },

    [LCD_BITMAP_ASSET_DIGIT_5] =
    {
        .width = 5,
        .height = 7,
        .data = digit_5_bitmap
    },

    [LCD_BITMAP_ASSET_DIGIT_6] =
    {
        .width = 5,
        .height = 7,
        .data = digit_6_bitmap
    },

    [LCD_BITMAP_ASSET_DIGIT_7] =
    {
        .width = 5,
        .height = 7,
        .data = digit_7_bitmap
    },

    [LCD_BITMAP_ASSET_DIGIT_8] =
    {
        .width = 5,
        .height = 7,
        .data = digit_8_bitmap
    },

    [LCD_BITMAP_ASSET_DIGIT_9] =
    {
        .width = 5,
        .height = 7,
        .data = digit_9_bitmap
    }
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