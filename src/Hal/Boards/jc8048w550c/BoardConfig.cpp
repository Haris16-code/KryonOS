#if defined(TARGET_JC8048W550C)

#include "../Board.h"
#include "BoardConfig.h"
#include <SPI.h>
#include <SD.h>
#include <Wire.h>
#include "../../Audio/AudioEngine.h"
#include "../../Touch/GT911.h"
#include "../common/ChargerDetection.h"
#include <esp_adc_cal.h>
#include <esp_rom_gpio.h>
#include <soc/gpio_sig_map.h>

// ============================================================
// DISPLAY INSTANCE
// ============================================================

TFT_eSPI tft = TFT_eSPI();

// ============================================================
// BOARD CAPABILITIES
// ============================================================

bool hasTouch(void) { return true; }
bool hasKeyboard(void) { return false; }
static bool s_batteryLinked = false; // see findBattery()
bool hasBattery(void) { return s_batteryLinked; }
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

static uint32_t readBatteryPin() { // in millivolts, 0 if Wi-Fi has the ADC
    static esp_adc_cal_characteristics_t calibration;
    static bool calibrated = false;
    if (!calibrated) {
        esp_adc_cal_characterize(ADC_UNIT_2, ADC_ATTEN_DB_12, ADC_WIDTH_BIT_12, 1100, &calibration);
        calibrated = true;
    }
    const uint16_t raw = analogRead(BAT_ADC_PIN);
    return raw > 4095 ? 0 : esp_adc_cal_raw_to_voltage(raw, &calibration); // which stops the system for a wrong number
}

// The divider for the battery voltage ends at the link R31, which the board is sold without. With a drop of solder
// there it reaches the pin of the sound data. Without it, the pin keeps the low level that it is given here.
static void findBattery() {
    pinMode(BAT_ADC_PIN, OUTPUT);
    digitalWrite(BAT_ADC_PIN, LOW);
    delay(2);
    pinMode(BAT_ADC_PIN, INPUT);
    delay(2);
    s_batteryLinked = readBatteryPin() > 1000;
    pinMode(BAT_ADC_PIN, OUTPUT); // or the pin would stay with the ADC, and the board without sound
    Serial.printf("[Board JC8048W550C] Battery voltage %s\n", s_batteryLinked ? "can be measured" : "not linked (R31)");
}

void initHardware(void) {
    Serial.println("[Board JC8048W550C] Initializing Hardware...");
    pinMode(TFT_BL, OUTPUT);
    digitalWrite(TFT_BL, LOW); // dark until there is a picture to show
    findBattery();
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

static bool s_soundRuns = false;

SoundPins getSoundPins(void) { return {-1, AUDIO_BCLK_PIN, AUDIO_WS_PIN, AUDIO_OUT_PIN, -1}; }

bool initSound(void) {
    // The BOOT button connects the bit clock to ground while it is pressed: drive it no harder than needed
    gpio_set_drive_capability((gpio_num_t)AUDIO_BCLK_PIN, GPIO_DRIVE_CAP_0);
    s_soundRuns = true;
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

float getBatteryVoltage(void) {
    static float volts = 0;
    static uint32_t readAt = 0;
    if (!s_batteryLinked) return 0;
    const bool pinInUse = AudioEngine::isPlaying() && !AudioEngine::isPaused();
    if (volts > 0 && (pinInUse || millis() - readAt < 5000)) return volts;

    uint32_t millivolts = 0;
    int readings = 0;
    for (int i = 0; i < 16; i++) {
        const uint32_t reading = readBatteryPin();
        if (reading == 0) continue;
        millivolts += reading;
        readings++;
    }
    if (s_soundRuns) { // the pin goes back to the sound data
        pinMode(BAT_ADC_PIN, OUTPUT);
        esp_rom_gpio_connect_out_signal(BAT_ADC_PIN, I2S0O_SD_OUT_IDX, false, false);
    }
    readAt = millis();
    if (readings > 0) volts = (float)millivolts / readings * BAT_ADC_DIVIDER / 1000.0f;
    return volts;
}

int getBatteryPercent(void) {
    float v = getBatteryVoltage();
    if (v >= 4.2f) return 100;
    if (v <= 3.42f) return 0;
    return constrain((int)((v - 3.42f) / (4.2f - 3.42f) * 100.0f), 0, 100);
}

bool isChargerConnected(void) {
    // The board has no charger status line, and its USB socket does not go to the chip itself, so a computer counts
    // as a plain charger.
    static ChargerDetection detection;
    return s_batteryLinked && detection.update(getBatteryVoltage());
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

#endif // TARGET_JC8048W550C
