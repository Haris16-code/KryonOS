#ifndef JC4880P443C_BOARD_CONFIG_H
#define JC4880P443C_BOARD_CONFIG_H

#if defined(TARGET_JC4880P443C)

#include <Arduino.h>

// Guition JC4880P443C: ESP32-P4 with a 4.3" 480x800 MIPI-DSI panel, capacitive touch and an ESP32-C6.
// Pins are from the vendor's schematic.

// --- Display Resolution (portrait) ---
#ifndef DISP_HOR_RES
#define DISP_HOR_RES 480
#endif
#ifndef DISP_VER_RES
#define DISP_VER_RES 800
#endif

// --- MIPI-DSI Panel (ST7701S, two lanes) ---
#define LCD_RST_PIN 5
#define LCD_PCLK_MHZ 34    // 60 frames a second
#define LCD_LANE_MBPS 500
#define LCD_PHY_LDO 3      // the chip's own regulator that feeds the DSI lanes, at 2.5 V

// --- Backlight (high = on) ---
#ifndef TFT_BL
#define TFT_BL 23
#endif

// --- Capacitive Touch (Goodix GT911, I2C). Its reset and interrupt lines are not needed. ---
#ifndef TOUCH_SDA
#define TOUCH_SDA 7
#endif
#ifndef TOUCH_SCL
#define TOUCH_SCL 8
#endif

// --- SD Card (SDMMC slot 0, 4 bits) ---
#define SD_CLK_PIN 43
#define SD_CMD_PIN 44
#define SD_D0_PIN 39
#define SD_D1_PIN 40
#define SD_D2_PIN 41
#define SD_D3_PIN 42

// --- Sound (ES8311 codec on the touch controller's I2C bus, and an amplifier) ---
#define AUDIO_MCLK_PIN 13
#define AUDIO_BCLK_PIN 12
#define AUDIO_WS_PIN 10
#define AUDIO_OUT_PIN 9     // to the codec
#define AUDIO_IN_PIN 48     // from the codec: the microphone
#define AUDIO_AMP_EN_PIN 11 // high = on

// --- Battery (68K / 100K divider) ---
#define BAT_ADC_PIN 53
#define BAT_ADC_DIVIDER 1.68f

// --- BOOT button, also on the 26-pin header ---
#define BOOT_BUTTON_PIN 35

#endif // TARGET_JC4880P443C

#endif // JC4880P443C_BOARD_CONFIG_H
