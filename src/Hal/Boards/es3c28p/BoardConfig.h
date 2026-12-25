#ifndef ES3C28P_BOARD_CONFIG_H
#define ES3C28P_BOARD_CONFIG_H

#if defined(TARGET_ES3C28P)

#include <Arduino.h>

// LCDwiki ES3C28P: the 2.8" ESP32-S3 "Cheap Yellow Display" with capacitive touch.
// Pins are from the vendor's ES3C28P/ES3N28P specification, section 4.2.

// --- Display Resolution (portrait) ---
#ifndef DISP_HOR_RES
#define DISP_HOR_RES 240
#endif
#ifndef DISP_VER_RES
#define DISP_VER_RES 320
#endif

// --- Backlight (high = on) ---
#ifndef TFT_BL
#define TFT_BL 45
#endif

// --- Capacitive Touch (FocalTech FT6336, I2C) ---
// The bus is shared with the ES8311 audio codec and the I2C socket.
#ifndef TOUCH_SDA
#define TOUCH_SDA 16
#endif
#ifndef TOUCH_SCL
#define TOUCH_SCL 15
#endif
#ifndef TOUCH_RST
#define TOUCH_RST 18 // low = reset
#endif
#ifndef TOUCH_FT6336_ADDR
#define TOUCH_FT6336_ADDR 0x38
#endif

// --- SD Card ---
// The slot is wired for 4-bit SDIO with a pull-up on every line, so it also answers in SPI mode.
#ifndef SD_SCK_PIN
#define SD_SCK_PIN 38  // SDIO CLK
#endif
#ifndef SD_MISO_PIN
#define SD_MISO_PIN 39 // SDIO DATA0
#endif
#ifndef SD_MOSI_PIN
#define SD_MOSI_PIN 40 // SDIO CMD
#endif
#ifndef SD_CS_PIN
#define SD_CS_PIN 47   // SDIO DATA3
#endif

// --- RGB LED (one WS2812) ---
#ifndef RGB_LED_PIN
#define RGB_LED_PIN 42
#endif

// --- BOOT button ---
#define BOOT_BUTTON_PIN 0

// --- Battery ADC (the cell through a 1:2 divider) ---
#ifndef BAT_ADC_PIN
#define BAT_ADC_PIN 9
#endif
#ifndef BAT_ADC_DIVIDER
#define BAT_ADC_DIVIDER 2.0f
#endif

// --- Sound (ES8311 codec on the touch controller's I2C bus, and an amplifier) ---
#define AUDIO_MCLK_PIN 4
#define AUDIO_BCLK_PIN 5
#define AUDIO_WS_PIN 7
#define AUDIO_OUT_PIN 8    // to the codec
#define AUDIO_IN_PIN 6     // from the codec: the microphone
#ifndef AUDIO_AMP_EN_PIN
#define AUDIO_AMP_EN_PIN 1 // low = on
#endif

#endif // TARGET_ES3C28P

#endif // ES3C28P_BOARD_CONFIG_H
