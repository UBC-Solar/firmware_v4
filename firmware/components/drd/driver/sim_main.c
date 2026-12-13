#include "lcd_app.h"
#include "lcd_bitmap.h"
#include "lcd_bitmap_assets.h"
#include "lcd_driver_sim.h"
#include "lcd_sim_display.h"

#include <SDL.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>

#ifdef LOAD_DRIVE_BITMAP
#include "lcd_bitmap_drive.h"
#define LOADED_BITMAP lcd_bitmap_drive
#elif defined(LOAD_FAULTS_BITMAP)
#include "lcd_bitmap_faults.h"
#define LOADED_BITMAP lcd_bitmap_faults
#elif defined(LOAD_WARNINGS_BITMAP)
#include "lcd_bitmap_warnings.h"
#define LOADED_BITMAP lcd_bitmap_warnings
#elif defined(LOAD_TEMPERATURE_BITMAP)
#include "lcd_bitmap_temp.h"
#define LOADED_BITMAP lcd_bitmap_temp
#elif defined(LOAD_DEBUG_BITMAP)
#include "lcd_bitmap_debug.h"
#define LOADED_BITMAP lcd_bitmap_debug
#endif

enum
{
    EDITOR_WIDTH = LCD_DRIVER_SCREEN_WIDTH,
    EDITOR_HEIGHT = LCD_DRIVER_SCREEN_HEIGHT,
    EDITOR_BYTES_PER_COL = (EDITOR_HEIGHT + 7) / 8,
    EDITOR_BITMAP_SIZE = EDITOR_WIDTH * EDITOR_BYTES_PER_COL,

    EDITOR_PAGE_DRIVE = 1,
    EDITOR_PAGE_FAULTS = 2,
    EDITOR_PAGE_WARNINGS = 3,
    EDITOR_PAGE_TEMP = 4,
    EDITOR_PAGE_DEBUG = 5,

    BITMAP_SPEED_X = 60,
    BITMAP_SPEED_Y = 5,
    BITMAP_SPEED_MAX = 99
};

static void PrintBitmap(const uint8_t* bitmap)
{
    printf("\nconst uint8_t bitmap[%d] =\n{\n", EDITOR_BITMAP_SIZE);

    for (uint16_t i = 0; i < EDITOR_BITMAP_SIZE; i++)
    {
        printf("0x%02X", bitmap[i]);

        if (i < EDITOR_BITMAP_SIZE - 1)
        {
            printf(", ");
        }

        if ((i + 1) % 16 == 0)
        {
            printf("\n");
        }
    }

    printf("};\n\n");
}

static void SaveBitmap(const uint8_t* bitmap, uint8_t page)
{
    const char* path;
    const char* guard;
    const char* name;

    switch (page)
    {
        case EDITOR_PAGE_DRIVE:
            path = "firmware/components/drd/app/lcd_bitmap_drive.h";
            guard = "LCD_BITMAP_DRIVE_H";
            name = "lcd_bitmap_drive";
            break;

        case EDITOR_PAGE_FAULTS:
            path = "firmware/components/drd/app/lcd_bitmap_faults.h";
            guard = "LCD_BITMAP_FAULTS_H";
            name = "lcd_bitmap_faults";
            break;

        case EDITOR_PAGE_WARNINGS:
            path = "firmware/components/drd/app/lcd_bitmap_warnings.h";
            guard = "LCD_BITMAP_WARNINGS_H";
            name = "lcd_bitmap_warnings";
            break;

        case EDITOR_PAGE_TEMP:
            path = "firmware/components/drd/app/lcd_bitmap_temp.h";
            guard = "LCD_BITMAP_TEMP_H";
            name = "lcd_bitmap_temp";
            break;

        case EDITOR_PAGE_DEBUG:
            path = "firmware/components/drd/app/lcd_bitmap_debug.h";
            guard = "LCD_BITMAP_DEBUG_H";
            name = "lcd_bitmap_debug";
            break;

        default:
            printf("Unknown LCD page\n");
            return;
    }

    FILE* file = fopen(path, "w");

    if (!file)
    {
        printf("Failed to save bitmap\n");
        return;
    }

    fprintf(file, "#ifndef %s\n", guard);
    fprintf(file, "#define %s\n\n", guard);
    fprintf(file, "#include <stdint.h>\n\n");

    fprintf(file, "#define LCD_BITMAP_EXPORT_WIDTH %d\n", EDITOR_WIDTH);
    fprintf(file, "#define LCD_BITMAP_EXPORT_HEIGHT %d\n\n", EDITOR_HEIGHT);
    fprintf(file, "static const uint8_t %s[%d] =\n{\n", name, EDITOR_BITMAP_SIZE);

    for (uint16_t i = 0; i < EDITOR_BITMAP_SIZE; i++)
    {
        fprintf(file, "0x%02X", bitmap[i]);

        if (i < EDITOR_BITMAP_SIZE - 1)
        {
            fprintf(file, ", ");
        }

        if ((i + 1) % 16 == 0)
        {
            fprintf(file, "\n");
        }
    }

    fprintf(file, "};\n\n");
    fprintf(file, "#endif\n");

    fclose(file);

    printf("Saved bitmap to %s\n", path);
}

static void SyncEditorFromDisplay(uint8_t pixels[EDITOR_HEIGHT][EDITOR_WIDTH], uint8_t* bitmap)
{
    for (uint8_t y = 0; y < EDITOR_HEIGHT; y++)
    {
        for (uint8_t x = 0; x < EDITOR_WIDTH; x++)
        {
            pixels[y][x] = LcdDriverGetPixel(x, y);
        }
    }

    LcdBitmapEncode(&pixels[0][0], EDITOR_WIDTH, EDITOR_HEIGHT, bitmap);
}

static void LoadDrivePage(void)
{
    uint32_t speed = 42;
    uint32_t soc = 75;
    uint8_t drive_mode = LCD_APP_DRIVE_MODE_ECO;
    DriveStateStates drive_state = FORWARD;

    LcdAppBattFaults batt_faults = {0};
    LcdAppMotorFaults motor_faults = {0};
    LcdAppWarnings warnings = {0};

    LcdDriverChangeScreen();

    LcdAppDisplaySpeedDrivePage(&speed, LCD_APP_KPH);
    LcdAppDisplaySocDrivePage(&soc);
    LcdAppDisplayDriveModeDrivePage(drive_mode);
    LcdAppDisplayDriveStateDrivePage(&drive_state);
    LcdAppDisplayFaultIndicator(&batt_faults, &motor_faults);
    LcdAppDisplayWarningIndicator(&warnings);

    printf("Loaded Drive page\n");
}

static void LoadFaultsPage(void)
{
    LcdAppBattFaults batt_faults = {0};
    LcdAppMotorFaults motor_faults = {0};

    batt_faults.battery_fault = true;
    batt_faults.voltage_high = true;
    batt_faults.overtemp_fault = true;

    LcdDriverChangeScreen();
    LcdAppDisplayFaults(&batt_faults, &motor_faults);

    printf("Loaded Faults page\n");
}

static void LoadWarningsPage(void)
{
    LcdAppWarnings warnings = {0};

    warnings.low_volt_warning = true;
    warnings.high_temp_warning = true;
    warnings.no_ecu_message = true;

    LcdDriverChangeScreen();
    LcdAppDisplayWarnings(&warnings);

    printf("Loaded Warnings page\n");
}

static void LoadTemperaturePage(void)
{
    uint8_t temperatures[8] = {25, 30, 35, 40, 45, 50, 55, 60};

    LcdDriverChangeScreen();

    for (uint8_t i = 0; i < 8; i++)
    {
        LcdAppTemperature temperature_data =
        {
            .temperature = &temperatures[i],
            .temp_label = i
        };

        LcdAppDisplayTemperature(temperature_data);
    }

    printf("Loaded Temperature page\n");
}

static void LoadDebugPage(void)
{
    uint32_t speed = 42;
    uint32_t soc = 75;
    DriveStateStates drive_state = FORWARD;
    int16_t pack_current = 50;
    uint16_t pack_voltage = 48;

    LcdDriverChangeScreen();

    LcdAppDisplaySpeedDebugPage(&speed, LCD_APP_KPH);
    LcdAppDisplaySocDebugPage(&soc);
    LcdAppDisplayDriveStateDebugPage(&drive_state);
    LcdAppDisplayPowerBar(&pack_current, &pack_voltage);

    printf("Loaded Debug page\n");
}

static void SaveSelection(uint8_t pixels[EDITOR_HEIGHT][EDITOR_WIDTH], uint8_t x1, uint8_t y1, uint8_t x2, uint8_t y2)
{
    uint8_t left = x1 < x2 ? x1 : x2;
    uint8_t right = x1 > x2 ? x1 : x2;
    uint8_t top = y1 < y2 ? y1 : y2;
    uint8_t bottom = y1 > y2 ? y1 : y2;

    uint8_t width = right - left + 1;
    uint8_t height = bottom - top + 1;

    uint16_t bitmap_size = width * ((height + 7) / 8);

    static uint8_t selected_pixels[EDITOR_WIDTH * EDITOR_HEIGHT];
    static uint8_t selected_bitmap[EDITOR_BITMAP_SIZE];

    for (uint8_t y = 0; y < height; y++)
    {
        for (uint8_t x = 0; x < width; x++)
        {
            selected_pixels[y * width + x] = pixels[top + y][left + x];
        }
    }

    LcdBitmapEncode(selected_pixels, width, height, selected_bitmap);

    FILE* file = fopen("firmware/components/drd/app/lcd_bitmap_selection.h", "w");

    if (!file)
    {
        printf("Failed to save selected bitmap\n");
        return;
    }

    fprintf(file, "#ifndef LCD_BITMAP_SELECTION_H\n");
    fprintf(file, "#define LCD_BITMAP_SELECTION_H\n\n");
    fprintf(file, "#include <stdint.h>\n\n");

    fprintf(file, "#define LCD_BITMAP_SELECTION_WIDTH %u\n", width);
    fprintf(file, "#define LCD_BITMAP_SELECTION_HEIGHT %u\n", height);
    fprintf(file, "#define LCD_BITMAP_SELECTION_SOURCE_X %u\n", left);
    fprintf(file, "#define LCD_BITMAP_SELECTION_SOURCE_Y %u\n\n", top);

    fprintf(file, "static const uint8_t lcd_bitmap_selection[%u] =\n{\n", bitmap_size);

    for (uint16_t i = 0; i < bitmap_size; i++)
    {
        fprintf(file, "0x%02X", selected_bitmap[i]);

        if (i < bitmap_size - 1)
        {
            fprintf(file, ", ");
        }

        if ((i + 1) % 16 == 0)
        {
            fprintf(file, "\n");
        }
    }

    fprintf(file, "};\n\n");
    fprintf(file, "#endif\n");

    fclose(file);

    printf("Saved %ux%u bitmap from (%u, %u) to (%u, %u)\n",
           width,
           height,
           left,
           top,
           right,
           bottom);
}

static void DrawBitmapSpeed(uint8_t x, uint8_t y, uint8_t speed)
{
    if (speed > BITMAP_SPEED_MAX)
    {
        speed = BITMAP_SPEED_MAX;
    }

    // Clear both digit positions so old pixels do not remain when the speed changes.
    LcdDriverClearBoundingBox(x, y, x + 10, y + 6);

    uint8_t tens = speed / 10;
    uint8_t ones = speed % 10;

    if (speed >= 10)
    {
        LcdBitmapAssetId tens_id = (LcdBitmapAssetId)(LCD_BITMAP_ASSET_DIGIT_0 + tens);
        const LcdBitmapAsset* tens_asset = LcdBitmapGetAsset(tens_id);

        if (!tens_asset)
        {
            return;
        }

        LcdDriverDrawBitmap(x, y, tens_asset->width, tens_asset->height, tens_asset->data);

        x += tens_asset->width + 1;
    }

    LcdBitmapAssetId ones_id = (LcdBitmapAssetId)(LCD_BITMAP_ASSET_DIGIT_0 + ones);
    const LcdBitmapAsset* ones_asset = LcdBitmapGetAsset(ones_id);

    if (!ones_asset)
    {
        return;
    }

    LcdDriverDrawBitmap(x, y, ones_asset->width, ones_asset->height, ones_asset->data);

    LcdDriverRefresh();
}

int main(void)
{
    if (LcdSimDisplayInit() != 0)
    {
        return 1;
    }

    uint8_t pixels[EDITOR_HEIGHT][EDITOR_WIDTH] = {0};
    uint8_t bitmap[EDITOR_BITMAP_SIZE];

    uint8_t current_page = EDITOR_PAGE_DRIVE;
    LcdBitmapAssetId current_asset = LCD_BITMAP_ASSET_TEST_X;
    uint8_t bitmap_speed = 42;

    bool selection_mode = false;
    bool selection_start_set = false;
    bool selection_ready = false;
    bool placement_mode = false;

    uint8_t selection_x1 = 0;
    uint8_t selection_y1 = 0;
    uint8_t selection_x2 = 0;
    uint8_t selection_y2 = 0;

#ifdef LOAD_FAULTS_BITMAP
    current_page = EDITOR_PAGE_FAULTS;
#elif defined(LOAD_WARNINGS_BITMAP)
    current_page = EDITOR_PAGE_WARNINGS;
#elif defined(LOAD_TEMPERATURE_BITMAP)
    current_page = EDITOR_PAGE_TEMP;
#elif defined(LOAD_DEBUG_BITMAP)
    current_page = EDITOR_PAGE_DEBUG;
#endif

#if defined(LOAD_DRIVE_BITMAP) || defined(LOAD_FAULTS_BITMAP) || defined(LOAD_WARNINGS_BITMAP) || defined(LOAD_TEMPERATURE_BITMAP) || defined(LOAD_DEBUG_BITMAP)

    LcdDriverChangeScreen();
    LcdDriverDrawBitmap(0, 0, LCD_BITMAP_EXPORT_WIDTH, LCD_BITMAP_EXPORT_HEIGHT, LOADED_BITMAP);
    LcdDriverRefresh();

#else

    LoadDrivePage();

#endif

    SyncEditorFromDisplay(pixels, bitmap);

    printf("Controls:\n");
    printf("1 = Drive\n");
    printf("2 = Faults\n");
    printf("3 = Warnings\n");
    printf("4 = Temperature\n");
    printf("5 = Debug\n");
    printf("E = Print bitmap\n");
    printf("S = Save bitmap\n");
    printf("C = Select bitmap region\n");
    printf("X = Save selected region\n");
    printf("[ = Previous bitmap asset\n");
    printf("] = Next bitmap asset\n");
    printf("P = Place selected bitmap asset\n");
    printf("V = Draw current bitmap speed (Drive page)\n");
    printf("Up = Increase bitmap speed by 1\n");
    printf("Down = Decrease bitmap speed by 1\n");

    SDL_Event event;
    int running = 1;

    while (running)
    {
        while (SDL_PollEvent(&event))
        {
            if (event.type == SDL_QUIT)
            {
                running = 0;
            }

            if (event.type == SDL_MOUSEBUTTONDOWN &&
                event.button.button == SDL_BUTTON_LEFT)
            {
                uint8_t lcd_x;
                uint8_t lcd_y;

                if (LcdSimDisplayWindowToPixel(
                        event.button.x,
                        event.button.y,
                        &lcd_x,
                        &lcd_y))
                {
                    if (placement_mode)
                    {
                        const LcdBitmapAsset* asset = LcdBitmapGetAsset(current_asset);

                        if (!asset)
                        {
                            printf("Selected bitmap asset is not available\n");
                            placement_mode = false;
                        }
                        else if (lcd_x + asset->width <= EDITOR_WIDTH &&
                                 lcd_y + asset->height <= EDITOR_HEIGHT)
                        {
                            LcdDriverDrawBitmap(lcd_x, lcd_y, asset->width, asset->height, asset->data);
                            LcdDriverRefresh();

                            SyncEditorFromDisplay(pixels, bitmap);

                            printf("Placed bitmap asset %u at (%u, %u)\n",
                                   current_asset,
                                   lcd_x,
                                   lcd_y);

                            placement_mode = false;
                        }
                        else
                        {
                            printf("Bitmap does not fit at (%u, %u)\n",
                                   lcd_x,
                                   lcd_y);
                        }
                    }
                    else if (selection_mode)
                    {
                        if (!selection_start_set)
                        {
                            selection_x1 = lcd_x;
                            selection_y1 = lcd_y;
                            selection_start_set = true;
                            selection_ready = false;

                            printf("Selection start: (%u, %u)\n",
                                   lcd_x,
                                   lcd_y);
                        }
                        else
                        {
                            selection_x2 = lcd_x;
                            selection_y2 = lcd_y;

                            selection_start_set = false;
                            selection_mode = false;
                            selection_ready = true;

                            printf("Selection end: (%u, %u)\n",
                                   lcd_x,
                                   lcd_y);

                            printf("Press X to export selected area\n");
                        }
                    }
                    else
                    {
                        pixels[lcd_y][lcd_x] ^= 1;

                        LcdBitmapEncode(&pixels[0][0], EDITOR_WIDTH, EDITOR_HEIGHT, bitmap);
                        LcdDriverDrawBitmap(0, 0, EDITOR_WIDTH, EDITOR_HEIGHT, bitmap);
                        LcdDriverRefresh();

                        printf("Pixel (%u, %u): %s\n",
                               lcd_x,
                               lcd_y,
                               pixels[lcd_y][lcd_x] ? "ON" : "OFF");
                    }
                }
            }

            if (event.type == SDL_KEYDOWN)
            {
                switch (event.key.keysym.sym)
                {
                    case SDLK_1:
                        current_page = EDITOR_PAGE_DRIVE;
                        LoadDrivePage();
                        SyncEditorFromDisplay(pixels, bitmap);
                        break;

                    case SDLK_2:
                        current_page = EDITOR_PAGE_FAULTS;
                        LoadFaultsPage();
                        SyncEditorFromDisplay(pixels, bitmap);
                        break;

                    case SDLK_3:
                        current_page = EDITOR_PAGE_WARNINGS;
                        LoadWarningsPage();
                        SyncEditorFromDisplay(pixels, bitmap);
                        break;

                    case SDLK_4:
                        current_page = EDITOR_PAGE_TEMP;
                        LoadTemperaturePage();
                        SyncEditorFromDisplay(pixels, bitmap);
                        break;

                    case SDLK_5:
                        current_page = EDITOR_PAGE_DEBUG;
                        LoadDebugPage();
                        SyncEditorFromDisplay(pixels, bitmap);
                        break;

                    case SDLK_e:
                        LcdBitmapEncode(&pixels[0][0], EDITOR_WIDTH, EDITOR_HEIGHT, bitmap);
                        PrintBitmap(bitmap);
                        break;

                    case SDLK_s:
                        LcdBitmapEncode(&pixels[0][0], EDITOR_WIDTH, EDITOR_HEIGHT, bitmap);
                        SaveBitmap(bitmap, current_page);
                        break;

                    case SDLK_c:
                        selection_mode = true;
                        placement_mode = false;
                        selection_start_set = false;
                        selection_ready = false;

                        printf("Selection mode: click two corners\n");
                        break;

                    case SDLK_x:
                        if (selection_ready)
                        {
                            SaveSelection(
                                pixels,
                                selection_x1,
                                selection_y1,
                                selection_x2,
                                selection_y2);
                        }
                        else
                        {
                            printf("No selection available. Press C and select two corners first.\n");
                        }
                        break;

                    case SDLK_LEFTBRACKET:
                        if (current_asset == 0)
                        {
                            current_asset = LCD_BITMAP_ASSET_COUNT - 1;
                        }
                        else
                        {
                            current_asset--;
                        }

                        printf("Selected bitmap asset: %u\n", current_asset);
                        break;

                    case SDLK_RIGHTBRACKET:
                        current_asset++;

                        if (current_asset >= LCD_BITMAP_ASSET_COUNT)
                        {
                            current_asset = 0;
                        }

                        printf("Selected bitmap asset: %u\n", current_asset);
                        break;

                    case SDLK_p:
                        placement_mode = true;
                        selection_mode = false;

                        printf("Placement mode: click where bitmap asset %u should be drawn\n",
                               current_asset);
                        break;

                    case SDLK_v:
                    case SDLK_UP:
                    case SDLK_DOWN:
                        // Only draw the speed on the Drive page.
                        if (current_page != EDITOR_PAGE_DRIVE)
                        {
                            break;
                        }

                        // Keep the simulated speed between 0 and 99.
                        if (event.key.keysym.sym == SDLK_UP &&
                            bitmap_speed < BITMAP_SPEED_MAX)
                        {
                            bitmap_speed++;
                        }
                        else if (event.key.keysym.sym == SDLK_DOWN &&
                                 bitmap_speed > 0)
                        {
                            bitmap_speed--;
                        }

                        // V redraws the current speed without changing its value.
                        DrawBitmapSpeed(BITMAP_SPEED_X, BITMAP_SPEED_Y, bitmap_speed);

                        // Keep the editor's pixel array and export bitmap in sync.
                        SyncEditorFromDisplay(pixels, bitmap);

                        printf("Drew bitmap speed: %u\n", (unsigned int)bitmap_speed);
                        break;

                    default:
                        break;
                }
            }
        }

        SDL_Delay(10);
    }

    LcdSimDisplayShutdown();

    return 0;
}