#if defined(TARGET_CYD)

#include "../Board.h"
#include "BoardConfig.h"
#include <SPI.h>
#include <SD.h>
#include "FileSystem/FileSystem.h"

#if !defined(TARGET_CYD_35C)
#include <XPT2046_Bitbang.h>

uint16_t TOUCH_X_MIN_VAL = 355;
uint16_t TOUCH_X_MAX_VAL = 3800;
uint16_t TOUCH_Y_MIN_VAL = 390;
uint16_t TOUCH_Y_MAX_VAL = 3600;

XPT2046_Bitbang touchscreen(TOUCHSCREEN_MOSI_PIN, TOUCHSCREEN_MISO_PIN, TOUCHSCREEN_SCLK_PIN, TOUCHSCREEN_CS_PIN);
#else
#include <Wire.h>
static uint8_t  s_gt911_addr = TOUCH_GT911_ADDR;
static bool     s_gt911_found = false;
static bool     s_gt911_active = false;
static uint16_t s_gt911_x = 0;
static uint16_t s_gt911_y = 0;
static uint32_t s_gt911_last_ms = 0;
static const uint32_t GT911_HOLD_MS = 80;

static bool gt911_write_reg(uint16_t reg, uint8_t val) {
    Wire.beginTransmission(s_gt911_addr);
    Wire.write((uint8_t)(reg >> 8));
    Wire.write((uint8_t)(reg & 0xFF));
    Wire.write(val);
    return (Wire.endTransmission() == 0);
}

static bool gt911_poll(uint16_t *x, uint16_t *y) {
    if (!s_gt911_found) return false;

    uint32_t now = millis();
    Wire.beginTransmission(s_gt911_addr);
    Wire.write(0x81);
    Wire.write(0x4E);
    if (Wire.endTransmission() != 0) {
        if (s_gt911_active && (now - s_gt911_last_ms) > GT911_HOLD_MS) {
            s_gt911_active = false;
        }
        if (!s_gt911_active) return false;
        if (x) *x = s_gt911_x;
        if (y) *y = s_gt911_y;
        return true;
    }

    Wire.requestFrom((uint8_t)s_gt911_addr, (uint8_t)1);
    if (!Wire.available()) {
        if (s_gt911_active && (now - s_gt911_last_ms) > GT911_HOLD_MS) {
            s_gt911_active = false;
        }
        if (!s_gt911_active) return false;
        if (x) *x = s_gt911_x;
        if (y) *y = s_gt911_y;
        return true;
    }

    uint8_t status = Wire.read();
    if (status != 0xFF && (status & 0x80)) {
        uint8_t points = status & 0x0F;
        if (points > 0 && points <= 5) {
            Wire.beginTransmission(s_gt911_addr);
            Wire.write(0x81);
            Wire.write(0x50);
            if (Wire.endTransmission() == 0 && Wire.requestFrom((uint8_t)s_gt911_addr, (uint8_t)4) >= 4) {
                uint8_t x_lo = Wire.read();
                uint8_t x_hi = Wire.read();
                uint8_t y_lo = Wire.read();
                uint8_t y_hi = Wire.read();
                uint16_t rx = (uint16_t)x_lo | ((uint16_t)x_hi << 8);
                uint16_t ry = (uint16_t)y_lo | ((uint16_t)y_hi << 8);
                if (rx < DISP_HOR_RES && ry < DISP_VER_RES) {
                    s_gt911_x = rx;
                    s_gt911_y = ry;
                    s_gt911_active = true;
                    s_gt911_last_ms = now;
                }
            }
        } else {
            s_gt911_active = false;
        }
        gt911_write_reg(0x814E, 0x00);
    } else if (s_gt911_active && (now - s_gt911_last_ms) > GT911_HOLD_MS) {
        s_gt911_active = false;
    }

    if (!s_gt911_active) return false;
    if (x) *x = s_gt911_x;
    if (y) *y = s_gt911_y;
    return true;
}
#endif

// Globally accessible TFT_eSPI driver instance
TFT_eSPI tft = TFT_eSPI();

// Dedicated SPI instance for SD Card
static SPIClass cydSdSPI(VSPI);

// --- Board Input Capabilities ---
bool hasTouch(void) { return true; }
bool hasKeyboard(void) { return false; }
bool hasBattery(void) { return false; }
#if defined(TARGET_CYD_35C)
const char* getBoardModelName(void) { return "ESP32-3248S035C"; }
#endif

// --- Direct Touch Read Interface ---

bool isTouched(void) {
#if defined(TARGET_CYD_35C)
    uint16_t x, y;
    return gt911_poll(&x, &y);
#else
    return touchscreen.getTouch().zRaw > 150;
#endif
}

bool getTouchRaw(uint16_t *x, uint16_t *y) {
#if defined(TARGET_CYD_35C)
    return gt911_poll(x, y);
#else
    if (isTouched()) {
        TouchPoint touch = touchscreen.getTouch();
        *x = (uint16_t)touch.xRaw;
        *y = (uint16_t)touch.yRaw;
        return true;
    }
    return false;
#endif
}

bool getTouch(uint16_t *x, uint16_t *y) {
#if defined(TARGET_CYD_35C)
    return gt911_poll(x, y);
#else
    if (isTouched()) {
        TouchPoint touch = touchscreen.getTouch();

        int16_t mapped_x = map(touch.yRaw, TOUCH_Y_MAX_VAL, TOUCH_Y_MIN_VAL, 0, DISP_HOR_RES - 1);
        int16_t mapped_y = map(touch.xRaw, TOUCH_X_MIN_VAL, TOUCH_X_MAX_VAL, 0, DISP_VER_RES - 1);

        *x = (uint16_t)constrain(mapped_x, 0, DISP_HOR_RES - 1);
        *y = (uint16_t)constrain(mapped_y, 0, DISP_VER_RES - 1);

        return true;
    }
    return false;
#endif
}

// Load calibration from filesystem
void loadTouchCalibration(void) {
#if !defined(TARGET_CYD_35C)
    uint16_t calData[4];
    if (FileSystem::readCalData(calData)) {
        TOUCH_X_MIN_VAL = calData[0];
        TOUCH_X_MAX_VAL = calData[1];
        TOUCH_Y_MIN_VAL = calData[2];
        TOUCH_Y_MAX_VAL = calData[3];
    }
#endif
}

// --- Hardware Controls ---

void setBacklight(uint8_t brightness) {
#if defined(TFT_BL)
    analogWrite(TFT_BL, brightness);
#endif
}

static uint8_t s_cyd_bl = 100;

void setBacklightLevel(uint8_t percent) {
    s_cyd_bl = constrain(percent, 0, 100);
    setBacklight((uint8_t)map(s_cyd_bl, 0, 100, 0, 255));
}

uint8_t getBacklightLevel(void) {
    return s_cyd_bl;
}

void setKeyboardBacklight(bool enable) { (void)enable; }
void setKeyboardBacklightLevel(uint8_t percent) { (void)percent; }
uint8_t getKeyboardBacklightLevel(void) { return 0; }

void setRGBLED(uint8_t red, uint8_t green, uint8_t blue, bool true_color) {
#if defined(CYD_LED_RED) && defined(CYD_LED_GREEN) && defined(CYD_LED_BLUE)
    pinMode(CYD_LED_RED, OUTPUT);
    pinMode(CYD_LED_GREEN, OUTPUT);
    pinMode(CYD_LED_BLUE, OUTPUT);

    // Common anode vs common cathode handling
    if (true_color) {
        analogWrite(CYD_LED_RED, 255 - red);
        analogWrite(CYD_LED_GREEN, 255 - green);
        analogWrite(CYD_LED_BLUE, 255 - blue);
    } else {
        analogWrite(CYD_LED_RED, red);
        analogWrite(CYD_LED_GREEN, green);
        analogWrite(CYD_LED_BLUE, blue);
    }
#endif
}

// --- Hardware Lifecycle ---

void initHardware(void) {
#if defined(TARGET_CYD_35C)
    Serial.println("[Board CYD-35C] Initializing Pins & Hardware...");
#else
    Serial.println("[Board CYD] Initializing Pins & Hardware...");
#endif

#if defined(TFT_CS)
    pinMode(TFT_CS, OUTPUT);
    digitalWrite(TFT_CS, HIGH);
#endif

#if defined(TFT_BL)
    pinMode(TFT_BL, OUTPUT);
    digitalWrite(TFT_BL, HIGH);
#endif

#if defined(TARGET_CYD_35C)
    Serial.println("[Board CYD-35C] Hardware initialized successfully.");
#else
    Serial.println("[Board CYD] Hardware initialized successfully.");
#endif
}

void initDisplay(void) {
#if defined(TARGET_CYD_35C)
    Serial.println("[Board CYD-35C] Initializing ST7796 display via TFT_eSPI...");
#else
    Serial.println("[Board CYD] Initializing display via TFT_eSPI...");
#endif
    tft.init();
    tft.setRotation(0);
    tft.fillScreen(TFT_BLACK);
}

void initTouch(void) {
#if defined(TARGET_CYD_35C)
    Serial.println("[Board CYD-35C] Initializing GT911 Capacitive Touch...");
#if defined(TOUCH_GT911_RST) && (TOUCH_GT911_RST >= 0)
    pinMode(TOUCH_GT911_RST, OUTPUT);
    digitalWrite(TOUCH_GT911_RST, LOW);
#endif
#if defined(TOUCH_GT911_INT) && (TOUCH_GT911_INT >= 0)
    pinMode(TOUCH_GT911_INT, OUTPUT);
    digitalWrite(TOUCH_GT911_INT, LOW);
#endif
    delay(10);
#if defined(TOUCH_GT911_RST) && (TOUCH_GT911_RST >= 0)
    digitalWrite(TOUCH_GT911_RST, HIGH);
#endif
    delay(50);
#if defined(TOUCH_GT911_INT) && (TOUCH_GT911_INT >= 0)
    pinMode(TOUCH_GT911_INT, INPUT);
#endif

#if defined(TOUCH_GT911_SDA) && defined(TOUCH_GT911_SCL)
    Wire.begin(TOUCH_GT911_SDA, TOUCH_GT911_SCL);
#else
    Wire.begin();
#endif
    Wire.setClock(400000);
    Wire.setTimeOut(20);

    Wire.beginTransmission(TOUCH_GT911_ADDR);
    if (Wire.endTransmission() == 0) {
        s_gt911_addr = TOUCH_GT911_ADDR;
        s_gt911_found = true;
    } else {
        Wire.beginTransmission(TOUCH_GT911_ADDR_ALT);
        if (Wire.endTransmission() == 0) {
            s_gt911_addr = TOUCH_GT911_ADDR_ALT;
            s_gt911_found = true;
        } else {
            s_gt911_addr = TOUCH_GT911_ADDR;
            s_gt911_found = false;
        }
    }
    s_gt911_active = false;
    if (s_gt911_found) {
        gt911_write_reg(0x814E, 0x00);
    }
    Serial.printf("[Board CYD-35C] GT911 %s (addr 0x%02X)\n",
                  s_gt911_found ? "ready" : "NOT FOUND", s_gt911_addr);
#else
    Serial.println("[Board CYD] Initializing Touch XPT2046...");
    touchscreen.begin();
    loadTouchCalibration();
    Serial.println("[Board CYD] Touch XPT2046 ready!");
#endif
}

// --- SD Card Management (SPI) ---

fs::FS* initSD(void) {
    if (SD.cardType() != CARD_NONE) {
        return &SD;
    }

    Serial.println("[Board CYD] Initializing SD Card (SPI)...");
#if defined(TARGET_CYD_35C)
    cydSdSPI.end();
    cydSdSPI.begin(SD_SCK_PIN, SD_MISO_PIN, SD_MOSI_PIN, SD_CS_PIN);

    if (!SD.begin(SD_CS_PIN, cydSdSPI, 4000000, "/sd")) {
        Serial.println("[Board CYD-35C] SD.begin failed at 4MHz. Retrying at 1MHz...");
        SD.end();
        if (!SD.begin(SD_CS_PIN, cydSdSPI, 1000000, "/sd")) {
            Serial.println("[Board CYD-35C] Failed to mount SD. Check wiring, physical contact, and FAT32 format.");
            return nullptr;
        }
    }

    uint8_t cardType = SD.cardType();
    if (cardType == CARD_NONE) {
        Serial.println("[Board CYD-35C] No SD card detected (CARD_NONE).");
        SD.end();
        return nullptr;
    }
#else
    cydSdSPI.begin(SD_SCK_PIN, SD_MISO_PIN, SD_MOSI_PIN, SD_CS_PIN);

    if (!SD.begin(SD_CS_PIN, cydSdSPI, 20000000, "/sd")) {
        Serial.println("[Board CYD] Failed to mount SD. Check wiring and FAT32 format.");
        return nullptr;
    }

    uint8_t cardType = SD.cardType();
    if (cardType == CARD_NONE) {
        Serial.println("[Board CYD] No SD card detected.");
        return nullptr;
    }
#endif

    Serial.printf("[Board CYD] SD Mounted successfully. Size: %llu MB\n", SD.cardSize() / (1024 * 1024));
    return &SD;
}

void deinitSD(void) {
    if (SD.cardType() != CARD_NONE) {
        SD.end();
        Serial.println("[Board CYD] SD Card unmounted.");
    }
}

uint64_t getSDTotalBytes(void) {
    if (SD.cardType() == CARD_NONE) return 0;
    uint64_t total = SD.totalBytes();
    if (total == 0) total = SD.cardSize();
    return total;
}

uint64_t getSDUsedBytes(void) {
    if (SD.cardType() == CARD_NONE) return 0;
    return SD.usedBytes();
}

bool isSDMounted(void) {
    return SD.cardType() != CARD_NONE;
}

// --- Keyboard & Battery Dummies for Touch-only CYD ---

BoardKey getKeyInput(void) { return BOARD_KEY_NONE; }
void updateModifiers(BoardKey) {}
void clearModifiers(void) {}
char keyToChar(BoardKey) { return '\0'; }
bool isShiftActive(void) { return false; }
bool isFnActive(void) { return false; }
float getBatteryVoltage(void) { return 0.0f; }
int getBatteryPercent(void) { return 0; }
bool isChargerConnected(void) { return false; }
int getEstimatedChargeTimeMins(void) { return 0; }
int getEstimatedDischargeTimeMins(void) { return 0; }

#endif // TARGET_CYD