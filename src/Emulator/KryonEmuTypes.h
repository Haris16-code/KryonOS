#ifndef KRYON_EMU_TYPES_H
#define KRYON_EMU_TYPES_H

#include <Arduino.h>
#include <stdint.h>
#include "../Hal/Boards/Board.h"

namespace KryonEmu {

// Joypad button bitmasks
enum EmuButton {
    EMU_BTN_NONE   = 0,
    EMU_BTN_UP     = (1 << 0),  // 0x0001
    EMU_BTN_DOWN   = (1 << 1),  // 0x0002
    EMU_BTN_LEFT   = (1 << 2),  // 0x0004
    EMU_BTN_RIGHT  = (1 << 3),  // 0x0008
    EMU_BTN_A      = (1 << 4),  // 0x0010
    EMU_BTN_B      = (1 << 5),  // 0x0020
    EMU_BTN_SELECT = (1 << 6),  // 0x0040
    EMU_BTN_START  = (1 << 7),  // 0x0080
    EMU_BTN_X      = (1 << 8),  // 0x0100
    EMU_BTN_Y      = (1 << 9),  // 0x0200
    EMU_BTN_L      = (1 << 10), // 0x0400
    EMU_BTN_R      = (1 << 11), // 0x0800
};

// Video Scaling Modes
enum ScaleMode {
    SCALE_NEAREST = 0,
    SCALE_ASPECT  = 1,
    SCALE_INTEGER = 2,
    SCALE_STRETCH = 3
};

// Video Post-Processing Filters
enum PostFilter {
    FILTER_NONE      = 0,
    FILTER_SCANLINES = 1,
    FILTER_LCD_GRID  = 2,
    FILTER_GHOSTING  = 3
};

// Video Layer Masks
enum LayerMask {
    LAYER_BG      = (1 << 0),
    LAYER_WINDOW  = (1 << 1),
    LAYER_SPRITES = (1 << 2),
    LAYER_ALL     = 0x07
};

// Link Cable Transports
enum LinkTransport {
    LINK_BLE    = 0,
    LINK_UDP    = 1,
    LINK_UART   = 2,
    LINK_ESPNOW = 3
};

// Engine State
enum EmuState {
    EMU_STATE_UNLOADED = 0,
    EMU_STATE_LOADED,
    EMU_STATE_RUNNING,
    EMU_STATE_PAUSED,
    EMU_STATE_ERROR
};

// Core Metadata
struct CoreInfo {
    const char* id;
    const char* name;
    const char* version;
    const char* supportedExtensions[4];
    uint16_t nativeWidth;
    uint16_t nativeHeight;
    float fps;
};

// Parsed ROM Header Information
struct RomInfo {
    char title[17];
    char region[16];
    char mapper[32];
    uint32_t romSizeKB;
    uint32_t ramSizeKB;
    bool hasBattery;
    bool hasRtc;
    uint32_t crc32;
    char sha1[41];
};

// Engine Telemetry & Profiler Stats
struct EmuStats {
    float fps;
    float coreFps;
    uint32_t frameTimeUs;
    uint32_t dmaTimeUs;
    uint8_t cpuLoadPercent;
    uint32_t psramUsedKB;
    uint32_t freePsramKB;
};

// CPU Register State (Z80 / SM83 for Game Boy)
struct CpuRegisters {
    uint8_t a;
    uint8_t f;
    uint16_t bc;
    uint16_t de;
    uint16_t hl;
    uint16_t sp;
    uint16_t pc;
    bool flagZ;
    bool flagN;
    bool flagH;
    bool flagC;
};

// Cheat code representation
struct CheatEntry {
    char code[24];
    char description[64];
    uint16_t address;
    uint8_t value;
    uint8_t compare;
    bool hasCompare;
    bool enabled;
};

// Physical Key Binding Entry
struct KeyBinding {
    BoardKey hwKey;
    uint16_t emuButton;
    uint8_t port;
};

} // namespace KryonEmu

#endif // KRYON_EMU_TYPES_H
