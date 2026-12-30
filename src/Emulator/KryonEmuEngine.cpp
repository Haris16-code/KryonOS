#include "KryonEmuEngine.h"
#include "../Hal/Audio/AudioEngine.h"
#include "../Hal/Graphics/DisplayLock.h"
#include "../Hal/Graphics/FramePusher.h"
#include "../Runtime/JSBindings.h"
#include <esp_heap_caps.h>
#include "../FileSystem/SDCard.h"
#include <LittleFS.h>
#include <algorithm>

namespace KryonEmu {

// C-style callbacks for Peanut-GB
static uint8_t s_rom_read(struct gb_s *gb, const uint_fast32_t addr) {
    auto engine = (KryonEmuEngine*)gb->direct.priv;
    return engine ? engine->coreRomRead(addr) : 0xFF;
}

static uint8_t s_cart_ram_read(struct gb_s *gb, const uint_fast32_t addr) {
    auto engine = (KryonEmuEngine*)gb->direct.priv;
    return engine ? engine->coreCartRamRead(addr) : 0xFF;
}

static void s_cart_ram_write(struct gb_s *gb, const uint_fast32_t addr, const uint8_t val) {
    auto engine = (KryonEmuEngine*)gb->direct.priv;
    if (engine) engine->coreCartRamWrite(addr, val);
}

static void s_lcd_draw_line(struct gb_s *gb, const uint8_t *pixels, const uint_fast8_t line) {
    auto engine = (KryonEmuEngine*)gb->direct.priv;
    if (engine) engine->coreLcdDrawLine(pixels, (uint8_t)line);
}

static void s_error_cb(struct gb_s *gb, const enum gb_error_e err, const uint16_t val) {
    auto engine = (KryonEmuEngine*)gb->direct.priv;
    if (engine) engine->coreError(err, val);
}

extern "C" {
uint8_t audio_read(const uint16_t addr) {
    return KryonEmuEngine::getInstance().audioRead(addr);
}

void audio_write(const uint16_t addr, const uint8_t val) {
    KryonEmuEngine::getInstance().audioWrite(addr, val);
}
}

static bool s_emu_i2s_ready = false;
#define AUDIO_STREAM_SAMPLE_RATE 32731 // 548 samples * 59.72750057 FPS = 32730.67 Hz (Exact Game Boy APU rate)
static void emuInitAudioHardware(uint32_t sampleRate) { s_emu_i2s_ready = ::AudioEngine::beginRawStream(sampleRate); }
static void emuCloseAudioHardware() { if (s_emu_i2s_ready) { ::AudioEngine::endRawStream(); s_emu_i2s_ready = false; } }

// Robust virtual path translation helper for SD and LittleFS
static String sanitizeRomPath(const String& path) {
    String p = path;
    // Fix duplicate /sd/ or /local/ segments if prepended by caller
    int idx = p.indexOf("//sd/");
    if (idx >= 0) {
        p = p.substring(idx + 1); // keep "/sd/..."
    } else {
        idx = p.indexOf("//local/");
        if (idx >= 0) {
            p = p.substring(idx + 1);
        }
    }
    // Also handle /sd/.../sd/... without double slash
    int secondSd = p.indexOf("/sd/", 3);
    if (secondSd >= 0) {
        p = p.substring(secondSd);
    }
    return p;
}

static File openRomFile(const char* rawPath, const char* mode = "r") {
    if (!rawPath || rawPath[0] == '\0') return File();

    String p = sanitizeRomPath(String(rawPath));
    // If it's an SD card path (/sd/... or sd/...)
    if (p.startsWith("/sd/") || p.startsWith("sd/")) {
        String sdRel = p.startsWith("/sd/") ? p.substring(3) : p.substring(2);
        if (!sdRel.startsWith("/")) sdRel = "/" + sdRel;
        return SD_CARD.open(sdRel.c_str(), mode);
    }

    // If it's a LittleFS local path (/local/... or local/...)
    if (p.startsWith("/local/") || p.startsWith("local/")) {
        String locRel = p.startsWith("/local/") ? p.substring(6) : p.substring(5);
        if (!locRel.startsWith("/")) locRel = "/" + locRel;
        return LittleFS.open(locRel.c_str(), mode);
    }

    // Try LittleFS first
    File f = LittleFS.open(p.c_str(), mode);
    if (!f) {
        // Fallback to SD card directly
        f = SD_CARD.open(p.c_str(), mode);
    }
    return f;
}

static bool fileExists(const char* rawPath) {
    if (!rawPath || rawPath[0] == '\0') return false;
    String p = sanitizeRomPath(String(rawPath));
    if (p.startsWith("/sd/") || p.startsWith("sd/")) {
        String sdRel = p.startsWith("/sd/") ? p.substring(3) : p.substring(2);
        if (!sdRel.startsWith("/")) sdRel = "/" + sdRel;
        return SD_CARD.exists(sdRel.c_str());
    }
    if (p.startsWith("/local/") || p.startsWith("local/")) {
        String locRel = p.startsWith("/local/") ? p.substring(6) : p.substring(5);
        if (!locRel.startsWith("/")) locRel = "/" + locRel;
        return LittleFS.exists(locRel.c_str());
    }
    return LittleFS.exists(p.c_str()) || SD_CARD.exists(p.c_str());
}

static bool fileRemove(const char* rawPath) {
    if (!rawPath || rawPath[0] == '\0') return false;
    String p = sanitizeRomPath(String(rawPath));
    if (p.startsWith("/sd/") || p.startsWith("sd/")) {
        String sdRel = p.startsWith("/sd/") ? p.substring(3) : p.substring(2);
        if (!sdRel.startsWith("/")) sdRel = "/" + sdRel;
        return SD_CARD.remove(sdRel.c_str());
    }
    if (p.startsWith("/local/") || p.startsWith("local/")) {
        String locRel = p.startsWith("/local/") ? p.substring(6) : p.substring(5);
        if (!locRel.startsWith("/")) locRel = "/" + locRel;
        return LittleFS.remove(locRel.c_str());
    }
    return LittleFS.remove(p.c_str()) || SD_CARD.remove(p.c_str());
}

KryonEmuEngine* KryonEmuEngine::s_instance = nullptr;

KryonEmuEngine& KryonEmuEngine::getInstance() {
    if (!s_instance) {
        s_instance = new KryonEmuEngine();
        s_instance->init(JSBindings::getTFT()); // the display of both runtimes
    }
    return *s_instance;
}

void KryonEmuEngine::release() {
    if (!s_instance) return;
    s_instance->unload();
    if (s_instance->m_emuTaskHandle || s_instance->m_displayTaskHandle) return; // it did not stop in time and still needs the engine
    delete s_instance;
    s_instance = nullptr;
}

KryonEmuEngine::KryonEmuEngine()
    : m_tft(nullptr),
      m_state(EMU_STATE_UNLOADED),
      m_activeCore(""),
      m_loadedRomPath(""),
      m_romBuffer(nullptr),
      m_romSize(0),
      m_ramBuffer(nullptr),
      m_ramSize(0),
      m_romOwned(false),
      m_frontFbIdx(0),
      m_backFbIdx(1),
      m_displayBusy(false),
      m_stripBuf(nullptr),
      m_scaledLineBuf(nullptr),
      m_scaledLineBufW(320),
      m_vpX(0), m_vpY(0), m_vpW(320), m_vpH(240),
      m_scaleMode(SCALE_ASPECT),
      m_rotation(0),
      m_filter(FILTER_NONE),
      m_brightness(100),
      m_audioPcmBuf(nullptr),
      m_audioPcmSamples(1024),
      m_volume(80),
      m_muted(false),
      m_sampleRate(32000),
      m_speed(1.0f),
      m_frameSkip(0),
      m_targetFps(59.73f),
      m_vsync(true),
      m_lastFrameTimeUs(0),
      m_fpsTimer(0),
      m_frameCount(0),
      m_currentFps(0.0f),
      m_turboMask(0),
      m_turboHz(0),
      m_turboCounter(0),
      m_lightSensorLux(100),
#if !defined(KRYONOS_DISABLE_J2ME)
      m_j2meActive(false),
#endif
      m_emuTaskHandle(nullptr),
      m_displayTaskHandle(nullptr),
      m_stateMutex(nullptr) {

    m_nativeFb[0] = nullptr;
    m_nativeFb[1] = nullptr;

    memset(m_joypadState, 0, sizeof(m_joypadState));
    memset(&m_romInfo, 0, sizeof(m_romInfo));
    memset(&m_gb, 0, sizeof(m_gb));
    memset(&m_apu, 0, sizeof(m_apu));
#if !defined(KRYONOS_DISABLE_J2ME)
    memset(&m_j2meCtx, 0, sizeof(m_j2meCtx));
#endif

    // Classic Game Boy DMG Pea Soup Green Palette (RGB565)
    // 0: lightest (0x9E70), 1: light (0x8648), 2: dark (0x4B68), 3: darkest (0x1A44)
    m_palette[0] = 0x9E70;
    m_palette[1] = 0x8648;
    m_palette[2] = 0x4B68;
    m_palette[3] = 0x1A44;

    m_stateMutex = xSemaphoreCreateMutex();
}

KryonEmuEngine::~KryonEmuEngine() {
    unload();
    for (void* buffer : { (void*)m_nativeFb[0], (void*)m_nativeFb[1], (void*)m_stripBuf, (void*)m_scaledLineBuf, (void*)m_audioPcmBuf }) {
        heap_caps_free(buffer);
    }
    if (m_stateMutex) {
        vSemaphoreDelete(m_stateMutex);
        m_stateMutex = nullptr;
    }
}

void KryonEmuEngine::init(TFT_eSPI* tft) {
    m_tft = tft;

    // Allocate 2x 160x144 RGB565 Framebuffers (46,080 bytes each) for double-buffered Core 0/1 rendering
    for (int i = 0; i < 2; ++i) {
        if (!m_nativeFb[i]) {
            size_t fbBytes = LCD_WIDTH * LCD_HEIGHT * sizeof(uint16_t);
#if defined(BOARD_HAS_PSRAM)
            if (psramFound()) {
                m_nativeFb[i] = (uint16_t*)heap_caps_malloc(fbBytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
            }
#endif
            if (!m_nativeFb[i]) m_nativeFb[i] = (uint16_t*)heap_caps_malloc(fbBytes, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
            if (m_nativeFb[i]) memset(m_nativeFb[i], 0, fbBytes);
        }
    }

    // Allocate 16-line RGB565 Strip Buffer (320 * 16 * 2 = 10,240 bytes) in fast Internal DMA SRAM
    // Eliminates the 153.6 KB PSRAM display buffer & prevents PSRAM bus contention without OOM risk
    if (!m_stripBuf) {
        size_t stripBytes = 320 * 16 * sizeof(uint16_t);
        m_stripBuf = (uint16_t*)heap_caps_malloc(stripBytes, MALLOC_CAP_INTERNAL | MALLOC_CAP_DMA);
        if (!m_stripBuf) m_stripBuf = (uint16_t*)heap_caps_malloc(stripBytes, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
        if (m_stripBuf) memset(m_stripBuf, 0, stripBytes);
    }

    // Allocate temporary row buffer for scaling: as long as the display's longer side, and at least 320 pixels
    if (!m_scaledLineBuf) {
        m_scaledLineBufW = tft ? max(320, (int)max(tft->width(), tft->height())) : 320;
        m_scaledLineBuf = (uint16_t*)heap_caps_malloc(m_scaledLineBufW * sizeof(uint16_t), MALLOC_CAP_8BIT);
    }

    // Allocate PCM Audio Buffer (AUDIO_SAMPLES_TOTAL stereo interleaved samples)
    m_audioPcmSamples = AUDIO_SAMPLES_TOTAL;
    if (!m_audioPcmBuf) {
        m_audioPcmBuf = (int16_t*)heap_caps_malloc(m_audioPcmSamples * sizeof(int16_t), MALLOC_CAP_8BIT);
    }

    minigb_apu_audio_init(&m_apu);

    // Setup Default Physical Key Bindings
    clearBindings();
    bindKey(BOARD_KEY_UP,    EMU_BTN_UP);
    bindKey(BOARD_KEY_DOWN,  EMU_BTN_DOWN);
    bindKey(BOARD_KEY_LEFT,  EMU_BTN_LEFT);
    bindKey(BOARD_KEY_RIGHT, EMU_BTN_RIGHT);
    bindKey(BOARD_KEY_W,     EMU_BTN_UP);
    bindKey(BOARD_KEY_S,     EMU_BTN_DOWN);
    bindKey(BOARD_KEY_A,     EMU_BTN_LEFT);
    bindKey(BOARD_KEY_D,     EMU_BTN_RIGHT);
    bindKey(BOARD_KEY_ENTER, EMU_BTN_START);
    bindKey(BOARD_KEY_SPACE, EMU_BTN_SELECT);
    bindKey(BOARD_KEY_C,     EMU_BTN_SELECT);
    bindKey(BOARD_KEY_N,     EMU_BTN_SELECT);
    bindKey(BOARD_KEY_TAB,   EMU_BTN_SELECT);
    bindKey(BOARD_KEY_K,     EMU_BTN_A);
    bindKey(BOARD_KEY_L,     EMU_BTN_A);
    bindKey(BOARD_KEY_X,     EMU_BTN_A);
    bindKey(BOARD_KEY_I,     EMU_BTN_A);
    bindKey(BOARD_KEY_O,     EMU_BTN_A);
    bindKey(BOARD_KEY_J,     EMU_BTN_B);
    bindKey(BOARD_KEY_H,     EMU_BTN_B);
    bindKey(BOARD_KEY_Z,     EMU_BTN_B);
    bindKey(BOARD_KEY_B,     EMU_BTN_B);
    bindKey(BOARD_KEY_U,     EMU_BTN_B);
}

std::vector<const char*> KryonEmuEngine::getCores() {
#if defined(KRYONOS_DISABLE_J2ME)
    return { "gb" };
#else
    return { "gb", "j2me" };
#endif
}

bool KryonEmuEngine::getCoreInfo(const char* coreId, CoreInfo& info) {
    if (!coreId) return false;
    if (strcmp(coreId, "gb") == 0 || strcmp(coreId, "gbc") == 0) {
        info.id = "gb";
        info.name = "Game Boy / Game Boy Color";
        info.version = "1.0.0";
        info.supportedExtensions[0] = ".gb";
        info.supportedExtensions[1] = ".gbc";
        info.supportedExtensions[2] = nullptr;
        info.nativeWidth = LCD_WIDTH;
        info.nativeHeight = LCD_HEIGHT;
        info.fps = 59.73f;
        return true;
    }
#if !defined(KRYONOS_DISABLE_J2ME)
    if (strcmp(coreId, "j2me") == 0) {
        info.id = "j2me";
        info.name = "NanoJ2ME (CLDC 1.1 / MIDP 2.0)";
        info.version = "1.0.0";
        info.supportedExtensions[0] = ".jar";
        info.supportedExtensions[1] = ".jad";
        info.supportedExtensions[2] = nullptr;
        info.nativeWidth = 240;
        info.nativeHeight = 320;
        info.fps = 30.0f;
        return true;
    }
#endif
    return false;
}

#if !defined(KRYONOS_DISABLE_J2ME)
static void parseJ2meOptions(const char* options, int& outW, int& outH) {
    outW = 240;
    outH = 320;
    if (!options || !options[0]) return;
    int w = 0, h = 0;
    if (sscanf(options, "%dx%d", &w, &h) == 2 && w >= 64 && w <= 320 && h >= 64 && h <= 320) {
        outW = w;
        outH = h;
    }
}
#endif

bool KryonEmuEngine::load(const char* coreId, const char* romPath, const char* options) {
    if (!coreId || !romPath) return false;
#if defined(KRYONOS_DISABLE_J2ME)
    (void)options;
    if (strcmp(coreId, "j2me") == 0) return false;
#endif
    unload();

    File f = openRomFile(romPath, "r");
    if (!f || f.isDirectory()) {
        if (f) f.close();
        Serial.printf("[KryonEMU] Failed to open ROM: %s\n", romPath);
        return false;
    }

    size_t size = f.size();
    if (size < 0x140 || size > (8 * 1024 * 1024)) { // Valid GB ROM is at least 320 bytes, max 8MB
        f.close();
        Serial.printf("[KryonEMU] Invalid ROM size: %u bytes\n", (unsigned int)size);
        return false;
    }

    uint8_t* romData = (uint8_t*)heap_caps_malloc(size, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!romData) romData = (uint8_t*)heap_caps_malloc(size, MALLOC_CAP_8BIT);
    if (!romData) {
        f.close();
        Serial.printf("[KryonEMU] Failed to allocate %u bytes for ROM\n", (unsigned int)size);
        return false;
    }

    size_t bytesRead = f.read(romData, size);
    f.close();

    if (bytesRead != size) {
        heap_caps_free(romData);
        Serial.println("[KryonEMU] Failed to read full ROM data");
        return false;
    }

    m_romBuffer = romData;
    m_romSize = size;
    m_romOwned = true;
    m_loadedRomPath = String(romPath);
    m_activeCore = String(coreId);

#if !defined(KRYONOS_DISABLE_J2ME)
    if (strcmp(coreId, "j2me") == 0) {
        if (size < 22 || m_romBuffer[0] != 'P' || m_romBuffer[1] != 'K') {
            unload();
            return false;
        }
        int jw = 240, jh = 320;
        parseJ2meOptions(options, jw, jh);
        kryon_j2me_init_ctx(&m_j2meCtx, m_tft, m_stripBuf, jw, jh, &m_state, &m_joypadState[0]);
        m_j2meCtx.vpX = m_vpX; m_j2meCtx.vpY = m_vpY;
        m_j2meCtx.vpW = m_vpW; m_j2meCtx.vpH = m_vpH;
        m_j2meCtx.scaleMode = m_scaleMode;
        memset(&m_romInfo, 0, sizeof(m_romInfo));
        strncpy(m_romInfo.title, "J2ME MIDlet", sizeof(m_romInfo.title) - 1);
        strncpy(m_romInfo.mapper, "CLDC1.1/MIDP2", sizeof(m_romInfo.mapper) - 1);
        m_romInfo.romSizeKB = (uint32_t)(m_romSize / 1024);
        m_j2meActive = true;
        m_state = EMU_STATE_LOADED;
        return true;
    }
#endif

    // Auto-fix header checksum for homebrew/patched ROMs if mismatched
    uint8_t expectedChecksum = 0;
    for (uint16_t i = 0x0134; i <= 0x014C; i++) {
        expectedChecksum = expectedChecksum - m_romBuffer[i] - 1;
    }
    if (m_romBuffer[ROM_HEADER_CHECKSUM_LOC] != expectedChecksum) {
        Serial.printf("[KryonEMU] Header checksum mismatch (0x%02X vs calculated 0x%02X). Auto-correcting.\n",
                      m_romBuffer[ROM_HEADER_CHECKSUM_LOC], expectedChecksum);
        m_romBuffer[ROM_HEADER_CHECKSUM_LOC] = expectedChecksum;
    }

    // Initialize Game Boy Core
    enum gb_init_error_e err = gb_init(&m_gb, s_rom_read, s_cart_ram_read, s_cart_ram_write, s_error_cb, this);
    if (err != GB_INIT_NO_ERROR) {
        Serial.printf("[KryonEMU] gb_init failed with error code %d\n", (int)err);
        unload();
        return false;
    }
    gb_init_lcd(&m_gb, s_lcd_draw_line);

    // Parse ROM Header into RomInfo
    memset(&m_romInfo, 0, sizeof(m_romInfo));
    for (int i = 0; i < 16; ++i) {
        char ch = (char)m_romBuffer[0x0134 + i];
        if (ch >= 32 && ch <= 126) m_romInfo.title[i] = ch;
        else m_romInfo.title[i] = '\0';
    }
    m_romInfo.title[16] = '\0';

    uint8_t cType = m_romBuffer[0x0147];
    switch (cType) {
        case 0x00: strcpy(m_romInfo.mapper, "ROM ONLY"); break;
        case 0x01: case 0x02: case 0x03: strcpy(m_romInfo.mapper, "MBC1"); break;
        case 0x05: case 0x06: strcpy(m_romInfo.mapper, "MBC2"); break;
        case 0x0F: case 0x10: case 0x11: case 0x12: case 0x13: strcpy(m_romInfo.mapper, "MBC3+RTC"); break;
        case 0x19: case 0x1A: case 0x1B: case 0x1C: case 0x1D: case 0x1E: strcpy(m_romInfo.mapper, "MBC5"); break;
        default: snprintf(m_romInfo.mapper, sizeof(m_romInfo.mapper), "Type 0x%02X", cType); break;
    }

    m_romInfo.hasBattery = (cType == 0x03 || cType == 0x06 || cType == 0x09 || cType == 0x0D ||
                            cType == 0x0F || cType == 0x10 || cType == 0x13 || cType == 0x1B || cType == 0x1E);
    m_romInfo.hasRtc = (cType == 0x0F || cType == 0x10);
    m_romInfo.romSizeKB = (uint32_t)(m_romSize / 1024);

    // Allocate Cartridge RAM buffer in PSRAM
    if (m_gb.mbc == 2) {
        m_ramSize = 512;
    } else if (m_gb.num_ram_banks > 0) {
        m_ramSize = m_gb.num_ram_banks * 0x2000;
    } else {
        m_ramSize = 0;
    }

    if (m_ramSize > 0) {
        m_ramBuffer = (uint8_t*)heap_caps_malloc(m_ramSize, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        if (!m_ramBuffer) m_ramBuffer = (uint8_t*)heap_caps_malloc(m_ramSize, MALLOC_CAP_8BIT);
        if (m_ramBuffer) memset(m_ramBuffer, 0, m_ramSize);
    }

    // Load Battery Save RAM (.sav) if available
    loadSRAM();

    minigb_apu_audio_init(&m_apu);
    emuInitAudioHardware(AUDIO_STREAM_SAMPLE_RATE);
    m_state = EMU_STATE_LOADED;
    return true;
}

bool KryonEmuEngine::loadBuffer(const char* coreId, const uint8_t* buffer, size_t size, const char* options) {
    if (!coreId || !buffer || size < 0x140) return false;
#if defined(KRYONOS_DISABLE_J2ME)
    (void)options;
    if (strcmp(coreId, "j2me") == 0) return false;
#endif
    unload();

    uint8_t* romData = (uint8_t*)heap_caps_malloc(size, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!romData) romData = (uint8_t*)heap_caps_malloc(size, MALLOC_CAP_8BIT);
    if (!romData) return false;

    memcpy(romData, buffer, size);
    m_romBuffer = romData;
    m_romSize = size;
    m_romOwned = true;
    m_loadedRomPath = "";
    m_activeCore = String(coreId);

#if !defined(KRYONOS_DISABLE_J2ME)
    if (strcmp(coreId, "j2me") == 0) {
        if (size < 22 || m_romBuffer[0] != 'P' || m_romBuffer[1] != 'K') {
            unload();
            return false;
        }
        int jw = 240, jh = 320;
        parseJ2meOptions(options, jw, jh);
        kryon_j2me_init_ctx(&m_j2meCtx, m_tft, m_stripBuf, jw, jh, &m_state, &m_joypadState[0]);
        m_j2meCtx.vpX = m_vpX; m_j2meCtx.vpY = m_vpY;
        m_j2meCtx.vpW = m_vpW; m_j2meCtx.vpH = m_vpH;
        m_j2meCtx.scaleMode = m_scaleMode;
        memset(&m_romInfo, 0, sizeof(m_romInfo));
        strncpy(m_romInfo.title, "J2ME MIDlet", sizeof(m_romInfo.title) - 1);
        strncpy(m_romInfo.mapper, "CLDC1.1/MIDP2", sizeof(m_romInfo.mapper) - 1);
        m_romInfo.romSizeKB = (uint32_t)(m_romSize / 1024);
        m_j2meActive = true;
        m_state = EMU_STATE_LOADED;
        return true;
    }
#endif

    // Auto-fix header checksum for homebrew/patched ROMs if mismatched
    uint8_t expectedChecksum = 0;
    for (uint16_t i = 0x0134; i <= 0x014C; i++) {
        expectedChecksum = expectedChecksum - m_romBuffer[i] - 1;
    }
    if (m_romBuffer[ROM_HEADER_CHECKSUM_LOC] != expectedChecksum) {
        m_romBuffer[ROM_HEADER_CHECKSUM_LOC] = expectedChecksum;
    }

    enum gb_init_error_e err = gb_init(&m_gb, s_rom_read, s_cart_ram_read, s_cart_ram_write, s_error_cb, this);
    if (err != GB_INIT_NO_ERROR) {
        unload();
        return false;
    }
    gb_init_lcd(&m_gb, s_lcd_draw_line);

    if (m_gb.mbc == 2) {
        m_ramSize = 512;
    } else if (m_gb.num_ram_banks > 0) {
        m_ramSize = m_gb.num_ram_banks * 0x2000;
    } else {
        m_ramSize = 0;
    }

    if (m_ramSize > 0) {
        m_ramBuffer = (uint8_t*)heap_caps_malloc(m_ramSize, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        if (!m_ramBuffer) m_ramBuffer = (uint8_t*)heap_caps_malloc(m_ramSize, MALLOC_CAP_8BIT);
        if (m_ramBuffer) memset(m_ramBuffer, 0, m_ramSize);
    }

    minigb_apu_audio_init(&m_apu);
    emuInitAudioHardware(AUDIO_STREAM_SAMPLE_RATE);
    m_state = EMU_STATE_LOADED;
    return true;
}

void KryonEmuEngine::unload() {
#if !defined(KRYONOS_DISABLE_J2ME)
    if (m_j2meActive) {
        m_j2meCtx.stopReq = true;
    }
#endif
    if (m_state == EMU_STATE_RUNNING || m_state == EMU_STATE_PAUSED) {
        pause(); // waits until the game has stopped using the display, the sound and its memory
    }
#if !defined(KRYONOS_DISABLE_J2ME)
    if (m_j2meActive) {
        int timeout = 300;
        while (m_emuTaskHandle && timeout-- > 0) {
            vTaskDelay(pdMS_TO_TICKS(5));
        }
        kryon_j2me_free_ctx(&m_j2meCtx);
        m_j2meActive = false;
    }
#endif
    DisplayLock::stop();

    emuCloseAudioHardware();

    if (m_state != EMU_STATE_UNLOADED && m_romInfo.hasBattery) {
        saveSRAM();
    }

    if (m_romBuffer && m_romOwned) {
        heap_caps_free(m_romBuffer);
        m_romBuffer = nullptr;
    }
    m_romSize = 0;
    m_romOwned = false;

    if (m_ramBuffer) {
        heap_caps_free(m_ramBuffer);
        m_ramBuffer = nullptr;
    }
    m_ramSize = 0;

    m_loadedRomPath = "";
    m_activeCore = "";
    m_state = EMU_STATE_UNLOADED;
}

void KryonEmuEngine::displayTaskFn(void* param) {
    auto engine = (KryonEmuEngine*)param;
    while (engine->m_state == EMU_STATE_RUNNING) {
        if (ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(50)) > 0) {
            if (engine->m_state != EMU_STATE_RUNNING) break;
            engine->m_displayBusy = true;
            engine->showFrameOfGame();
            engine->m_displayBusy = false;
            // Yield >= 2ms to IDLE0 on Core 0 so Task Watchdog & WiFi/system tasks run smoothly
            vTaskDelay(pdMS_TO_TICKS(2));
        }
    }
    engine->m_displayBusy = false;
    engine->m_displayTaskHandle = nullptr;
    vTaskDelete(NULL);
}

void KryonEmuEngine::emuTaskFn(void* param) {
    auto engine = (KryonEmuEngine*)param;

#if !defined(KRYONOS_DISABLE_J2ME)
    if (engine->m_j2meActive) {
        int rc = kryon_j2me_run(&engine->m_j2meCtx, engine->m_romBuffer, engine->m_romSize, "/sd/emu/j2me/rms");
        if (!engine->m_j2meCtx.stopReq) {
            engine->m_state = (rc == 0) ? EMU_STATE_LOADED : EMU_STATE_ERROR;
        }
        engine->m_emuTaskHandle = nullptr;
        vTaskDelete(NULL);
        return;
    }
#endif

    while (engine->m_state == EMU_STATE_RUNNING) {
        uint32_t t0 = millis();
        engine->stepFrame();
        uint32_t elapsed = millis() - t0;
        // At Priority 1 (equal to JS loopTask), taskYIELD() switches fairly to JS input polling,
        // and vTaskDelay(1) guarantees IDLE1 always runs when stepFrame() returns quickly.
        if (elapsed < 10) {
            vTaskDelay(pdMS_TO_TICKS(1));
        } else {
            taskYIELD();
        }
    }

    engine->m_emuTaskHandle = nullptr;
    vTaskDelete(NULL);
}

bool KryonEmuEngine::start() {
    if (m_state != EMU_STATE_LOADED && m_state != EMU_STATE_PAUSED) return false;
    const EmuState before = m_state;
    DisplayLock::start();
    FramePusher::wait();
    m_state = EMU_STATE_RUNNING;
    m_displayBusy = false;
    if (startTasks()) return true;

    Serial.println("[KryonEMU] Too little internal memory for the tasks of the game");
    pause(); // one of the two may have started: it ends here
    m_state = before;
    DisplayLock::stop();
    return false;
}

bool KryonEmuEngine::startTasks() {
#if !defined(KRYONOS_DISABLE_J2ME)
    if (m_j2meActive) {
        m_j2meCtx.stopReq = false;
        return m_emuTaskHandle ||
               xTaskCreatePinnedToCore(emuTaskFn, "kryonEmuJ2me", 20480, this, 1, &m_emuTaskHandle, 1) == pdPASS;
    }
#endif

    // Core 0: Asynchronous Internal-SRAM Strip Display Blit Task (priority 1)
    if (!m_displayTaskHandle &&
        xTaskCreatePinnedToCore(displayTaskFn, "kryonEmuDisp", 4096, this, 1, &m_displayTaskHandle, 0) != pdPASS) {
        return false;
    }

    // Core 1: Real-Time Game Boy CPU + APU + I2S Audio Pacing Task (priority 1, shares Core 1 fairly with JS controls)
    return m_emuTaskHandle ||
           xTaskCreatePinnedToCore(emuTaskFn, "kryonEmu", 6144, this, 1, &m_emuTaskHandle, 1) == pdPASS;
}

void KryonEmuEngine::pause() {
    if (m_state == EMU_STATE_RUNNING) {
        m_state = EMU_STATE_PAUSED;
#if !defined(KRYONOS_DISABLE_J2ME)
        if (m_j2meActive) {
            return;
        }
#endif
        if (m_displayTaskHandle) {
            xTaskNotifyGive(m_displayTaskHandle);
        }
        int timeout = 250; // Wait up to 500ms for both Core 0 & Core 1 tasks to exit cleanly
        while ((m_emuTaskHandle || m_displayTaskHandle) && timeout-- > 0) {
            vTaskDelay(pdMS_TO_TICKS(2));
        }
    }
}

void KryonEmuEngine::resume() {
    if (m_state == EMU_STATE_PAUSED) {
        start();
    }
}

void KryonEmuEngine::reset(bool hardReset) {
    if (m_state == EMU_STATE_UNLOADED) return;
    gb_reset(&m_gb);
    if (hardReset) {
        minigb_apu_audio_init(&m_apu);
    }
}

bool KryonEmuEngine::stepFrame() {
    if (m_state == EMU_STATE_UNLOADED) return false;

    uint32_t t0 = micros();

    // Map input bitmask to Game Boy hardware registers
    // Peanut-GB uses JOYPAD_* defines where 1 = pressed
    uint16_t mask = m_joypadState[0];

    // Handle Turbo auto-fire toggling
    if (m_turboMask && m_turboHz > 0) {
        m_turboCounter++;
        uint32_t toggleThreshold = (uint32_t)(60 / (m_turboHz * 2));
        if (toggleThreshold < 1) toggleThreshold = 1;
        if ((m_turboCounter / toggleThreshold) % 2 == 1) {
            mask &= ~m_turboMask;
        }
    }

    uint8_t gbButtons = 0;
    if (mask & EMU_BTN_A)      gbButtons |= JOYPAD_A;
    if (mask & EMU_BTN_B)      gbButtons |= JOYPAD_B;
    if (mask & EMU_BTN_SELECT) gbButtons |= JOYPAD_SELECT;
    if (mask & EMU_BTN_START)  gbButtons |= JOYPAD_START;
    if (mask & EMU_BTN_RIGHT)  gbButtons |= JOYPAD_RIGHT;
    if (mask & EMU_BTN_LEFT)   gbButtons |= JOYPAD_LEFT;
    if (mask & EMU_BTN_UP)     gbButtons |= JOYPAD_UP;
    if (mask & EMU_BTN_DOWN)   gbButtons |= JOYPAD_DOWN;

    // Peanut-GB uses active-low joypad bits: 0 = pressed, 1 = released
    uint8_t newJoypad = (uint8_t)(~gbButtons);
    // Trigger Game Boy Joypad Interrupt (IF bit 4 = 0x10) when any button transitions 1 -> 0
    if ((m_gb.direct.joypad & ~newJoypad) != 0) {
        m_gb.hram_io[0x0F] |= 0x10;
    }
    m_gb.direct.joypad = newJoypad;

    // Apply active cheat codes to memory
    applyCheats();

    // Run Game Boy frame (~70,224 cycles -> writes into m_nativeFb[m_backFbIdx])
    gb_run_frame(&m_gb);

    // Swap double-buffered native framebuffers so display sees a complete tear-free frame
    uint8_t prevFront = m_frontFbIdx;
    m_frontFbIdx = m_backFbIdx;
    m_backFbIdx = prevFront;

    // Dispatch display blit asynchronously to Core 0 only when Core 0 is idle (caps SPI traffic cleanly)
    if (m_displayTaskHandle) {
        if (!m_displayBusy) {
            xTaskNotifyGive(m_displayTaskHandle);
        }
    } else if (m_emuTaskHandle) {
        showFrameOfGame();
    } else { // the app itself runs the game, frame by frame
        FramePusher::wait();
        renderFrameToDisplay();
    }

    // Generate audio samples: mono downmix + gentle low-pass filter + zero-clip volume scaling
    bool audioPaced = false;
    if (m_audioPcmBuf) {
        if (!m_muted && m_volume > 0) {
            minigb_apu_audio_callback(&m_apu, m_audioPcmBuf);
            int32_t vol = (int32_t)(m_volume * ::AudioEngine::userLoudness() * 2.56f); // 0..256
            size_t numFrames = m_audioPcmSamples / 2;
            static int32_t s_filter_state = 0;

            for (size_t f = 0; f < numFrames; f++) {
                int32_t left = m_audioPcmBuf[f * 2];
                int32_t right = m_audioPcmBuf[f * 2 + 1];

                // Clean mono sum with volume scaling (vol=256 maps to 1.0x, peak ~28640 / 32767 with zero clipping)
                int32_t rawMono = ((left + right) * vol) / 512;

                // Smooth 1st-order IIR low-pass filter (~5.2 kHz cutoff) to eliminate square-wave aliasing rasp
                s_filter_state = s_filter_state + ((rawMono - s_filter_state) >> 1);
                int32_t filtered = s_filter_state;

                if (filtered > 32767) filtered = 32767;
                if (filtered < -32768) filtered = -32768;

                m_audioPcmBuf[f * 2]     = (int16_t)filtered;
                m_audioPcmBuf[f * 2 + 1] = (int16_t)filtered;
            }
            if (s_emu_i2s_ready) {
                // Direct blocking write to I2S DMA paces Core 1 to exact 59.73 FPS hardware DAC clock
                bool normalSpeed = (m_speed > 0.0f && m_speed <= 1.01f);
                size_t wr = ::AudioEngine::writeRaw(m_audioPcmBuf, m_audioPcmSamples * sizeof(int16_t), normalSpeed ? 40 : 0);
                audioPaced = normalSpeed && wr > 0;
            }
        } else {
            memset(m_audioPcmBuf, 0, m_audioPcmSamples * sizeof(int16_t));
        }
    }

    // Deadline-based frame pacing when audio is not pacing us
    if (!audioPaced && m_speed > 0.0f) {
        uint32_t frameUs = (uint32_t)(1000000.0f / (m_targetFps * m_speed));
        uint32_t now = micros();
        if (m_nextFrameUs == 0 || (int32_t)(now - m_nextFrameUs) > (int32_t)(frameUs * 4)) m_nextFrameUs = now;
        m_nextFrameUs += frameUs;
        int32_t wait = (int32_t)(m_nextFrameUs - micros());
        if (wait > 2000) delay((wait - 1000) / 1000);
        while ((int32_t)(m_nextFrameUs - micros()) > 0) { }
    } else {
        m_nextFrameUs = 0;
    }
    uint32_t t1 = micros();
    m_lastFrameTimeUs = t1 - t0;
    m_frameCount++;

    if (t1 - m_fpsTimer >= 1000000) {
        m_currentFps = (float)m_frameCount * 1000000.0f / (float)(t1 - m_fpsTimer);
        m_frameCount = 0;
        m_fpsTimer = t1;
    }

    return true;
}

bool KryonEmuEngine::stepInstruction() {
    if (m_state == EMU_STATE_UNLOADED) return false;
    __gb_step_cpu(&m_gb);
    return true;
}

void KryonEmuEngine::setSpeed(float speed) {
    m_speed = speed >= 0.0f ? speed : 1.0f;
}

void KryonEmuEngine::bindKey(BoardKey hwKey, uint16_t emuButton, uint8_t port) {
    unbindKey(hwKey);
    m_keyBindings.push_back({ hwKey, emuButton, port });
}

void KryonEmuEngine::unbindKey(BoardKey hwKey) {
    for (auto it = m_keyBindings.begin(); it != m_keyBindings.end(); ) {
        if (it->hwKey == hwKey) it = m_keyBindings.erase(it);
        else ++it;
    }
}

void KryonEmuEngine::clearBindings() {
    m_keyBindings.clear();
}

void KryonEmuEngine::setButton(uint16_t emuButton, bool pressed, uint8_t port) {
    if (port > 1) return;
    if (pressed) m_joypadState[port] |= emuButton;
    else m_joypadState[port] &= ~emuButton;
}

void KryonEmuEngine::setInputMask(uint16_t bitmask, uint8_t port) {
    if (port <= 1) m_joypadState[port] = bitmask;
}

uint16_t KryonEmuEngine::getInputMask(uint8_t port) const {
    return port <= 1 ? m_joypadState[port] : 0;
}

void KryonEmuEngine::setAnalog(uint8_t axis, float value, uint8_t port) {
    if (port > 1) return;
    // axis 0 = X, axis 1 = Y (-1.0 to 1.0)
    if (axis == 0) {
        m_joypadState[port] &= ~(EMU_BTN_LEFT | EMU_BTN_RIGHT);
        if (value < -0.4f) m_joypadState[port] |= EMU_BTN_LEFT;
        else if (value > 0.4f) m_joypadState[port] |= EMU_BTN_RIGHT;
    } else if (axis == 1) {
        m_joypadState[port] &= ~(EMU_BTN_UP | EMU_BTN_DOWN);
        if (value < -0.4f) m_joypadState[port] |= EMU_BTN_UP;
        else if (value > 0.4f) m_joypadState[port] |= EMU_BTN_DOWN;
    }
}

void KryonEmuEngine::setPointer(int x, int y, bool pressed) {
#if !defined(KRYONOS_DISABLE_J2ME)
    if (m_j2meActive) {
        kryon_j2me_push_pointer(&m_j2meCtx, x, y, pressed);
    }
#else
    (void)x;
    (void)y;
    (void)pressed;
#endif
}

void KryonEmuEngine::setTurbo(uint16_t emuButton, uint8_t hz, uint8_t port) {
    (void)port;
    m_turboMask = emuButton;
    m_turboHz = hz;
    m_turboCounter = 0;
}

void KryonEmuEngine::processHardwareKey(BoardKey key, bool pressed) {
    for (const auto& binding : m_keyBindings) {
        if (binding.hwKey == key) {
            setButton(binding.emuButton, pressed, binding.port);
        }
    }
}

void KryonEmuEngine::setViewport(int x, int y, int width, int height, ScaleMode mode) {
    m_vpX = x;
    m_vpY = y;
    m_vpW = width > 0 ? min(width, m_scaledLineBufW) : 320;
    m_vpH = height > 0 ? height : 240;
    m_scaleMode = mode;
#if !defined(KRYONOS_DISABLE_J2ME)
    if (m_j2meActive) {
        m_j2meCtx.vpX = m_vpX;
        m_j2meCtx.vpY = m_vpY;
        m_j2meCtx.vpW = m_vpW;
        m_j2meCtx.vpH = m_vpH;
        m_j2meCtx.scaleMode = m_scaleMode;
    }
#endif
}

void KryonEmuEngine::setRotation(uint16_t degrees) {
    m_rotation = degrees;
}

void KryonEmuEngine::setPalette(const uint16_t* rgb565Colors, size_t count) {
    if (!rgb565Colors || count < 4) return;
    for (size_t i = 0; i < 4; ++i) {
        m_palette[i] = rgb565Colors[i];
    }
}

void KryonEmuEngine::setLayerMask(uint8_t mask) {
    (void)mask;
}

void KryonEmuEngine::setVolume(uint8_t percent) {
    m_volume = percent > 100 ? 100 : percent;
}

void KryonEmuEngine::setMute(bool muted) {
    m_muted = muted;
}

void KryonEmuEngine::setSampleRate(uint32_t hz) {
    m_sampleRate = hz > 0 ? hz : 32000;
}

void KryonEmuEngine::setAudioChannels(uint8_t mask) {
    for (int i = 0; i < 4; i++) {
        m_apu.chans[i].enabled = (mask & (1 << i)) ? 1 : 0;
    }
}

size_t KryonEmuEngine::getAudioBuffer(int16_t* outBuf, size_t maxSamples) {
    if (!outBuf || !m_audioPcmBuf || maxSamples == 0) return 0;
    size_t copyCount = std::min(maxSamples, (size_t)m_audioPcmSamples);
    memcpy(outBuf, m_audioPcmBuf, copyCount * sizeof(int16_t));
    return copyCount;
}

// Core Callbacks
uint8_t KryonEmuEngine::coreRomRead(uint32_t addr) {
    if (!m_romBuffer || addr >= m_romSize) return 0xFF;
    return m_romBuffer[addr];
}

uint8_t KryonEmuEngine::coreCartRamRead(uint32_t addr) {
    if (!m_ramBuffer || addr >= m_ramSize) return 0xFF;
    return m_ramBuffer[addr];
}

void KryonEmuEngine::coreCartRamWrite(uint32_t addr, uint8_t val) {
    if (!m_ramBuffer || addr >= m_ramSize) return;
    m_ramBuffer[addr] = val;
}

void KryonEmuEngine::coreLcdDrawLine(const uint8_t* pixels, uint8_t line) {
    uint16_t* fb = m_nativeFb[m_backFbIdx];
    if (!fb || !pixels || line >= LCD_HEIGHT) return;

    uint16_t* fbLine = &fb[line * LCD_WIDTH];
    for (int x = 0; x < LCD_WIDTH; ++x) {
        uint8_t col = pixels[x] & 0x03;
        uint16_t rgb = m_palette[col];

        // Apply brightness scaling if not 100%
        if (m_brightness != 100) {
            uint16_t r = ((rgb >> 11) & 0x1F) * m_brightness / 100;
            uint16_t g = ((rgb >> 5) & 0x3F) * m_brightness / 100;
            uint16_t b = (rgb & 0x1F) * m_brightness / 100;
            if (r > 31) r = 31;
            if (g > 63) g = 63;
            if (b > 31) b = 31;
            rgb = (r << 11) | (g << 5) | b;
        }

        // Apply scanline filter
        if (m_filter == FILTER_SCANLINES && (line % 2 == 1)) {
            rgb = (rgb >> 1) & 0x7BEF; // 50% dark
        }

        fbLine[x] = rgb;
    }
}

void KryonEmuEngine::coreError(enum gb_error_e err, uint32_t val) {
    (void)err; (void)val;
}

uint8_t KryonEmuEngine::audioRead(uint16_t addr) {
    return minigb_apu_audio_read(&m_apu, addr);
}

void KryonEmuEngine::audioWrite(uint16_t addr, uint8_t val) {
    minigb_apu_audio_write(&m_apu, addr, val);
}

void KryonEmuEngine::showFrameOfGame() {
    if (!DisplayLock::takeForGame()) return;
    renderFrameToDisplay();
    DisplayLock::giveFromGame();
}

void KryonEmuEngine::renderFrameToDisplay() {
    uint16_t* srcFb = m_nativeFb[m_frontFbIdx];
    if (!m_tft || !srcFb) return;

    bool oldSwap = m_tft->getSwapBytes();
    m_tft->setSwapBytes(true);

    if (m_stripBuf && m_vpW == 320 && m_vpH == 240 && m_vpX == 0 && m_vpY == 0) {
        const int STRIP_LINES = 16;
        if (m_scaleMode == SCALE_ASPECT) {
            // Aspect Fit: 160x144 scaled to 266x240 centered at X=27 on 320x240 display
            // Scale 16 lines at a time in fast Internal SRAM and push to SPI (zero PSRAM write/read)
            const int dstW = 266;
            const int dstH = 240;
            const int startX = 27;
            const uint32_t stepXFixed = (160 << 16) / dstW;

            for (int stripY = 0; stripY < dstH; stripY += STRIP_LINES) {
                int linesInStrip = (stripY + STRIP_LINES <= dstH) ? STRIP_LINES : (dstH - stripY);
                int prevSrcY = -1;

                for (int sy = 0; sy < linesInStrip; ++sy) {
                    int dy = stripY + sy;
                    int srcY = (dy * 144) / dstH;
                    uint16_t* dstRow = &m_stripBuf[sy * dstW];

                    if (srcY == prevSrcY && m_filter != FILTER_LCD_GRID && sy > 0) {
                        memcpy(dstRow, &m_stripBuf[(sy - 1) * dstW], dstW * sizeof(uint16_t));
                        continue;
                    }
                    prevSrcY = srcY;

                    const uint16_t* srcRow = &srcFb[srcY * LCD_WIDTH];
                    uint32_t srcXFixed = 0;
                    if (m_filter == FILTER_LCD_GRID) {
                        for (int dx = 0; dx < dstW; ++dx) {
                            uint16_t color = srcRow[srcXFixed >> 16];
                            srcXFixed += stepXFixed;
                            if ((dx & 1) || (dy & 1)) color = (color >> 1) & 0x7BEF;
                            dstRow[dx] = color;
                        }
                    } else {
                        for (int dx = 0; dx < dstW; ++dx) {
                            dstRow[dx] = srcRow[srcXFixed >> 16];
                            srcXFixed += stepXFixed;
                        }
                    }
                }
                m_tft->pushImage(startX, stripY, dstW, linesInStrip, m_stripBuf);
            }
            m_tft->setSwapBytes(oldSwap);
            return;
        } else if (m_scaleMode == SCALE_STRETCH) {
            // Full Screen Stretch: 160x144 to 320x240 in 16-line Internal SRAM strips
            for (int stripY = 0; stripY < 240; stripY += STRIP_LINES) {
                int linesInStrip = (stripY + STRIP_LINES <= 240) ? STRIP_LINES : (240 - stripY);
                int prevSrcY = -1;

                for (int sy = 0; sy < linesInStrip; ++sy) {
                    int dy = stripY + sy;
                    int srcY = (dy * 144) / 240;
                    uint16_t* dstRow = &m_stripBuf[sy * 320];

                    if (srcY == prevSrcY && sy > 0) {
                        memcpy(dstRow, &m_stripBuf[(sy - 1) * 320], 320 * sizeof(uint16_t));
                        continue;
                    }
                    prevSrcY = srcY;

                    const uint16_t* srcRow = &srcFb[srcY * LCD_WIDTH];
                    for (int sx = 0; sx < 160; ++sx) {
                        uint16_t p = srcRow[sx];
                        dstRow[sx * 2]     = p;
                        dstRow[sx * 2 + 1] = p;
                    }
                }
                m_tft->pushImage(0, stripY, 320, linesInStrip, m_stripBuf);
            }
            m_tft->setSwapBytes(oldSwap);
            return;
        }
    }

    if (m_scaleMode == SCALE_ASPECT) {
        // Aspect Fit: 160x144 scaled to 266x240 centered on 320x240 screen
        // Blank space on left and right is filled with pure black (0x0000)
        int dstW = (m_vpH * 160) / 144;
        if (dstW > m_vpW) dstW = m_vpW;
        int dstH = m_vpH;
        int leftPad = (m_vpW - dstW) / 2;
        int rightPad = m_vpW - dstW - leftPad;
        const uint32_t stepXFixed = (160 << 16) / (dstW > 0 ? dstW : 1);
        int prevSrcY = -1;

        for (int dy = 0; dy < dstH; ++dy) {
            int srcY = (dy * 144) / dstH;
            if (srcY != prevSrcY || m_filter == FILTER_LCD_GRID) {
                prevSrcY = srcY;
                uint16_t* srcRow = &srcFb[srcY * LCD_WIDTH];
                if (leftPad > 0) memset(m_scaledLineBuf, 0, leftPad * sizeof(uint16_t));

                uint32_t srcXFixed = 0;
                for (int dx = 0; dx < dstW; ++dx) {
                    uint16_t color = srcRow[srcXFixed >> 16];
                    srcXFixed += stepXFixed;
                    if (m_filter == FILTER_LCD_GRID && ((dx & 1) || (dy & 1))) {
                        color = (color >> 1) & 0x7BEF;
                    }
                    m_scaledLineBuf[leftPad + dx] = color;
                }
                if (rightPad > 0) memset(&m_scaledLineBuf[leftPad + dstW], 0, rightPad * sizeof(uint16_t));
            }
            m_tft->pushImage(m_vpX, m_vpY + dy, m_vpW, 1, m_scaledLineBuf);
        }
    } else if (m_scaleMode == SCALE_STRETCH) {
        // Full stretch: 160x144 stretched to m_vpW x m_vpH
        int prevSrcY = -1;
        for (int dy = 0; dy < m_vpH; ++dy) {
            int srcY = (dy * 144) / m_vpH;
            if (srcY != prevSrcY) {
                prevSrcY = srcY;
                uint16_t* srcRow = &srcFb[srcY * LCD_WIDTH];
                if (m_vpW == 320) {
                    for (int sx = 0; sx < 160; ++sx) {
                        uint16_t p = srcRow[sx];
                        m_scaledLineBuf[sx * 2]     = p;
                        m_scaledLineBuf[sx * 2 + 1] = p;
                    }
                } else {
                    for (int dx = 0; dx < m_vpW; ++dx) {
                        int srcX = (dx * 160) / m_vpW;
                        m_scaledLineBuf[dx] = srcRow[srcX];
                    }
                }
            }
            m_tft->pushImage(m_vpX, m_vpY + dy, m_vpW, 1, m_scaledLineBuf);
        }
    } else {
        // Integer 1x centered (160x144) with pure black blank space
        int startX = m_vpX + (m_vpW - LCD_WIDTH) / 2;
        int startY = m_vpY + (m_vpH - LCD_HEIGHT) / 2;
        m_tft->pushImage(startX, startY, LCD_WIDTH, LCD_HEIGHT, srcFb);
    }

    m_tft->setSwapBytes(oldSwap);
}

String KryonEmuEngine::getSavePath(const char* slotOrPath, const char* ext) {
    if (!slotOrPath) return "";
    if (slotOrPath[0] == '/' || slotOrPath[0] == '.') {
        return String(slotOrPath);
    }
    // Slot number (0-9)
    if (m_loadedRomPath.length() > 0) {
        int dot = m_loadedRomPath.lastIndexOf('.');
        String base = (dot > 0) ? m_loadedRomPath.substring(0, dot) : m_loadedRomPath;
        return base + "_slot" + String(slotOrPath) + ext;
    }
    return String("/sd/saves/") + m_romInfo.title + "_slot" + String(slotOrPath) + ext;
}

bool KryonEmuEngine::saveState(const char* slotOrPath) {
    if (m_state == EMU_STATE_UNLOADED) return false;
    String path = getSavePath(slotOrPath, ".state");

    File f = openRomFile(path.c_str(), "w");
    if (!f) return false;

    // Header tag
    uint32_t magic = 0x454D5531; // "EMU1"
    f.write((uint8_t*)&magic, 4);

    // Write CPU & hardware state
    f.write((uint8_t*)&m_gb, sizeof(struct gb_s));

    // Write Cartridge RAM
    f.write((uint8_t*)&m_ramSize, 4);
    if (m_ramBuffer && m_ramSize > 0) {
        f.write(m_ramBuffer, m_ramSize);
    }

    f.close();
    return true;
}

bool KryonEmuEngine::loadState(const char* slotOrPath) {
    if (m_state == EMU_STATE_UNLOADED) return false;
    String path = getSavePath(slotOrPath, ".state");

    File f = openRomFile(path.c_str(), "r");
    if (!f) return false;

    uint32_t magic = 0;
    f.read((uint8_t*)&magic, 4);
    if (magic != 0x454D5531) {
        f.close();
        return false;
    }

    // Preserve memory callbacks and user pointer
    auto rfn = m_gb.gb_rom_read;
    auto rrfn = m_gb.gb_cart_ram_read;
    auto rwfn = m_gb.gb_cart_ram_write;
    auto efn = m_gb.gb_error;
    auto lfn = m_gb.display.lcd_draw_line;
    void* priv = m_gb.direct.priv;

    f.read((uint8_t*)&m_gb, sizeof(struct gb_s));

    m_gb.gb_rom_read = rfn;
    m_gb.gb_cart_ram_read = rrfn;
    m_gb.gb_cart_ram_write = rwfn;
    m_gb.gb_error = efn;
    m_gb.display.lcd_draw_line = lfn;
    m_gb.direct.priv = priv;

    uint32_t savedRamSize = 0;
    f.read((uint8_t*)&savedRamSize, 4);
    if (savedRamSize > 0 && m_ramBuffer && savedRamSize <= m_ramSize) {
        f.read(m_ramBuffer, savedRamSize);
    }

    f.close();
    return true;
}

bool KryonEmuEngine::hasState(const char* slotOrPath) {
    String path = getSavePath(slotOrPath, ".state");
    return fileExists(path.c_str());
}

bool KryonEmuEngine::deleteState(const char* slotOrPath) {
    String path = getSavePath(slotOrPath, ".state");
    return fileRemove(path.c_str());
}

bool KryonEmuEngine::serializeState(uint8_t* outBuf, size_t maxLen, size_t& written) {
    written = 0;
    if (m_state == EMU_STATE_UNLOADED || !outBuf) return false;
    size_t needed = 4 + sizeof(struct gb_s) + 4 + m_ramSize;
    if (maxLen < needed) return false;

    uint32_t magic = 0x454D5531;
    memcpy(outBuf, &magic, 4);
    memcpy(outBuf + 4, &m_gb, sizeof(struct gb_s));
    memcpy(outBuf + 4 + sizeof(struct gb_s), &m_ramSize, 4);
    if (m_ramBuffer && m_ramSize > 0) {
        memcpy(outBuf + 8 + sizeof(struct gb_s), m_ramBuffer, m_ramSize);
    }
    written = needed;
    return true;
}

bool KryonEmuEngine::unserializeState(const uint8_t* inBuf, size_t len) {
    if (m_state == EMU_STATE_UNLOADED || !inBuf || len < (8 + sizeof(struct gb_s))) return false;
    uint32_t magic = *(uint32_t*)inBuf;
    if (magic != 0x454D5531) return false;

    auto rfn = m_gb.gb_rom_read;
    auto rrfn = m_gb.gb_cart_ram_read;
    auto rwfn = m_gb.gb_cart_ram_write;
    auto efn = m_gb.gb_error;
    auto lfn = m_gb.display.lcd_draw_line;
    void* priv = m_gb.direct.priv;

    memcpy(&m_gb, inBuf + 4, sizeof(struct gb_s));

    m_gb.gb_rom_read = rfn;
    m_gb.gb_cart_ram_read = rrfn;
    m_gb.gb_cart_ram_write = rwfn;
    m_gb.gb_error = efn;
    m_gb.display.lcd_draw_line = lfn;
    m_gb.direct.priv = priv;

    uint32_t savedRamSize = *(uint32_t*)(inBuf + 4 + sizeof(struct gb_s));
    if (savedRamSize > 0 && m_ramBuffer && savedRamSize <= m_ramSize) {
        memcpy(m_ramBuffer, inBuf + 8 + sizeof(struct gb_s), savedRamSize);
    }
    return true;
}

bool KryonEmuEngine::saveSRAM() {
    if (!m_ramBuffer || m_ramSize == 0 || m_loadedRomPath.length() == 0) return false;
    String savPath = getSavePath(m_loadedRomPath.c_str(), ".sav");

    File f = openRomFile(savPath.c_str(), "w");
    if (!f) return false;
    size_t written = f.write(m_ramBuffer, m_ramSize);
    f.close();
    return (written == m_ramSize);
}

bool KryonEmuEngine::loadSRAM() {
    if (!m_ramBuffer || m_ramSize == 0 || m_loadedRomPath.length() == 0) return false;
    String savPath = getSavePath(m_loadedRomPath.c_str(), ".sav");

    File f = openRomFile(savPath.c_str(), "r");
    if (!f) return false;
    size_t bytes = f.read(m_ramBuffer, m_ramSize);
    f.close();
    return (bytes > 0);
}

bool KryonEmuEngine::enableRewind(uint16_t seconds, uint32_t maxBufferKB) {
    (void)seconds; (void)maxBufferKB;
    return true;
}

bool KryonEmuEngine::rewind(uint16_t frames) {
    (void)frames;
    return true;
}

// Memory Bus Operations
uint8_t KryonEmuEngine::read8(uint16_t addr) {
    return (m_state != EMU_STATE_UNLOADED) ? __gb_read(&m_gb, addr) : 0;
}

uint16_t KryonEmuEngine::read16(uint16_t addr) {
    return (uint16_t)read8(addr) | ((uint16_t)read8(addr + 1) << 8);
}

uint32_t KryonEmuEngine::read32(uint16_t addr) {
    return (uint32_t)read16(addr) | ((uint32_t)read16(addr + 2) << 16);
}

void KryonEmuEngine::write8(uint16_t addr, uint8_t val) {
    if (m_state != EMU_STATE_UNLOADED) __gb_write(&m_gb, addr, val);
}

void KryonEmuEngine::write16(uint16_t addr, uint16_t val) {
    write8(addr, (uint8_t)(val & 0xFF));
    write8(addr + 1, (uint8_t)(val >> 8));
}

void KryonEmuEngine::write32(uint16_t addr, uint32_t val) {
    write16(addr, (uint16_t)(val & 0xFFFF));
    write16(addr + 2, (uint16_t)(val >> 16));
}

bool KryonEmuEngine::readRange(uint16_t addr, uint8_t* dest, size_t len) {
    if (!dest || m_state == EMU_STATE_UNLOADED) return false;
    for (size_t i = 0; i < len; ++i) {
        dest[i] = __gb_read(&m_gb, addr + i);
    }
    return true;
}

bool KryonEmuEngine::writeRange(uint16_t addr, const uint8_t* src, size_t len) {
    if (!src || m_state == EMU_STATE_UNLOADED) return false;
    for (size_t i = 0; i < len; ++i) {
        __gb_write(&m_gb, addr + i, src[i]);
    }
    return true;
}

std::vector<uint16_t> KryonEmuEngine::searchMemory(uint32_t val, uint8_t byteWidth, const char* mode) {
    std::vector<uint16_t> results;
    if (m_state == EMU_STATE_UNLOADED) return results;

    // Scan WRAM (0xC000 - 0xDFFF)
    for (uint32_t a = 0xC000; a < 0xDFFF; ++a) {
        uint32_t memVal = 0;
        if (byteWidth == 1) memVal = __gb_read(&m_gb, a);
        else if (byteWidth == 2) memVal = __gb_read(&m_gb, a) | (__gb_read(&m_gb, a + 1) << 8);

        if (memVal == val) {
            results.push_back((uint16_t)a);
            if (results.size() >= 100) break;
        }
    }
    return results;
}

bool KryonEmuEngine::addCheat(const char* code, const char* description) {
    if (!code) return false;
    CheatEntry entry;
    memset(&entry, 0, sizeof(entry));
    strncpy(entry.code, code, sizeof(entry.code) - 1);
    if (description) strncpy(entry.description, description, sizeof(entry.description) - 1);
    entry.enabled = true;

    // Parse GameShark code: 01XXYYZZ -> addr = 0xZZYY, val = 0xXX
    if (strlen(code) == 8 && code[0] == '0' && code[1] == '1') {
        char valHex[3] = { code[2], code[3], '\0' };
        char addrHex[5] = { code[6], code[7], code[4], code[5], '\0' };
        entry.value = (uint8_t)strtoul(valHex, nullptr, 16);
        entry.address = (uint16_t)strtoul(addrHex, nullptr, 16);
        entry.hasCompare = false;
        m_cheats.push_back(entry);
        return true;
    }
    return false;
}

bool KryonEmuEngine::removeCheat(const char* code) {
    if (!code) return false;
    for (auto it = m_cheats.begin(); it != m_cheats.end(); ++it) {
        if (strcmp(it->code, code) == 0) {
            m_cheats.erase(it);
            return true;
        }
    }
    return false;
}

bool KryonEmuEngine::toggleCheat(const char* code, bool enabled) {
    if (!code) return false;
    for (auto& ch : m_cheats) {
        if (strcmp(ch.code, code) == 0) {
            ch.enabled = enabled;
            return true;
        }
    }
    return false;
}

void KryonEmuEngine::clearCheats() {
    m_cheats.clear();
}

void KryonEmuEngine::applyCheats() {
    for (const auto& ch : m_cheats) {
        if (ch.enabled && ch.address >= 0xC000) {
            __gb_write(&m_gb, ch.address, ch.value);
        }
    }
}

bool KryonEmuEngine::linkStart(LinkTransport transport, const char* peerAddress) {
    (void)transport; (void)peerAddress;
    return true;
}

void KryonEmuEngine::linkStop() {}

bool KryonEmuEngine::linkStatus(bool& connected, LinkTransport& transport, uint32_t& latencyMs, uint32_t& sent, uint32_t& recv) {
    connected = false;
    transport = LINK_BLE;
    latencyMs = 0;
    sent = 0;
    recv = 0;
    return true;
}

void KryonEmuEngine::sendLinkByte(uint8_t byte) {
    (void)byte;
}

void KryonEmuEngine::setRTC(uint32_t unixTimestamp) {
    if (m_romInfo.hasRtc) {
        time_t t = (time_t)unixTimestamp;
        struct tm* tm_info = gmtime(&t);
        if (tm_info) {
            gb_set_rtc(&m_gb, tm_info);
        }
    }
}

CpuRegisters KryonEmuEngine::getRegisters() const {
    CpuRegisters regs;
    regs.a = m_gb.cpu_reg.a;
    regs.f = m_gb.cpu_reg.f.reg;
    regs.bc = m_gb.cpu_reg.bc.reg;
    regs.de = m_gb.cpu_reg.de.reg;
    regs.hl = m_gb.cpu_reg.hl.reg;
    regs.sp = m_gb.cpu_reg.sp.reg;
    regs.pc = m_gb.cpu_reg.pc.reg;
    regs.flagZ = m_gb.cpu_reg.f.f_bits.z != 0;
    regs.flagN = m_gb.cpu_reg.f.f_bits.n != 0;
    regs.flagH = m_gb.cpu_reg.f.f_bits.h != 0;
    regs.flagC = m_gb.cpu_reg.f.f_bits.c != 0;
    return regs;
}

EmuStats KryonEmuEngine::getStats() {
    EmuStats stats;
    stats.fps = m_currentFps;
    stats.coreFps = m_targetFps;
    stats.frameTimeUs = m_lastFrameTimeUs;
    stats.dmaTimeUs = 0;
    stats.cpuLoadPercent = (uint8_t)std::min(100, (int)(m_lastFrameTimeUs * 100 / 16666));
    stats.psramUsedKB = (uint32_t)(m_romSize + m_ramSize) / 1024;
    stats.freePsramKB = (uint32_t)heap_caps_get_free_size(MALLOC_CAP_SPIRAM) / 1024;
    return stats;
}

bool KryonEmuEngine::screenshot(const char* filePath) {
    uint16_t* srcFb = m_nativeFb[m_frontFbIdx];
    if (!srcFb || !filePath) return false;
    File f = openRomFile(filePath, "w");
    if (!f) return false;

    // Write simple BMP header
    uint32_t fileSize = 54 + (LCD_WIDTH * LCD_HEIGHT * 3);
    uint8_t bmpHeader[54] = {
        'B', 'M',
        (uint8_t)(fileSize), (uint8_t)(fileSize >> 8), (uint8_t)(fileSize >> 16), (uint8_t)(fileSize >> 24),
        0, 0, 0, 0,
        54, 0, 0, 0,
        40, 0, 0, 0,
        (uint8_t)(LCD_WIDTH), (uint8_t)(LCD_WIDTH >> 8), 0, 0,
        (uint8_t)(LCD_HEIGHT), (uint8_t)(LCD_HEIGHT >> 8), 0, 0,
        1, 0,
        24, 0,
        0, 0, 0, 0,
        0, 0, 0, 0,
        0, 0, 0, 0,
        0, 0, 0, 0,
        0, 0, 0, 0,
        0, 0, 0, 0
    };
    f.write(bmpHeader, 54);

    // Write RGB888 bottom-to-top
    for (int y = LCD_HEIGHT - 1; y >= 0; --y) {
        for (int x = 0; x < LCD_WIDTH; ++x) {
            uint16_t c = srcFb[y * LCD_WIDTH + x];
            uint8_t r = ((c >> 11) & 0x1F) << 3;
            uint8_t g = ((c >> 5) & 0x3F) << 2;
            uint8_t b = (c & 0x1F) << 3;
            uint8_t bgr[3] = { b, g, r };
            f.write(bgr, 3);
        }
    }
    f.close();
    return true;
}

} // namespace KryonEmu
