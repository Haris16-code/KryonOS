#if defined(TARGET_ES3C28P)

#include "../Board.h"
#include "BoardConfig.h"
#include "../common/ChargerDetection.h"
#include "../../Audio/ES8311.h"
#include <SPI.h>
#include <SD.h>
#include <Wire.h>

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
bool hasRGBLED(void) { return true; }
int getBackButtonPin(void) { return BOOT_BUTTON_PIN; }
const char* getBoardModelName(void) { return "ES3C28P (S3 CYD 2.8\")"; }

bool isBoardPin(int pin) {
    switch (pin) {
        case TOUCH_SDA: case TOUCH_SCL: case TOUCH_RST:
        case SD_SCK_PIN: case SD_MISO_PIN: case SD_MOSI_PIN: case SD_CS_PIN:
        case TFT_BL: case RGB_LED_PIN: case BAT_ADC_PIN:
        case BOOT_BUTTON_PIN:
        case 17:          // the touch controller's interrupt output
        case 41: case 48: // SDIO DATA1 and DATA2
        case AUDIO_MCLK_PIN: case AUDIO_BCLK_PIN: case AUDIO_WS_PIN: case AUDIO_OUT_PIN: case AUDIO_IN_PIN:
        case AUDIO_AMP_EN_PIN:
        case 19: case 20: // USB D- and D+
            return true;
        default:
            return false;
    }
}

// ============================================================
// CAPACITIVE TOUCH (FT6336)
// ============================================================

// Touch has the second I2C controller to itself. Wire belongs to the JavaScript I2C API, which may
// move it to other pins or shut it down while an app runs.
static TwoWire &s_touchBus = Wire1;
static bool s_touchFound = false;

static const uint8_t FT6336_REG_TD_STATUS = 0x02; // number of touch points, then the first point

static bool readTouchPoint(uint16_t *x, uint16_t *y) {
    if (!s_touchFound) return false;

    s_touchBus.beginTransmission(TOUCH_FT6336_ADDR);
    s_touchBus.write(FT6336_REG_TD_STATUS);
    if (s_touchBus.endTransmission(false) != 0) return false;

    // TD_STATUS, P1_XH, P1_XL, P1_YH, P1_YL
    uint8_t d[5];
    if (s_touchBus.requestFrom((int)TOUCH_FT6336_ADDR, (int)sizeof(d)) != (int)sizeof(d)) return false;
    for (size_t i = 0; i < sizeof(d); i++) d[i] = s_touchBus.read();

    uint8_t points = d[0] & 0x0F;
    if (points == 0 || points > 2) return false; // the controller tracks two fingers at most

    uint16_t px = ((uint16_t)(d[1] & 0x0F) << 8) | d[2];
    uint16_t py = ((uint16_t)(d[3] & 0x0F) << 8) | d[4];
    if (px >= DISP_HOR_RES || py >= DISP_VER_RES) return false;

    // The controller reports in the panel's own portrait frame, the same as display rotation 0.
    if (x) *x = px;
    if (y) *y = py;
    return true;
}

bool isTouched(void) { return readTouchPoint(nullptr, nullptr); }
bool getTouch(uint16_t *x, uint16_t *y) { return readTouchPoint(x, y); }
bool getTouchRaw(uint16_t *x, uint16_t *y) { return readTouchPoint(x, y); }
void loadTouchCalibration(void) {} // calibrated in the controller

void initTouch(void) {
    if (s_touchFound) return; // TouchDriver::init() runs twice during start-up

    pinMode(TOUCH_RST, OUTPUT);
    digitalWrite(TOUCH_RST, LOW);
    delay(10);
    digitalWrite(TOUCH_RST, HIGH);
    delay(300); // the controller's start-up time after a reset

    s_touchBus.begin(TOUCH_SDA, TOUCH_SCL, 400000);
    s_touchBus.setTimeOut(20);
    s_touchBus.beginTransmission(TOUCH_FT6336_ADDR);
    s_touchFound = (s_touchBus.endTransmission() == 0);
    Serial.printf("[Board ES3C28P] Touch FT6336 %s\n", s_touchFound ? "ready" : "NOT FOUND");
}

// ============================================================
// BACKLIGHT & RGB LED
// ============================================================

static uint8_t s_backlightPercent = 100;

void setBacklight(uint8_t brightness) { analogWrite(TFT_BL, brightness); }

void setBacklightLevel(uint8_t percent) {
    s_backlightPercent = constrain(percent, 0, 100);
    setBacklight((uint8_t)map(s_backlightPercent, 0, 100, 0, 255));
}

uint8_t getBacklightLevel(void) { return s_backlightPercent; }

void setRGBLED(uint8_t red, uint8_t green, uint8_t blue, bool) {
    neopixelWrite(RGB_LED_PIN, red, green, blue);
}

// ============================================================
// HARDWARE LIFECYCLE
// ============================================================

void initHardware(void) {
    Serial.println("[Board ES3C28P] Initializing Hardware...");

    // Speaker amplifier off until the codec runs.
    pinMode(AUDIO_AMP_EN_PIN, OUTPUT);
    digitalWrite(AUDIO_AMP_EN_PIN, HIGH);

    pinMode(TFT_BL, OUTPUT);
    digitalWrite(TFT_BL, HIGH);

    pinMode(BOOT_BUTTON_PIN, INPUT_PULLUP);

    analogReadResolution(12);
    pinMode(BAT_ADC_PIN, INPUT);

    setRGBLED(0, 0, 0, true);
    Serial.println("[Board ES3C28P] Hardware Initialized.");
}

void initDisplay(void) {
    Serial.println("[Board ES3C28P] Initializing ILI9341 Display...");
    tft.init(); // the panel's reset line is the chip's own, so there is no reset pin to drive
    tft.setRotation(0);
    tft.fillScreen(TFT_BLACK);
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
    Serial.printf("[Board ES3C28P] Codec ES8311 %s\n", started ? "ready" : "NOT FOUND");
    if (!started) return false;
    digitalWrite(AUDIO_AMP_EN_PIN, LOW);
    delay(100); // the amplifier's wake-up time: it would swallow a short sound
    // The volume control is in AudioEngine. This is its upper end, 10 dB below what the codec can do: with that
    // the amplifier is too loud for a small speaker next to the user.
    return s_codec.setVolume(80);
}

// ============================================================
// SD CARD (SPI mode)
// ============================================================

static SPIClass s_sdSPI(FSPI); // the display is on the other SPI host (USE_HSPI_PORT)

fs::FS* initSD(void) {
    if (SD.cardType() != CARD_NONE) {
        if (SD.open("/")) return &SD;
        SD.end(); // the card was pulled out or replaced
    }

    s_sdSPI.begin(SD_SCK_PIN, SD_MISO_PIN, SD_MOSI_PIN, SD_CS_PIN);
    if (!SD.begin(SD_CS_PIN, s_sdSPI, 20000000, "/sd") &&
        !SD.begin(SD_CS_PIN, s_sdSPI, 4000000, "/sd")) {
        Serial.println("[Board ES3C28P] SD card not mounted (no card, or not FAT32).");
        return nullptr;
    }
    if (SD.cardType() == CARD_NONE) {
        SD.end();
        return nullptr;
    }

    Serial.printf("[Board ES3C28P] SD mounted, %llu MB\n", SD.cardSize() / (1024 * 1024));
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
    static ChargerDetection detection; // the board has no charger status line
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

#endif // TARGET_ES3C28P
