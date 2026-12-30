#if defined(TARGET_JC4880P443C)

#include "../Board.h"
#include "BoardConfig.h"
#include "../common/ChargerDetection.h"
#include "../../Audio/ES8311.h"
#include <SD_MMC.h>
#include <esp_hosted_os_abstraction.h>
#include <esp_intr_alloc.h>
#include <esp_memory_utils.h>
#include <esp_wifi.h>
#include <soc/interrupts.h>
#include <WiFi.h>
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
// THE PICTURE WHILE THE FLASH IS WRITTEN
// ============================================================
// The driver of the DSI panel starts the DMA for each picture in an interrupt. The libraries of the Arduino core are
// built without CONFIG_LCD_DSI_ISR_CACHE_SAFE, so this interrupt has to wait while the flash is written, and the
// panel flashes blue because it gets no data. The code of the interrupt is in internal memory all the same. What is
// missing is its data, which must not be in PSRAM, and then the flag that lets it run at any time. The linker sends
// the driver's calls through here (see jc4880p443c.ini) to add both.
static bool s_displayStarts = false;
static bool s_pictureSafe = false;

extern "C" void* __real_heap_caps_calloc(size_t count, size_t size, uint32_t caps);
extern "C" void* __wrap_heap_caps_calloc(size_t count, size_t size, uint32_t caps) {
    if (s_displayStarts && caps == MALLOC_CAP_DEFAULT) caps = MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT;
    return __real_heap_caps_calloc(count, size, caps);
}

extern "C" esp_err_t __real_esp_intr_alloc_intrstatus(int source, int flags, uint32_t statusRegister, uint32_t statusMask,
                                                      intr_handler_t handler, void* argument, intr_handle_t* handle);
extern "C" esp_err_t __wrap_esp_intr_alloc_intrstatus(int source, int flags, uint32_t statusRegister, uint32_t statusMask,
                                                      intr_handler_t handler, void* argument, intr_handle_t* handle) {
#if CONFIG_LCD_DSI_ISR_HANDLER_IN_IRAM // the functions that the interrupt calls
    // With anything of it in PSRAM or flash, it would stop the system instead
    if (source == ETS_DW_GDMA_INTR_SOURCE && esp_ptr_in_iram((const void*)handler) && esp_ptr_internal(argument)) {
        flags |= ESP_INTR_FLAG_IRAM;
        s_pictureSafe = true;
    }
#endif
    return __real_esp_intr_alloc_intrstatus(source, flags, statusRegister, statusMask, handler, argument, handle);
}

// ============================================================
// THE LINK TO THE ESP32-C6: WI-FI AND BLUETOOTH
// ============================================================
// The driver of this link (ESP-Hosted 2.12.11, a part of the Arduino core) takes 128 KB of internal memory, 88 KB of it for two pools of
// buffers. It forgets one of the pools whenever the link is closed. And with too little memory it reports no error: it stops the board, or
// tries again forever. So Bluetooth could be switched on only once, and not at all while Wi-Fi was on. The linker sends these calls of the
// driver through here (see jc4880p443c.ini): the pools go into the PSRAM, all of them are given back, and a start that cannot succeed is refused.
static const size_t LINK_BYTES = 42000; // internal memory for the link, which Wi-Fi and Bluetooth share,
static const size_t BLUETOOTH_BYTES = 35000; // and for each of them
static const size_t WIFI_BYTES = 21000;
static const size_t SPARE_BYTES = 8000;

static bool hasMemoryFor(const char* radio, size_t bytes) {
    bytes += SPARE_BYTES;
    if (!hostedIsInitialized()) bytes += LINK_BYTES; // the first of the two opens the link
    const size_t free = heap_caps_get_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_DMA);
    if (free >= bytes) return true;
    Serial.printf("[Board JC4880P443C] Not enough memory for %s: %u of %u bytes\n", radio, (unsigned)free, (unsigned)bytes);
    return false;
}

extern "C" bool __real_hostedInitBLE(void);
extern "C" bool __wrap_hostedInitBLE(void) { return hasMemoryFor("Bluetooth", BLUETOOTH_BYTES) && __real_hostedInitBLE(); }

// The driver copies each packet that arrives into a block of its own. While a program does not read them, they take up to 64 KB, and without
// memory for one more the driver stops the board. So these blocks come from the PSRAM, too.
static void* blockForPacket(size_t bytes) {
    void* block = (bytes >= 512) ? heap_caps_malloc(bytes, MALLOC_CAP_SPIRAM) : nullptr;
    return block ? block : malloc(bytes);
}

extern "C" bool __real_hostedInitWiFi(void);
extern "C" bool __wrap_hostedInitWiFi(void) {
    g_hosted_osi_funcs._h_malloc = blockForPacket;
    return hasMemoryFor("Wi-Fi", WIFI_BYTES) && __real_hostedInitWiFi();
}

struct LinkPoolConfig { // the driver's hosted_mempool_config_t
    void* memory;
    size_t memoryBytes;
    size_t blocks;
    size_t blockBytes;
    int alignment;
    void* (*allocate)(size_t bytes, int kind);
    void* (*allocateCleared)(size_t count, size_t bytes, int kind);
    void* (*fill)(void* memory, int value, size_t bytes);
    void (*release)(void* memory);
};
static void* s_linkPools[4] = {}; // those that the driver has not given back

extern "C" void* __real_hosted_mempool_create(LinkPoolConfig* wanted);
extern "C" void* __wrap_hosted_mempool_create(LinkPoolConfig* wanted) {
    static const size_t LINE = CONFIG_CACHE_L2_CACHE_LINE_SIZE; // the SDIO controller reads and writes the PSRAM itself, past the cache:
    LinkPoolConfig config = *wanted; // no block may share a line of it with another one
    config.blockBytes = (config.blockBytes + LINE - 1) / LINE * LINE;
    config.allocate = [](size_t bytes, int) { return heap_caps_aligned_alloc(LINE, bytes, MALLOC_CAP_SPIRAM); };
    void* pool = __real_hosted_mempool_create(&config);
    for (void*& place : s_linkPools) {
        if (place) continue;
        place = pool;
        break;
    }
    return pool;
}

extern "C" void __real_hosted_mempool_destroy(void* pool);
extern "C" void __wrap_hosted_mempool_destroy(void* pool) {
    for (void*& place : s_linkPools) {
        if (place == pool) place = nullptr;
    }
    __real_hosted_mempool_destroy(pool);
}

extern "C" int __real_esp_hosted_deinit(void);
extern "C" int __wrap_esp_hosted_deinit(void) {
    const int result = __real_esp_hosted_deinit();
    for (void* pool : s_linkPools) {
        if (pool) __wrap_hosted_mempool_destroy(pool); // nothing uses it any more: the driver's tasks have ended
    }
    return result;
}

// ============================================================
// JOINING A WI-FI NETWORK
// ============================================================
// The ESP32-C6 of these boards comes with a firmware (ESP-Hosted 2.3.0) that puts the settings of a new network into use twice: when they
// arrive, and again as soon as the connection stands. For that it disconnects. The Arduino core takes this for our own wish and gives up,
// so the first attempt with a network failed. The firmware is repaired since ESP-Hosted 2.6.5, and this does it no harm.
static volatile bool s_joins = false; // a network's settings are at the ESP32-C6, and nobody has asked to disconnect since

static void connectAgain(arduino_event_id_t, arduino_event_info_t info) {
    if (!s_joins || info.wifi_sta_disconnected.reason != WIFI_REASON_ASSOC_LEAVE) return;
    s_joins = false;
    esp_wifi_connect();
}

extern "C" esp_err_t __real_esp_wifi_set_config(wifi_interface_t interface, wifi_config_t* config);
extern "C" esp_err_t __wrap_esp_wifi_set_config(wifi_interface_t interface, wifi_config_t* config) {
    const esp_err_t result = __real_esp_wifi_set_config(interface, config);
    if (interface != WIFI_IF_STA || result != ESP_OK) return result;
    static bool listens = false;
    if (!listens) listens = WiFi.onEvent(connectAgain, ARDUINO_EVENT_WIFI_STA_DISCONNECTED) != 0;
    s_joins = true;
    return __real_esp_wifi_set_config(interface, config); // now it sees that they are in use already, unless it was in another network before
}

extern "C" esp_err_t __real_esp_wifi_disconnect(void);
extern "C" esp_err_t __wrap_esp_wifi_disconnect(void) {
    s_joins = false;
    return __real_esp_wifi_disconnect();
}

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
    s_displayStarts = true;
    if (!tft.init()) Serial.println("[Board JC4880P443C] Display start-up FAILED (no PSRAM for the picture?)");
    s_displayStarts = false;
    if (!s_pictureSafe) Serial.println("[Board JC4880P443C] The picture will flicker while the flash is written");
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
