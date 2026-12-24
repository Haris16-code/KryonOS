#ifndef JC8048W550C_BOARD_CONFIG_H
#define JC8048W550C_BOARD_CONFIG_H

#if defined(TARGET_JC8048W550C)

#include <Arduino.h>

// Guition JC8048W550C: ESP32-S3 with a 5" 800x480 RGB panel and capacitive touch.
// Pins are from the vendor's schematic.

// --- Display Resolution (landscape) ---
#ifndef DISP_HOR_RES
#define DISP_HOR_RES 800
#endif
#ifndef DISP_VER_RES
#define DISP_VER_RES 480
#endif

// --- RGB Panel (ST7262) ---
// 16 data lines, blue first: B3-B7, G2-G7, R3-R7
#define LCD_DATA_PINS {8, 3, 46, 9, 1, 5, 6, 7, 15, 16, 4, 45, 48, 47, 21, 14}
#define LCD_DE_PIN 40
#define LCD_VSYNC_PIN 41
#define LCD_HSYNC_PIN 39
#define LCD_PCLK_PIN 42

// Pixel clock. The panel shares the PSRAM's bandwidth with everything else: 16 MHz is 39 frames a second.
#ifndef LCD_PCLK_HZ
#define LCD_PCLK_HZ 16000000
#endif

// --- Backlight (high = on) ---
#ifndef TFT_BL
#define TFT_BL 2
#endif

// --- Capacitive Touch (Goodix GT911, I2C) ---
#ifndef TOUCH_SDA
#define TOUCH_SDA 19
#endif
#ifndef TOUCH_SCL
#define TOUCH_SCL 20
#endif
#ifndef TOUCH_RST
#define TOUCH_RST 38
#endif

// --- SD Card (SPI) ---
#ifndef SD_SCK_PIN
#define SD_SCK_PIN 12
#endif
#ifndef SD_MISO_PIN
#define SD_MISO_PIN 13
#endif
#ifndef SD_MOSI_PIN
#define SD_MOSI_PIN 11
#endif
#ifndef SD_CS_PIN
#define SD_CS_PIN 10
#endif

// --- Sound (an amplifier that takes I2S as it is, always on) ---
#define AUDIO_BCLK_PIN 0  // BOOT button
#define AUDIO_WS_PIN 18
#define AUDIO_OUT_PIN 17

#endif // TARGET_JC8048W550C

#endif // JC8048W550C_BOARD_CONFIG_H
