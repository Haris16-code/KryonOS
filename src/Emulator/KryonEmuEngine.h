#ifndef KRYON_EMU_ENGINE_H
#define KRYON_EMU_ENGINE_H

#include <Arduino.h>
#include <FS.h>
#include <TFT_eSPI.h>
#include <vector>
#include "KryonEmuTypes.h"
#include "../Kernel/Core/InternalMemory.h"
#define PEANUT_GB_HEADER_ONLY 1
#define ENABLE_SOUND 1
#include "Cores/GameBoy/peanut_gb.h"
#include "Cores/GameBoy/minigb_apu.h"
#if !defined(KRYONOS_DISABLE_J2ME)
#include "Cores/J2ME/kryon_j2me_port.h"
#endif

namespace KryonEmu {

class KryonEmuEngine : public InInternalMemory {
public:
    static KryonEmuEngine& getInstance(); // creates it: 22 KB, and 13 KB of the internal memory for its buffers
    static void release();                // the app has ended

    // Engine Lifecycle & Cores
    std::vector<const char*> getCores();
    bool getCoreInfo(const char* coreId, CoreInfo& info);
    bool load(const char* coreId, const char* romPath, const char* options = nullptr);
    bool loadBuffer(const char* coreId, const uint8_t* buffer, size_t size, const char* options = nullptr);
    void unload();
    bool start(); // false: no game is loaded, or there is too little internal memory for its tasks
    void pause();
    void resume();
    void reset(bool hardReset = false);
    bool stepFrame();
    bool stepInstruction();
    bool isRunning() const { return m_state == EMU_STATE_RUNNING; }
    bool isPaused() const { return m_state == EMU_STATE_PAUSED; }
    EmuState getState() const { return m_state; }

    // Timing & Pacing
    void setSpeed(float speed);
    float getSpeed() const { return m_speed; }
    void setFrameSkip(uint8_t count) { m_frameSkip = count; }
    void setTargetFPS(float fps) { m_targetFps = fps > 0 ? fps : 59.73f; }
    void setVSync(bool enabled) { m_vsync = enabled; }

    // Input & Key Mapping
    void bindKey(BoardKey hwKey, uint16_t emuButton, uint8_t port = 0);
    void unbindKey(BoardKey hwKey);
    void clearBindings();
    void setButton(uint16_t emuButton, bool pressed, uint8_t port = 0);
    void setInputMask(uint16_t bitmask, uint8_t port = 0);
    uint16_t getInputMask(uint8_t port = 0) const;
    void setAnalog(uint8_t axis, float value, uint8_t port = 0);
    void setPointer(int x, int y, bool pressed);
    void setTurbo(uint16_t emuButton, uint8_t hz, uint8_t port = 0);
    void processHardwareKey(BoardKey key, bool pressed);

    // Video, Display & Scaling
    void setViewport(int x, int y, int width, int height, ScaleMode mode);
    void setRotation(uint16_t degrees);
    void setPalette(const uint16_t* rgb565Colors, size_t count);
    void setFilter(PostFilter filter) { m_filter = filter; }
    void setBrightness(uint8_t percent) { m_brightness = percent; }
    void setLayerMask(uint8_t mask);
    uint16_t* getFrameBuffer() { return m_nativeFb[m_frontFbIdx]; }
    size_t getFrameBufferSize() const { return LCD_WIDTH * LCD_HEIGHT * sizeof(uint16_t); }
    bool screenshot(const char* filePath);

    // Audio & APU
    void setVolume(uint8_t percent);
    uint8_t getVolume() const { return m_volume; }
    void setMute(bool muted);
    bool isMuted() const { return m_muted; }
    void setSampleRate(uint32_t hz);
    void setAudioChannels(uint8_t mask);
    size_t getAudioBuffer(int16_t* outBuf, size_t maxSamples);

    // Save States, SRAM & Rewind
    bool saveState(const char* slotOrPath);
    bool loadState(const char* slotOrPath);
    bool hasState(const char* slotOrPath);
    bool deleteState(const char* slotOrPath);
    bool serializeState(uint8_t* outBuf, size_t maxLen, size_t& written);
    bool unserializeState(const uint8_t* inBuf, size_t len);
    bool saveSRAM();
    bool loadSRAM();
    bool enableRewind(uint16_t seconds, uint32_t maxBufferKB);
    bool rewind(uint16_t frames);

    // Memory Bus, Cheats & Modding
    uint8_t read8(uint16_t addr);
    uint16_t read16(uint16_t addr);
    uint32_t read32(uint16_t addr);
    void write8(uint16_t addr, uint8_t val);
    void write16(uint16_t addr, uint16_t val);
    void write32(uint16_t addr, uint32_t val);
    bool readRange(uint16_t addr, uint8_t* dest, size_t len);
    bool writeRange(uint16_t addr, const uint8_t* src, size_t len);
    std::vector<uint16_t> searchMemory(uint32_t val, uint8_t byteWidth, const char* mode);
    bool addCheat(const char* code, const char* description);
    bool removeCheat(const char* code);
    bool toggleCheat(const char* code, bool enabled);
    void clearCheats();

    // Link Cable / Networking
    bool linkStart(LinkTransport transport, const char* peerAddress);
    void linkStop();
    bool linkStatus(bool& connected, LinkTransport& transport, uint32_t& latencyMs, uint32_t& sent, uint32_t& recv);
    void sendLinkByte(uint8_t byte);

    // Cartridge & Hardware Telemetry
    RomInfo getRomInfo() const { return m_romInfo; }
    void setRTC(uint32_t unixTimestamp);
    void setLightSensor(uint16_t lux) { m_lightSensorLux = lux; }
    CpuRegisters getRegisters() const;
    EmuStats getStats();

    // Core Callbacks
    uint8_t coreRomRead(uint32_t addr);
    uint8_t coreCartRamRead(uint32_t addr);
    void coreCartRamWrite(uint32_t addr, uint8_t val);
    void coreLcdDrawLine(const uint8_t* pixels, uint8_t line);
    void coreError(enum gb_error_e err, uint32_t val);
    uint8_t audioRead(uint16_t addr);
    void audioWrite(uint16_t addr, uint8_t val);

private:
    KryonEmuEngine();
    ~KryonEmuEngine();
    void init(TFT_eSPI* tft);
    static KryonEmuEngine* s_instance;

    bool startTasks();
    void applyCheats();
    void renderFrameToDisplay();
    void showFrameOfGame();
    void scaleAndBlitScanline(uint8_t line);
    String getSavePath(const char* slotOrPath, const char* ext);
    static void emuTaskFn(void* param);
    static void displayTaskFn(void* param);

    TFT_eSPI* m_tft;
    EmuState m_state;
    String m_activeCore;
    String m_loadedRomPath;

    // ROM & RAM Buffers
    uint8_t* m_romBuffer;
    size_t m_romSize;
    uint8_t* m_ramBuffer;
    size_t m_ramSize;
    bool m_romOwned;

    // Video State (Double-Buffered for Dual-Core Async Display)
    uint16_t* m_nativeFb[2];    // 2x 160x144 RGB565 framebuffers (PSRAM)
    volatile uint8_t m_frontFbIdx;
    volatile uint8_t m_backFbIdx;
    volatile bool m_displayBusy;
    uint16_t* m_stripBuf;       // 320x16 internal-SRAM strip buffer (10 KB, zero PSRAM blit overhead)
    uint16_t* m_scaledLineBuf;  // temporary row buffer for scaling
    int m_scaledLineBufW;       // its length in pixels, the widest viewport
    int m_vpX, m_vpY, m_vpW, m_vpH;
    ScaleMode m_scaleMode;
    uint16_t m_rotation;
    PostFilter m_filter;
    uint8_t m_brightness;
    uint16_t m_palette[4];

    // Audio & APU State
    struct minigb_apu_ctx m_apu;
    int16_t* m_audioPcmBuf;
    size_t m_audioPcmSamples;
    uint8_t m_volume;
    bool m_muted;
    uint32_t m_sampleRate;

    // Timing State
    float m_speed;
    uint8_t m_frameSkip;
    float m_targetFps;
    bool m_vsync;
    uint32_t m_lastFrameTimeUs;
    uint32_t m_nextFrameUs = 0;
    uint32_t m_fpsTimer;
    uint32_t m_frameCount;
    float m_currentFps;

    // Joypad & Input State
    uint16_t m_joypadState[2];
    std::vector<KeyBinding> m_keyBindings;
    uint16_t m_turboMask;
    uint8_t m_turboHz;
    uint32_t m_turboCounter;

    // Cartridge & CPU State
    struct gb_s m_gb;
#if !defined(KRYONOS_DISABLE_J2ME)
    KryonJ2meContext m_j2meCtx;
    bool m_j2meActive;
#endif
    RomInfo m_romInfo;
    uint16_t m_lightSensorLux;
    std::vector<CheatEntry> m_cheats;

    // FreeRTOS Dual-Core Tasks
    TaskHandle_t m_emuTaskHandle;
    TaskHandle_t m_displayTaskHandle;
    SemaphoreHandle_t m_stateMutex;
};

} // namespace KryonEmu

#endif // KRYON_EMU_ENGINE_H
