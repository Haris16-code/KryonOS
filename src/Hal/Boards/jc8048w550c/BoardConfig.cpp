#if defined(TARGET_JC8048W550C)

#include "../Board.h"
#include "BoardConfig.h"
#include <SPI.h>
#include <SD.h>
#include <Wire.h>
#include "../../Touch/GT911.h"

// ============================================================
// DISPLAY INSTANCE
// ============================================================

TFT_eSPI tft = TFT_eSPI();

// ============================================================
// BOARD CAPABILITIES
// ============================================================

bool hasTouch(void) { return true; }
bool hasKeyboard(void) { return false; }
bool hasBattery(void) { return false; }
bool hasSpeaker(void) { return true; }
const char* getBoardModelName(void) { return "JC8048W550C (5.0\")"; }

// Nothing is left for apps: the panel takes most of the pins, and 0, 17 and 18, which are on the connectors
// too, carry the sound.
bool isBoardPin(int) { return true; }

// ============================================================
// CAPACITIVE TOUCH (GT911)
// ============================================================

// Touch has the second I2C controller to itself. Wire belongs to the JavaScript I2C API, which may
// move it to other pins or shut it down while an app runs.
static GT911 s_touch(Wire1);

// The controller reports in the panel's own landscape frame, the same as display rotation 0.
static bool readTouchPoint(uint16_t *x, uint16_t *y) {
    uint16_t px = 0, py = 0;
    if (!s_touch.read(&px, &py)) return false;
    if (px >= DISP_HOR_RES || py >= DISP_VER_RES) return false;
    if (x) *x = px;
    if (y) *y = py;
    return true;
}

bool isTouched(void) { return readTouchPoint(nullptr, nullptr); }
bool getTouch(uint16_t *x, uint16_t *y) { return readTouchPoint(x, y); }
bool getTouchRaw(uint16_t *x, uint16_t *y) { return readTouchPoint(x, y); }
void loadTouchCalibration(void) {} // calibrated in the controller

void initTouch(void) {
    if (s_touch.found()) return; // TouchDriver::init() runs twice during start-up
    bool found = s_touch.begin(TOUCH_SDA, TOUCH_SCL, TOUCH_RST);
    Serial.printf("[Board JC8048W550C] Touch GT911 %s\n", found ? "ready" : "NOT FOUND");
}

// ============================================================
// BACKLIGHT
// ============================================================

static uint8_t s_backlightPercent = 100;

void setBacklight(uint8_t brightness) { analogWrite(TFT_BL, brightness); }

void setBacklightLevel(uint8_t percent) {
    s_backlightPercent = constrain(percent, 0, 100);
    setBacklight((uint8_t)map(s_backlightPercent, 0, 100, 0, 255));
}

uint8_t getBacklightLevel(void) { return s_backlightPercent; }

void setRGBLED(uint8_t, uint8_t, uint8_t, bool) {} // none on this board

// ============================================================
// HARDWARE LIFECYCLE
// ============================================================

void initHardware(void) {
    Serial.println("[Board JC8048W550C] Initializing Hardware...");
    pinMode(TFT_BL, OUTPUT);
    digitalWrite(TFT_BL, LOW); // dark until there is a picture to show
    Serial.println("[Board JC8048W550C] Hardware Initialized.");
}

void initDisplay(void) {
    Serial.println("[Board JC8048W550C] Initializing 800x480 RGB Display...");
    if (!tft.init()) Serial.println("[Board JC8048W550C] Display start-up FAILED (no PSRAM for the picture?)");
    tft.setRotation(0);
    tft.fillScreen(TFT_BLACK);
    setBacklight(255);
}

// ============================================================
// SOUND (amplifier on I2S)
// ============================================================

SoundPins getSoundPins(void) { return {-1, AUDIO_BCLK_PIN, AUDIO_WS_PIN, AUDIO_OUT_PIN, -1}; }

bool initSound(void) {
    // The BOOT button connects the bit clock to ground while it is pressed: drive it no harder than needed
    gpio_set_drive_capability((gpio_num_t)AUDIO_BCLK_PIN, GPIO_DRIVE_CAP_0);
    return true;
}

// ============================================================
// SD CARD (SPI mode)
// ============================================================

static SPIClass s_sdSPI(FSPI);

fs::FS* initSD(void) {
    if (SD.cardType() != CARD_NONE) {
        if (SD.open("/")) return &SD;
        SD.end(); // the card was pulled out or replaced
    }

    s_sdSPI.begin(SD_SCK_PIN, SD_MISO_PIN, SD_MOSI_PIN, SD_CS_PIN);
    if (!SD.begin(SD_CS_PIN, s_sdSPI, 20000000, "/sd") &&
        !SD.begin(SD_CS_PIN, s_sdSPI, 4000000, "/sd")) {
        Serial.println("[Board JC8048W550C] SD card not mounted (no card, or not FAT32).");
        return nullptr;
    }
    if (SD.cardType() == CARD_NONE) {
        SD.end();
        return nullptr;
    }

    Serial.printf("[Board JC8048W550C] SD mounted, %llu MB\n", SD.cardSize() / (1024 * 1024));
    return &SD;
}

void deinitSD(void) { SD.end(); }

uint64_t getSDTotalBytes(void) {
    if (SD.cardType() == CARD_NONE) return 0;
    uint64_t total = SD.totalBytes();
    return total ? total : SD.cardSize();
}

uint64_t getSDUsedBytes(void) { return SD.cardType() == CARD_NONE ? 0 : SD.usedBytes(); }
bool isSDMounted(void) { return SD.cardType() != CARD_NONE; }

// ============================================================
// BATTERY
// ============================================================

// The board can run from a cell, but its voltage does not reach a pin that is free for it.
float getBatteryVoltage(void) { return 0.0f; }
int getBatteryPercent(void) { return 0; }
bool isChargerConnected(void) { return false; }
int getEstimatedChargeTimeMins(void) { return 0; }
int getEstimatedDischargeTimeMins(void) { return 0; }

// ============================================================
// KEYBOARD (none on this board)
// ============================================================

BoardKey getKeyInput(void) { return BOARD_KEY_NONE; }
void updateModifiers(BoardKey) {}
void clearModifiers(void) {}
char keyToChar(BoardKey) { return '\0'; }
bool isShiftActive(void) { return false; }
bool isFnActive(void) { return false; }
void setKeyboardBacklight(bool) {}
void setKeyboardBacklightLevel(uint8_t) {}
uint8_t getKeyboardBacklightLevel(void) { return 0; }

#endif // TARGET_JC8048W550C
