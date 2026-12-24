#if defined(TARGET_JC4880P443C)

#include "../Board.h"
#include "BoardConfig.h"
#include "../ChargerDetection.h"
#include "../../Audio/ES8311.h"
#include <SD_MMC.h>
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
bool hasBattery(void) { return true; }
bool hasSpeaker(void) { return true; }
int getBackButtonPin(void) { return BOOT_BUTTON_PIN; }
const char* getBoardModelName(void) { return "JC4880P443C (4.3\")"; }

// Free for apps: what the 26-pin header carries (28 to 34 and 49 to 52) and the RS485 port (26, 27).
bool isBoardPin(int pin) { return !((pin >= 26 && pin <= 34) || (pin >= 49 && pin <= 52)); }

// ============================================================
// CAPACITIVE TOUCH (GT911)
// ============================================================

// Touch has the second I2C controller to itself. Wire belongs to the JavaScript I2C API, which may
// move it to other pins or shut it down while an app runs.
static GT911 s_touch(Wire1);

// The controller reports in the panel's own portrait frame, the same as display rotation 0.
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
    bool found = s_touch.begin(TOUCH_SDA, TOUCH_SCL);
    Serial.printf("[Board JC4880P443C] Touch GT911 %s\n", found ? "ready" : "NOT FOUND");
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
    Serial.println("[Board JC4880P443C] Initializing Hardware...");
    pinMode(TFT_BL, OUTPUT);
    digitalWrite(TFT_BL, LOW); // dark until there is a picture to show

    pinMode(BOOT_BUTTON_PIN, INPUT_PULLUP);

    // Speaker amplifier off until the codec runs.
    pinMode(AUDIO_AMP_EN_PIN, OUTPUT);
    digitalWrite(AUDIO_AMP_EN_PIN, LOW);
    pinMode(AUDIO_IN_PIN, INPUT); // keeps the supply that this pin shares with the SD card on without a card
    Serial.println("[Board JC4880P443C] Hardware Initialized.");
}

void initDisplay(void) {
    Serial.println("[Board JC4880P443C] Initializing 480x800 DSI Display...");
    if (!tft.init()) Serial.println("[Board JC4880P443C] Display start-up FAILED (no PSRAM for the picture?)");
    tft.setRotation(0);
    tft.fillScreen(TFT_BLACK);
    setBacklight(255);
}

// ============================================================
// SOUND (ES8311 codec and an amplifier)
// ============================================================

// The codec is on the touch controller's I2C bus.
static ES8311 s_codec(Wire1);

SoundPins getSoundPins(void) {
    return {AUDIO_MCLK_PIN, AUDIO_BCLK_PIN, AUDIO_WS_PIN, AUDIO_OUT_PIN, AUDIO_IN_PIN};
}

bool initSound(void) {
    bool started = s_codec.begin();
    Serial.printf("[Board JC4880P443C] Codec ES8311 %s\n", started ? "ready" : "NOT FOUND");
    if (!started) return false;
    digitalWrite(AUDIO_AMP_EN_PIN, HIGH);
    delay(35); // the amplifier's wake-up time: it would swallow a short sound
    return s_codec.setVolume(100); // AudioEngine has the volume control
}

// ============================================================
// SD CARD (SDMMC, 4 bits)
// ============================================================

// The other SDMMC slot is the link to the ESP32-C6, so the pins and the width are always given in full.
static bool mountSD(int frequency) {
    SD_MMC.setPins(SD_CLK_PIN, SD_CMD_PIN, SD_D0_PIN, SD_D1_PIN, SD_D2_PIN, SD_D3_PIN);
    return SD_MMC.begin("/sd", false, false, frequency);
}

fs::FS* initSD(void) {
    if (SD_MMC.cardType() != CARD_NONE) {
        if (SD_MMC.open("/")) return &SD_MMC;
        SD_MMC.end(); // the card was pulled out or replaced
    }

    if (!mountSD(SDMMC_FREQ_HIGHSPEED) && !mountSD(SDMMC_FREQ_DEFAULT)) {
        Serial.println("[Board JC4880P443C] SD card not mounted (no card, or not FAT32).");
        return nullptr;
    }
    if (SD_MMC.cardType() == CARD_NONE) {
        SD_MMC.end();
        return nullptr;
    }

    Serial.printf("[Board JC4880P443C] SD mounted, %llu MB\n", SD_MMC.cardSize() / (1024 * 1024));
    return &SD_MMC;
}

void deinitSD(void) { SD_MMC.end(); }

uint64_t getSDTotalBytes(void) {
    if (SD_MMC.cardType() == CARD_NONE) return 0;
    uint64_t total = SD_MMC.totalBytes();
    return total ? total : SD_MMC.cardSize();
}

uint64_t getSDUsedBytes(void) { return SD_MMC.cardType() == CARD_NONE ? 0 : SD_MMC.usedBytes(); }
bool isSDMounted(void) { return SD_MMC.cardType() != CARD_NONE; }

// ============================================================
// BATTERY
// ============================================================

float getBatteryVoltage(void) {
    // One reading alone is up to 0.1 V off
    uint32_t millivolts = 0;
    for (int i = 0; i < 16; i++) millivolts += analogReadMilliVolts(BAT_ADC_PIN);
    return (millivolts / 16.0f * BAT_ADC_DIVIDER) / 1000.0f;
}

int getBatteryPercent(void) {
    float v = getBatteryVoltage();
    if (v >= 4.2f) return 100;
    if (v <= 3.42f) return 0;
    return constrain((int)((v - 3.42f) / (4.2f - 3.42f) * 100.0f), 0, 100);
}

bool isChargerConnected(void) {
    // The board has no charger status line. A computer is only recognised on the full-speed USB socket: on the
    // other one it counts as a plain charger.
    static ChargerDetection detection;
    return detection.update(getBatteryVoltage());
}

int getEstimatedChargeTimeMins(void) {
    int pct = getBatteryPercent();
    return pct >= 95 ? 15 : (int)((100 - pct) * 1.2f);
}

int getEstimatedDischargeTimeMins(void) { return (int)(getBatteryPercent() * 2.8f); }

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

#endif // TARGET_JC4880P443C
