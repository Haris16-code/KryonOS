#include "LauncherUI.h"
#include "AppStoreUI.h"
#include "SystemIcons.h"
#include "SystemApps/Browser/BrowserApp.h"
#include "SystemApps/Browser/BrowserWasm.h"
#include "../Kernel/Core/HarixKernel.h"
#include "../Kernel/TimeManager.h"
#include "../FileSystem/FileSystem.h"
#include "../Kernel/Services/IPCManager.h"
#include "../Hal/Boards/Board.h"
#include "../Settings/TouchDriver.h"
#include <WiFi.h>
#include <ArduinoJson.h>
#include <LittleFS.h>
#include <SD.h>
#include <esp_task_wdt.h>
#include <esp_heap_caps.h>
#include <math.h>

extern int currentState;
extern int lastState;

TFT_eSPI *LauncherUI::tftInstance = nullptr;
String LauncherUI::appPaths[50];
String LauncherUI::appNames[50];
String LauncherUI::appIconPaths[50];
uint16_t LauncherUI::appIconBg[50];
bool   LauncherUI::appHasIconBg[50];
bool   LauncherUI::appIsFolder[50];
int LauncherUI::appCount = 0;
int LauncherUI::selectedIndex = 0;
int LauncherUI::currentPage = 0;
bool LauncherUI::needsRescan = true;

// ============================================================================
// Responsive Grid Metrics & PSRAM Sprite / 32-Slot LRU Icon Cache
// ============================================================================
static TFT_eSprite* s_gridSprite = nullptr;
static uint16_t*    s_gridBuf = nullptr;
static TFT_eSprite* s_pageSpr[2] = { nullptr, nullptr };
static uint16_t*    s_pageBuf[2] = { nullptr, nullptr };
static int          s_pageCachePage[2] = { -1, -1 };
static int          s_pageCacheSel[2] = { -1, -1 };
static bool         s_pageCacheShowSel[2] = { false, false };

static float    s_gridAnimX = 0.0f;
static float    s_animStartX = 0.0f;
static float    s_animTargetX = 0.0f;
static uint32_t s_animStartMs = 0;
static constexpr uint32_t ANIM_DURATION_MS = 180;
static bool     s_animating = false;
static bool     s_showSelector = false;

static int  s_touchStartX = -1;
static int  s_touchStartY = -1;
static int  s_lastDragX = -1;
static int  s_touchStartPage = 0;
static bool s_isDragging = false;

static String s_barLastTime = "";
static int    s_barLastBat = -1;
static bool   s_barLastChg = false;
static int    s_barLastWifi = -1;

static constexpr int SYS_APP_COUNT = 7;

static constexpr int ICON_CACHE_SLOTS = 32;
struct IconCacheSlot {
    int16_t  itemIdx;       // -1 = empty; 0..6 = system apps; 7+ = user apps
    uint16_t targetSize;
    uint32_t lastUsed;
    uint16_t* pixels;       // PSRAM buffer (targetSize * targetSize)
};
static IconCacheSlot s_iconCache[ICON_CACHE_SLOTS];
static uint32_t s_cacheTick = 0;

struct GridMetrics {
    int sw, sh;
    int topBarH;
    int dockH;
    int dotsH;
    int cols, rows, perPage;
    int cellW, cellH;
    int gridStartX, gridStartY;
    int iconSize;
    int labelFont, labelLineH, labelCharW; // the average width of a letter
};

static GridMetrics computeMetrics(TFT_eSPI* tft) {
    GridMetrics m;
    m.sw = tft ? tft->width() : 320;
    m.sh = tft ? tft->height() : 240;
    m.topBarH = 28;
    m.dockH   = (m.sh < 200) ? 18 : 24;
    m.dotsH   = 0;

    m.cols = (m.sw >= 300) ? 4 : 3;
    if (m.sh >= 280)      m.rows = 3;
    else if (m.sh >= 200) m.rows = 2;
    else                  m.rows = 1;
    m.labelFont = 1;
    m.labelLineH = 10;
    m.labelCharW = 6;
    const bool isLarge = (min(m.sw, m.sh) >= 480); // 480x800 or 800x480: room for the icons in their own size
    if (isLarge) {
        m.cols = m.sw / 120;
        m.rows = (m.sh - m.topBarH - m.dockH) / 140;
        m.labelFont = 2;
        m.labelLineH = 17;
        m.labelCharW = 7;
    }
    m.perPage = m.cols * m.rows;

    if (isLarge)                             m.iconSize = SYS_ICON_SIZE;
    else if (m.sw >= 400)                    m.iconSize = 48;
    else if (m.sw < 300 && m.sh >= 280)      m.iconSize = 40; // 240x320 portrait
    else if (m.sw >= 300 && m.sh >= 200)     m.iconSize = 36; // 320x240 landscape
    else                                     m.iconSize = 28; // 240x135 compact

    int availH = m.sh - m.topBarH - m.dockH - 4;
    m.cellW = (m.sw - 12) / m.cols;
    m.cellH = max(m.iconSize + 18, availH / m.rows);
    m.gridStartX = (m.sw - m.cols * m.cellW) / 2;
    m.gridStartY = 4; // relative to s_gridSprite (starts at y = topBarH)
    return m;
}

static void downscaleRgb565Box(const uint16_t* src, int srcW, int srcH, bool fromProgmem,
                               uint16_t* dst, int dstSize) {
    for (int dy = 0; dy < dstSize; dy++) {
        int sy0 = (dy * srcH) / dstSize;
        int sy1 = ((dy + 1) * srcH) / dstSize;
        if (sy1 <= sy0) sy1 = sy0 + 1;
        if (sy1 > srcH) sy1 = srcH;

        for (int dx = 0; dx < dstSize; dx++) {
            int sx0 = (dx * srcW) / dstSize;
            int sx1 = ((dx + 1) * srcW) / dstSize;
            if (sx1 <= sx0) sx1 = sx0 + 1;
            if (sx1 > srcW) sx1 = srcW;

            uint32_t rSum = 0, gSum = 0, bSum = 0, cnt = 0;
            for (int sy = sy0; sy < sy1; sy++) {
                int rowOff = sy * srcW;
                for (int sx = sx0; sx < sx1; sx++) {
                    uint16_t c = fromProgmem ? pgm_read_word(&src[rowOff + sx]) : src[rowOff + sx];
                    rSum += (c >> 11) & 0x1F;
                    gSum += (c >> 5)  & 0x3F;
                    bSum += c & 0x1F;
                    cnt++;
                }
            }
            if (cnt == 0) cnt = 1;
            uint16_t r = (uint16_t)(rSum / cnt);
            uint16_t g = (uint16_t)(gSum / cnt);
            uint16_t b = (uint16_t)(bSum / cnt);
            dst[dy * dstSize + dx] = (uint16_t)((r << 11) | (g << 5) | b);
        }
    }
}

static uint16_t* getOrLoadCachedIcon(int itemIdx, int targetSize, const String& iconPath) {
    // 1. Cache hit check
    for (int i = 0; i < ICON_CACHE_SLOTS; i++) {
        if (s_iconCache[i].itemIdx == itemIdx &&
            s_iconCache[i].targetSize == (uint16_t)targetSize &&
            s_iconCache[i].pixels != nullptr) {
            s_iconCache[i].lastUsed = ++s_cacheTick;
            return s_iconCache[i].pixels;
        }
    }

    // Determine source (PROGMEM for system apps 0..6, or .raw/.bin file for user apps)
    const uint16_t* progSrc = nullptr;
    if (itemIdx == 0) progSrc = SYS_ICON_STORE;
    else if (itemIdx == 1) progSrc = SYS_ICON_INSTALLER;
    else if (itemIdx == 2) progSrc = SYS_ICON_CLOUD;
    else if (itemIdx == 3) progSrc = BROWSER_ICON_RGB565;
    else if (itemIdx == 4) progSrc = SYS_ICON_HELP;
    else if (itemIdx == 5) progSrc = SYS_ICON_SERVER;
    else if (itemIdx == 6) progSrc = SYS_ICON_SETTINGS;

    if (!progSrc && iconPath.length() == 0) return nullptr;

    // 2. Pick LRU slot
    int slot = 0;
    uint32_t oldest = 0xFFFFFFFF;
    for (int i = 0; i < ICON_CACHE_SLOTS; i++) {
        if (s_iconCache[i].itemIdx == -1 || s_iconCache[i].pixels == nullptr) {
            slot = i;
            break;
        }
        if (s_iconCache[i].lastUsed < oldest) {
            oldest = s_iconCache[i].lastUsed;
            slot = i;
        }
    }

    size_t dstBytes = (size_t)targetSize * (size_t)targetSize * sizeof(uint16_t);
    if (s_iconCache[slot].pixels && s_iconCache[slot].targetSize != (uint16_t)targetSize) {
        free(s_iconCache[slot].pixels);
        s_iconCache[slot].pixels = nullptr;
    }
    if (!s_iconCache[slot].pixels) {
        s_iconCache[slot].pixels = (uint16_t*)heap_caps_malloc(dstBytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        if (!s_iconCache[slot].pixels) {
            s_iconCache[slot].pixels = (uint16_t*)malloc(dstBytes);
        }
    }
    if (!s_iconCache[slot].pixels) return nullptr;

    if (progSrc) {
        downscaleRgb565Box(progSrc, SYS_ICON_SIZE, SYS_ICON_SIZE, true, s_iconCache[slot].pixels, targetSize);
        s_iconCache[slot].itemIdx = (int16_t)itemIdx;
        s_iconCache[slot].targetSize = (uint16_t)targetSize;
        s_iconCache[slot].lastUsed = ++s_cacheTick;
        return s_iconCache[slot].pixels;
    }

    // 3. Load 64x64 (or K565-headered) .raw / .bin file into temporary 8KB PSRAM scratch buffer
    size_t fsz = FileSystem::getFileSize(iconPath.c_str());
    if (fsz < 2048 || fsz > 65536) return nullptr;

    uint8_t* tmpBuf = (uint8_t*)heap_caps_malloc(fsz, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!tmpBuf) tmpBuf = (uint8_t*)malloc(fsz);
    if (!tmpBuf) return nullptr;

    File f = FileSystem::openFile(iconPath.c_str(), "r");
    if (!f) { free(tmpBuf); return nullptr; }
    size_t rd = f.read(tmpBuf, fsz);
    f.close();
    if (rd != fsz) { free(tmpBuf); return nullptr; }

    int srcW = 64, srcH = 64;
    const uint16_t* srcPixels = (const uint16_t*)tmpBuf;
    if (fsz >= 8 && tmpBuf[0] == 'K' && tmpBuf[1] == '5' && tmpBuf[2] == '6' && tmpBuf[3] == '5') {
        srcW = (int)(tmpBuf[4] | (tmpBuf[5] << 8));
        srcH = (int)(tmpBuf[6] | (tmpBuf[7] << 8));
        srcPixels = (const uint16_t*)(tmpBuf + 8);
        if (srcW <= 0 || srcH <= 0 || fsz < 8 + (size_t)srcW * (size_t)srcH * 2) {
            free(tmpBuf);
            return nullptr;
        }
    } else if (fsz == 32 * 32 * 2) {
        srcW = 32; srcH = 32;
    } else if (fsz == 48 * 48 * 2) {
        srcW = 48; srcH = 48;
    } else if (fsz >= 64 * 64 * 2) {
        srcW = 64; srcH = 64;
    } else {
        free(tmpBuf);
        return nullptr;
    }

    downscaleRgb565Box(srcPixels, srcW, srcH, false, s_iconCache[slot].pixels, targetSize);
    free(tmpBuf);

    s_iconCache[slot].itemIdx = (int16_t)itemIdx;
    s_iconCache[slot].targetSize = (uint16_t)targetSize;
    s_iconCache[slot].lastUsed = ++s_cacheTick;
    return s_iconCache[slot].pixels;
}

static String findAppRawIcon(const String& folderPath, const String& jsonIconField) {
    String base = folderPath;
    if (!base.endsWith("/")) base += "/";

    if (jsonIconField.length() > 0) {
        String rel = jsonIconField;
        rel.trim();
        while (rel.startsWith("./")) rel = rel.substring(2);
        while (rel.startsWith("/"))  rel = rel.substring(1);
        String lower = rel;
        lower.toLowerCase();
        if (lower.endsWith(".raw") || lower.endsWith(".bin")) {
            String candidate = base + rel;
            if (FileSystem::exists(candidate.c_str())) return candidate;
        }
    }
    const char* probes[] = { "icon.raw", "icon.bin", "assets/icon.raw", "assets/icon.bin" };
    for (int i = 0; i < 4; i++) {
        String candidate = base + probes[i];
        if (FileSystem::exists(candidate.c_str())) return candidate;
    }
    return "";
}

static int hexNibble(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return 10 + (c - 'a');
    if (c >= 'A' && c <= 'F') return 10 + (c - 'A');
    return -1;
}

static bool parseHexRgb565(const String& rawHex, uint16_t& outColor) {
    String s = rawHex;
    s.trim();
    if (s.startsWith("#")) s = s.substring(1);
    else if (s.startsWith("0x") || s.startsWith("0X")) s = s.substring(2);

    uint8_t r = 0, g = 0, b = 0;
    if (s.length() == 6) {
        int r1 = hexNibble(s[0]), r2 = hexNibble(s[1]);
        int g1 = hexNibble(s[2]), g2 = hexNibble(s[3]);
        int b1 = hexNibble(s[4]), b2 = hexNibble(s[5]);
        if (r1 < 0 || r2 < 0 || g1 < 0 || g2 < 0 || b1 < 0 || b2 < 0) return false;
        r = (uint8_t)((r1 << 4) | r2);
        g = (uint8_t)((g1 << 4) | g2);
        b = (uint8_t)((b1 << 4) | b2);
    } else if (s.length() == 3) {
        int rn = hexNibble(s[0]), gn = hexNibble(s[1]), bn = hexNibble(s[2]);
        if (rn < 0 || gn < 0 || bn < 0) return false;
        r = (uint8_t)((rn << 4) | rn);
        g = (uint8_t)((gn << 4) | gn);
        b = (uint8_t)((bn << 4) | bn);
    } else {
        return false;
    }

    outColor = (uint16_t)(((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3));
    return true;
}

static uint16_t pickAccentColor(const String& name) {
    static const uint16_t kPalette[6] = {
        0x07FF, 0x07E0, 0xFD20, 0xF81F, 0xFFE0, 0x5DDF
    };
    uint32_t h = 0;
    for (size_t i = 0; i < name.length(); i++) h = h * 31 + (uint8_t)name[i];
    return kPalette[h % 6];
}

// ============================================================================
// Lifecycle & Scanning
// ============================================================================
void LauncherUI::requestRescan() {
    needsRescan = true;
    AppStoreUI::requestRescan();   // it shows for each app whether it is installed
}

void LauncherUI::init(TFT_eSPI *tft) {
    tftInstance = tft;
    for (int i = 0; i < ICON_CACHE_SLOTS; i++) {
        s_iconCache[i].itemIdx = -1;
        s_iconCache[i].targetSize = 0;
        s_iconCache[i].lastUsed = 0;
        s_iconCache[i].pixels = nullptr;
    }
}

void LauncherUI::freeRenderCache() {
    if (s_gridSprite) {
        s_gridSprite->deleteSprite();
        delete s_gridSprite;
        s_gridSprite = nullptr;
        s_gridBuf = nullptr;
    }
    for (int i = 0; i < 2; i++) {
        if (s_pageSpr[i]) {
            s_pageSpr[i]->deleteSprite();
            delete s_pageSpr[i];
            s_pageSpr[i] = nullptr;
            s_pageBuf[i] = nullptr;
        }
        s_pageCachePage[i] = -1;
        s_pageCacheSel[i] = -1;
        s_pageCacheShowSel[i] = false;
    }
    for (int i = 0; i < ICON_CACHE_SLOTS; i++) {
        if (s_iconCache[i].pixels) {
            free(s_iconCache[i].pixels);
            s_iconCache[i].pixels = nullptr;
        }
        s_iconCache[i].itemIdx = -1;
    }
}

void LauncherUI::scanLocalApps() {
    appCount = 0;
    IPCManager::clearRegistry();
    for (int i = 0; i < ICON_CACHE_SLOTS; i++) {
        s_iconCache[i].itemIdx = -1;
    }
    s_pageCachePage[0] = -1;
    s_pageCachePage[1] = -1;

    const char* appDirs[] = { "/local/apps/", "/sd/apps/" };
    for (int d = 0; d < 2; d++) {
        if (!FileSystem::exists(appDirs[d])) continue;

        FileEntry entries[50];
        int count = FileSystem::listDirectory(appDirs[d], entries, 50);

        for (int i = 0; i < count && appCount < 50; i++) {
            if (tftInstance) {
                int16_t bootCX = tftInstance->width() / 2;
                int16_t bootCY = tftInstance->height() / 2;
                int fillW = ((i + 1) * 200) / max(1, count);
                tftInstance->fillRect(bootCX - 100, bootCY + 32, fillW, 10, TFT_GREEN);
            }

            String appJsonPath = entries[i].path;
            if (!appJsonPath.endsWith("/")) appJsonPath += "/";
            appJsonPath += "app.json";

            if (FileSystem::exists(appJsonPath.c_str())) {
                String jsonContent = FileSystem::readTextFile(appJsonPath.c_str());
                JsonDocument doc;
                DeserializationError jsonErr = deserializeJson(doc, jsonContent);
                String name = "", pkgName = "", category = "Utility", iconField = "", iconBgField = "";
                std::vector<String> fileAssocs;
                bool allowCompanion = true;

                if (!jsonErr) {
                    name = doc["name"] | "";
                    pkgName = doc["packageName"] | "";
                    category = doc["category"] | "Utility";
                    iconField = doc["icon"] | "";
                    iconBgField = doc["iconBg"] | "";
                    if (doc["fileAssociations"].is<JsonArray>()) {
                        for (JsonVariant v : doc["fileAssociations"].as<JsonArray>()) {
                            fileAssocs.push_back(v.as<String>());
                        }
                    }
                    if (doc.containsKey("allowCompanionLaunch")) {
                        allowCompanion = doc["allowCompanionLaunch"].as<bool>();
                    }
                } else {
                    name = FileSystem::parseJsonValue(jsonContent, "name");
                    pkgName = FileSystem::parseJsonValue(jsonContent, "packageName");
                    category = FileSystem::parseJsonValue(jsonContent, "category");
                    iconField = FileSystem::parseJsonValue(jsonContent, "icon");
                    iconBgField = FileSystem::parseJsonValue(jsonContent, "iconBg");
                    if (category.length() == 0) category = "Utility";
                }

                if (name.length() > 0) {
                    bool duplicate = false;
                    for (int j = 0; j < appCount; j++) {
                        if (appNames[j] == name) { duplicate = true; break; }
                    }
                    if (!duplicate) {
                        appPaths[appCount] = entries[i].path;
                        appNames[appCount] = name;
                        appIconPaths[appCount] = findAppRawIcon(entries[i].path, iconField);
                        uint16_t parsedBg = 0;
                        appHasIconBg[appCount] = parseHexRgb565(iconBgField, parsedBg);
                        appIconBg[appCount] = parsedBg;
                        appIsFolder[appCount] = true;
                        appCount++;
                    }
                    String targetId = (pkgName.length() > 0) ? pkgName : name;
                    IPCManager::registerApp(targetId, entries[i].path, name, category, fileAssocs, allowCompanion);
                }
            } else {
                String fname = entries[i].name;
                if (fname.endsWith(".js") || fname.endsWith(".wasm") || fname.endsWith(".aot")) {
                    bool duplicate = false;
                    for (int j = 0; j < appCount; j++) {
                        if (appNames[j] == fname) { duplicate = true; break; }
                    }
                    if (!duplicate) {
                        appPaths[appCount] = entries[i].path;
                        appNames[appCount] = fname;
                        appIconPaths[appCount] = "";
                        appHasIconBg[appCount] = false;
                        appIconBg[appCount] = 0;
                        appIsFolder[appCount] = false;
                        appCount++;
                    }
                }
            }
        }
    }
}

// ============================================================================
// Matching AndroidGrid Top Status Bar (0x10A2 Panel + Cyan Accent)
// ============================================================================
static void drawMatchingTopBar(TFT_eSPI* tft) {
    if (!tft) return;
    int sw = tft->width();
    const uint16_t C_PANEL = 0x10A2;

    tft->resetViewport();
    tft->setSwapBytes(false);
    tft->fillRect(0, 0, sw, 27, C_PANEL);
    tft->drawFastHLine(0, 27, sw, TFT_CYAN);

    // Left: status dot + title
    tft->fillCircle(12, 13, 4, TFT_GREEN);
    tft->setTextDatum(ML_DATUM);
    tft->setTextColor(TFT_WHITE, C_PANEL);
    tft->drawString((sw < 260) ? "Kryon" : "KryonOS", 21, 13, (sw < 260) ? 1 : 2);

    // Center: HH:MM clock
    String timeStr = TimeManager::getFormattedTime();
    if (timeStr.length() > 5 && timeStr.indexOf(':') == 2 && timeStr.lastIndexOf(':') == 5) {
        timeStr = timeStr.substring(0, 5);
    }
    s_barLastTime = timeStr;
    tft->setTextDatum(MC_DATUM);
    tft->setTextColor(TFT_WHITE, C_PANEL);
    tft->drawString(timeStr, sw / 2, 14, (sw < 260) ? 1 : 2);

    // Right: Battery + Charging bolt + WiFi bars
    int batW = 18, batH = 10;
    int batX = sw - 8 - batW - 2;
    int batY = 9;
    tft->drawRoundRect(batX, batY, batW, batH, 2, TFT_WHITE);
    tft->fillRect(batX + batW, batY + 3, 2, 4, TFT_WHITE);

    int pct = getBatteryPercent();
    if (pct < 0) pct = 0;
    if (pct > 100) pct = 100;
    s_barLastBat = pct;

    int fillW = map(pct, 0, 100, 0, batW - 4);
    uint16_t batColor = (pct > 50) ? TFT_GREEN : ((pct > 20) ? TFT_YELLOW : TFT_RED);
    if (fillW > 0) tft->fillRect(batX + 2, batY + 2, fillW, batH - 4, batColor);

    bool charging = isChargerConnected();
    s_barLastChg = charging;
    int curRight = batX - 4;

    if (charging) {
        int bx = curRight - 7, by = 8;
        tft->drawLine(bx + 4, by + 1, bx + 1, by + 6, TFT_YELLOW);
        tft->drawLine(bx + 1, by + 6, bx + 5, by + 6, TFT_YELLOW);
        tft->drawLine(bx + 5, by + 6, bx + 2, by + 11, TFT_YELLOW);
        curRight = bx - 3;
    }

    tft->setTextDatum(MR_DATUM);
    tft->setTextColor(TFT_WHITE, C_PANEL);
    char pctBuf[8];
    snprintf(pctBuf, sizeof(pctBuf), "%d%%", pct);
    tft->drawString(pctBuf, curRight, 14, 1);
    curRight -= (tft->textWidth(pctBuf, 1) + 6);

    int wifiX = curRight - 12;
    int bars = 0;
    if (WiFi.status() == WL_CONNECTED) {
        int rssi = WiFi.RSSI();
        bars = (rssi > -60) ? 4 : ((rssi > -70) ? 3 : ((rssi > -80) ? 2 : 1));
        for (int b = 0; b < 4; b++) {
            int bH = 3 + b * 2;
            tft->fillRect(wifiX + b * 3, 19 - bH, 2, bH, (b < bars) ? TFT_GREEN : TFT_DARKGREY);
        }
    } else {
        for (int b = 0; b < 4; b++) {
            int bH = 3 + b * 2;
            tft->fillRect(wifiX + b * 3, 19 - bH, 2, bH, TFT_DARKGREY);
        }
        tft->drawLine(wifiX, 19, wifiX + 11, 10, TFT_RED);
    }
    s_barLastWifi = bars;
    tft->setTextDatum(TL_DATUM);
}

void LauncherUI::updateStatusBar() {
    if (!tftInstance || s_isDragging || s_animating) return;

    String timeStr = TimeManager::getFormattedTime();
    if (timeStr.length() > 5 && timeStr.indexOf(':') == 2 && timeStr.lastIndexOf(':') == 5) {
        timeStr = timeStr.substring(0, 5);
    }
    int pct = getBatteryPercent();
    if (pct < 0) pct = 0;
    if (pct > 100) pct = 100;
    bool charging = isChargerConnected();
    int bars = 0;
    if (WiFi.status() == WL_CONNECTED) {
        int rssi = WiFi.RSSI();
        bars = (rssi > -60) ? 4 : ((rssi > -70) ? 3 : ((rssi > -80) ? 2 : 1));
    }

    if (timeStr != s_barLastTime || pct != s_barLastBat || charging != s_barLastChg || bars != s_barLastWifi) {
        drawMatchingTopBar(tftInstance);
    }
}

bool LauncherUI::isAnimatingOrDragging() {
    return s_animating || s_isDragging;
}

// ============================================================================
// AndroidGrid Rendering (PSRAM Sprite + Pre-Warmed RGB565 Cache)
// ============================================================================
static void blitIconTransparent(uint16_t* dstBuf, int dstW, int dstH,
                                int ix, int iy, int sz, const uint16_t* px) {
    if (!dstBuf || !px) return;
    for (int dy = 0; dy < sz; dy++) {
        int py = iy + dy;
        if (py < 0 || py >= dstH) continue;
        uint16_t* dstRow = dstBuf + py * dstW;
        const uint16_t* srcRow = px + dy * sz;
        for (int dx = 0; dx < sz; dx++) {
            int pxx = ix + dx;
            if (pxx < 0 || pxx >= dstW) continue;
            uint16_t c = srcRow[dx];
            if (c != 0x0000) {
                dstRow[pxx] = (uint16_t)((c >> 8) | (c << 8));
            }
        }
    }
}

void LauncherUI::drawGridPage(TFT_eSprite* spr, uint16_t* sprBuf, int sprW, int sprH, int page) {
    GridMetrics m = computeMetrics(tftInstance);
    int totalItems = SYS_APP_COUNT + appCount;
    int start = page * m.perPage;

    static const char* sysNames[SYS_APP_COUNT] = {
        "App Store", "App Installer", "KryonCloud", "Web Browser", "Help", "WebServer", "Settings"
    };

    const uint16_t C_BG = 0x0821;
    const uint16_t C_SEL = 0x1925;

    for (int slot = 0; slot < m.perPage; slot++) {
        int idx = start + slot;
        if (idx >= totalItems) break;

        int col = slot % m.cols;
        int row = slot / m.cols;
        int cellX = m.gridStartX + col * m.cellW;
        int cellY = m.gridStartY + row * m.cellH;

        bool isSel = false; // Selection border is composited dynamically for zero-lag navigation
        const char* rawLabel = (idx < SYS_APP_COUNT) ? sysNames[idx] : appNames[idx - SYS_APP_COUNT].c_str();
        const String& iconPath = (idx < SYS_APP_COUNT) ? String("") : appIconPaths[idx - SYS_APP_COUNT];

        if (isSel) {
            spr->fillRoundRect(cellX + 2, cellY + 1, m.cellW - 4, m.cellH - 3, 8, C_SEL);
            spr->drawRoundRect(cellX + 2, cellY + 1, m.cellW - 4, m.cellH - 3, 8, TFT_CYAN);
        }

        int ix = cellX + (m.cellW - m.iconSize) / 2;
        int iy = cellY + 4;
        int cornerR = max(6, m.iconSize / 5);
        uint16_t* iconPx = getOrLoadCachedIcon(idx, m.iconSize, iconPath);
        if (iconPx) {
            if (idx == 3) {
                spr->fillRoundRect(ix, iy, m.iconSize, m.iconSize, cornerR, BROWSER_ICON_BG);
            } else if (idx >= SYS_APP_COUNT) {
                int uIdx = idx - SYS_APP_COUNT;
                uint16_t accent = pickAccentColor(rawLabel);
                if (appHasIconBg[uIdx]) {
                    spr->fillRoundRect(ix, iy, m.iconSize, m.iconSize, cornerR, appIconBg[uIdx]);
                } else {
                    spr->fillRoundRect(ix, iy, m.iconSize, m.iconSize, cornerR, 0x10A3);
                    spr->drawRoundRect(ix, iy, m.iconSize, m.iconSize, cornerR, accent);
                }
            }
            if (sprBuf) {
                blitIconTransparent(sprBuf, sprW, sprH, ix, iy, m.iconSize, iconPx);
            } else {
                spr->setSwapBytes(true);
                spr->pushImage(ix, iy, m.iconSize, m.iconSize, iconPx);
            }
        } else {
            uint16_t accent = (idx < SYS_APP_COUNT) ? TFT_GREEN : pickAccentColor(rawLabel);
            bool hasCustomBg = (idx >= SYS_APP_COUNT) && appHasIconBg[idx - SYS_APP_COUNT];
            uint16_t tileBg = hasCustomBg ? appIconBg[idx - SYS_APP_COUNT] : 0x10A3;
            uint16_t borderCol = hasCustomBg ? tileBg : accent;
            uint16_t textCol = hasCustomBg ? TFT_WHITE : accent;
            spr->fillRoundRect(ix, iy, m.iconSize, m.iconSize, cornerR, borderCol);
            spr->fillRoundRect(ix + 2, iy + 2, m.iconSize - 4, m.iconSize - 4, max(4, cornerR - 2), tileBg);
            char mono[2] = { 'A', '\0' };
            if (rawLabel[0]) {
                char c = rawLabel[0];
                if (c >= 'a' && c <= 'z') c = (char)(c - 32);
                mono[0] = c;
            }
            spr->setTextDatum(MC_DATUM);
            spr->setTextColor(textCol, tileBg);
            spr->drawString(mono, ix + m.iconSize / 2, iy + m.iconSize / 2, m.iconSize >= 64 ? 4 : 2);
        }

        // Word-wrapped multi-line label (fits cleanly inside cellH without clipping)
        int labelTopY = iy + m.iconSize + 3;
        int availTextH = (cellY + m.cellH - 2) - labelTopY;
        int lineStep = m.labelLineH;
        int maxLines = max(1, min(3, availTextH / lineStep));
        int lineMaxChars = max(6, min(22, (m.cellW - 4) / m.labelCharW));

        spr->setTextDatum(TC_DATUM);
        spr->setTextColor(isSel ? TFT_WHITE : TFT_LIGHTGREY, isSel ? C_SEL : C_BG);

        const char* p = rawLabel;
        for (int line = 0; line < maxLines && *p; line++) {
            while (*p == ' ') p++;
            if (!*p) break;

            int take = 0;
            int lastBreak = -1;
            while (p[take] && take < lineMaxChars) {
                if (p[take] == ' ' || p[take] == '-' || p[take] == '_') {
                    lastBreak = take;
                }
                take++;
            }

            bool hasMore = (p[take] != '\0');
            if (hasMore && line < maxLines - 1 && lastBreak > 0) {
                take = (p[lastBreak] == ' ') ? lastBreak : (lastBreak + 1);
            }

            char lineBuf[24];
            memcpy(lineBuf, p, (size_t)take);
            lineBuf[take] = '\0';

            // Trim trailing spaces
            while (take > 0 && lineBuf[take - 1] == ' ') {
                lineBuf[--take] = '\0';
            }

            // If this is the last allowed line and more text remains, add '.'
            if (line == maxLines - 1 && p[take] != '\0' && take >= lineMaxChars && lineMaxChars > 1) {
                lineBuf[lineMaxChars - 1] = '.';
                lineBuf[lineMaxChars] = '\0';
            }

            spr->drawString(lineBuf, cellX + m.cellW / 2, labelTopY + line * lineStep, m.labelFont);
            p += take;
        }
    }
}

static int ensurePageSprite(TFT_eSPI* tft, int page, int gridW, int gridH, int currentPg, int selIdx) {
    (void)selIdx;
    for (int i = 0; i < 2; i++) {
        if (s_pageSpr[i] && s_pageBuf[i] && s_pageCachePage[i] == page) {
            return i;
        }
    }

    int slot = (s_pageCachePage[0] == currentPg && s_pageCachePage[1] != currentPg) ? 1 : 0;
    if (!s_pageSpr[slot]) {
        s_pageSpr[slot] = new TFT_eSprite(tft);
        if (!s_pageSpr[slot]) return -1;
        s_pageSpr[slot]->setColorDepth(16);
        s_pageBuf[slot] = (uint16_t*)s_pageSpr[slot]->createSprite(gridW, gridH);
        if (!s_pageBuf[slot]) {
            delete s_pageSpr[slot];
            s_pageSpr[slot] = nullptr;
            return -1;
        }
    }

    s_pageSpr[slot]->fillSprite(0x0821);
    LauncherUI::drawGridPage(s_pageSpr[slot], s_pageBuf[slot], gridW, gridH, page);
    s_pageCachePage[slot] = page;
    s_pageCacheShowSel[slot] = s_showSelector;
    s_pageCacheSel[slot] = -1;
    return slot;
}

static void drawFooterBar(TFT_eSPI* tft, const GridMetrics& m, int curPage, int totalPages) {
    if (!tft) return;
    const uint16_t C_PANEL = 0x10A2;
    int dockY = m.sh - m.dockH;

    tft->resetViewport();
    tft->setSwapBytes(false);
    tft->fillRect(0, dockY, m.sw, m.dockH, C_PANEL);
    tft->drawFastHLine(0, dockY, m.sw, 0x2965);

    int arrowW = 32;
    tft->setTextDatum(MC_DATUM);
    tft->setTextColor(curPage > 0 ? TFT_CYAN : 0x39E7, C_PANEL);
    tft->drawString("<", arrowW / 2 + 4, dockY + m.dockH / 2, 2);

    tft->setTextColor((curPage + 1 < totalPages) ? TFT_CYAN : 0x39E7, C_PANEL);
    tft->drawString(">", m.sw - arrowW / 2 - 4, dockY + m.dockH / 2, 2);

    int dotSpan = totalPages * 12;
    int dotStartX = (m.sw - dotSpan) / 2;
    int dotsY = dockY + m.dockH / 2;
    for (int d = 0; d < totalPages; d++) {
        tft->fillCircle(dotStartX + d * 12 + 4, dotsY, (d == curPage) ? 4 : 2,
                        (d == curPage) ? TFT_CYAN : 0x39E7);
    }
    tft->setTextDatum(TL_DATUM);
}

void LauncherUI::drawGridFrame(bool drawTopBar, bool drawDock) {
    if (!tftInstance) return;
    GridMetrics m = computeMetrics(tftInstance);

    if (drawTopBar) {
        drawMatchingTopBar(tftInstance);
    }

    int totalItems = SYS_APP_COUNT + appCount;
    int totalPages = max(1, (totalItems + m.perPage - 1) / m.perPage);
    if (currentPage >= totalPages) currentPage = totalPages - 1;

    if (drawDock) {
        drawFooterBar(tftInstance, m, currentPage, totalPages);
    }

    int gridH = m.sh - m.topBarH - m.dockH;
#if defined(TARGET_CYD_35C)
    // ESP32-3248S035C has no PSRAM; skip 274KB sprite allocation attempts and draw directly
    if (!s_isDragging && fabsf(s_gridAnimX - (float)(-currentPage * m.sw)) < 0.5f) {
        GridMetrics gm = computeMetrics(tftInstance);
        int totalItems = SYS_APP_COUNT + appCount;
        int start = currentPage * gm.perPage;
        static const char* sysNames[SYS_APP_COUNT] = {
            "App Store", "App Installer", "KryonCloud", "Web Browser", "Help", "WebServer", "Settings"
        };
        const uint16_t C_BG = 0x0821;
        const uint16_t C_SEL = 0x1925;
        tftInstance->resetViewport();
        tftInstance->setSwapBytes(false);
        tftInstance->fillRect(0, m.topBarH, m.sw, gridH, C_BG);
        for (int slot = 0; slot < gm.perPage; slot++) {
            int idx = start + slot;
            if (idx >= totalItems) break;
            int col = slot % gm.cols;
            int row = slot / gm.cols;
            int cellX = gm.gridStartX + col * gm.cellW;
            int cellY = m.topBarH + gm.gridStartY + row * gm.cellH;
            bool isSel = s_showSelector && (idx == selectedIndex);
            const char* rawLabel = (idx < SYS_APP_COUNT) ? sysNames[idx] : appNames[idx - SYS_APP_COUNT].c_str();
            const String& iconPath = (idx < SYS_APP_COUNT) ? String("") : appIconPaths[idx - SYS_APP_COUNT];
            if (isSel) {
                tftInstance->fillRoundRect(cellX + 2, cellY + 1, gm.cellW - 4, gm.cellH - 3, 8, C_SEL);
                tftInstance->drawRoundRect(cellX + 2, cellY + 1, gm.cellW - 4, gm.cellH - 3, 8, TFT_CYAN);
            }
            int ix = cellX + (gm.cellW - gm.iconSize) / 2;
            int iy = cellY + 4;
            int cornerR = max(6, gm.iconSize / 5);
            uint16_t* iconPx = getOrLoadCachedIcon(idx, gm.iconSize, iconPath);
            if (iconPx) {
                if (idx == 3) {
                    tftInstance->fillRoundRect(ix, iy, gm.iconSize, gm.iconSize, cornerR, BROWSER_ICON_BG);
                } else if (idx >= SYS_APP_COUNT) {
                    int uIdx = idx - SYS_APP_COUNT;
                    uint16_t accent = pickAccentColor(rawLabel);
                    if (appHasIconBg[uIdx]) tftInstance->fillRoundRect(ix, iy, gm.iconSize, gm.iconSize, cornerR, appIconBg[uIdx]);
                    else { tftInstance->fillRoundRect(ix, iy, gm.iconSize, gm.iconSize, cornerR, 0x10A3); tftInstance->drawRoundRect(ix, iy, gm.iconSize, gm.iconSize, cornerR, accent); }
                }
                tftInstance->setSwapBytes(true);
                tftInstance->pushImage(ix, iy, gm.iconSize, gm.iconSize, iconPx, (uint16_t)0x0000);
                tftInstance->setSwapBytes(false);
            } else {
                uint16_t accent = (idx < SYS_APP_COUNT) ? TFT_GREEN : pickAccentColor(rawLabel);
                bool hasCustomBg = (idx >= SYS_APP_COUNT) && appHasIconBg[idx - SYS_APP_COUNT];
                uint16_t tileBg = hasCustomBg ? appIconBg[idx - SYS_APP_COUNT] : 0x10A3;
                uint16_t borderCol = hasCustomBg ? tileBg : accent;
                uint16_t textCol = hasCustomBg ? TFT_WHITE : accent;
                tftInstance->fillRoundRect(ix, iy, gm.iconSize, gm.iconSize, cornerR, borderCol);
                tftInstance->fillRoundRect(ix + 2, iy + 2, gm.iconSize - 4, gm.iconSize - 4, max(4, cornerR - 2), tileBg);
                char mono[2] = { 'A', '\0' };
                if (rawLabel[0]) {
                    char c = rawLabel[0];
                    if (c >= 'a' && c <= 'z') c = (char)(c - 32);
                    mono[0] = c;
                }
                tftInstance->setTextDatum(MC_DATUM);
                tftInstance->setTextColor(textCol, tileBg);
                tftInstance->drawString(mono, ix + gm.iconSize / 2, iy + gm.iconSize / 2, 2);
            }
            int labelTopY = iy + gm.iconSize + 3;
            int availTextH = (cellY + gm.cellH - 2) - labelTopY;
            int maxLines = max(1, min(3, availTextH / 10));
            int lineMaxChars = max(6, min(22, (gm.cellW - 4) / 6));
            tftInstance->setTextDatum(TC_DATUM);
            tftInstance->setTextColor(isSel ? TFT_WHITE : TFT_LIGHTGREY, isSel ? C_SEL : C_BG);
            const char* p = rawLabel;
            for (int line = 0; line < maxLines && *p; line++) {
                while (*p == ' ') p++;
                if (!*p) break;
                int take = 0, lastBreak = -1;
                while (p[take] && take < lineMaxChars) {
                    if (p[take] == ' ' || p[take] == '-' || p[take] == '_') lastBreak = take;
                    take++;
                }
                if (p[take] != '\0' && line < maxLines - 1 && lastBreak > 0) {
                    take = (p[lastBreak] == ' ') ? lastBreak : (lastBreak + 1);
                }
                char lineBuf[24];
                memcpy(lineBuf, p, (size_t)take);
                lineBuf[take] = '\0';
                while (take > 0 && lineBuf[take - 1] == ' ') lineBuf[--take] = '\0';
                if (line == maxLines - 1 && p[take] != '\0' && take >= lineMaxChars && lineMaxChars > 1) {
                    lineBuf[lineMaxChars - 1] = '.';
                    lineBuf[lineMaxChars] = '\0';
                }
                tftInstance->drawString(lineBuf, cellX + gm.cellW / 2, labelTopY + line * 10, 1);
                p += take;
            }
        }
        tftInstance->setTextDatum(TL_DATUM);
    }
    return;
#endif
    if (!s_gridSprite) {
        s_gridSprite = new TFT_eSprite(tftInstance);
        if (s_gridSprite) {
            s_gridSprite->setColorDepth(16);
            s_gridBuf = (uint16_t*)s_gridSprite->createSprite(m.sw, gridH);
            if (!s_gridBuf) {
                delete s_gridSprite;
                s_gridSprite = nullptr;
            }
        }
    }

    // Static fast path: push cached page sprite directly (or composite selection border in RAM)
    if (!s_isDragging && fabsf(s_gridAnimX - (float)(-currentPage * m.sw)) < 0.5f) {
        int slot = ensurePageSprite(tftInstance, currentPage, m.sw, gridH, currentPage, selectedIndex);
        if (slot >= 0) {
            tftInstance->resetViewport();
            tftInstance->setSwapBytes(false);
            if (s_showSelector && s_gridSprite && s_gridBuf && s_pageBuf[slot]) {
                int localSlot = selectedIndex - currentPage * m.perPage;
                memcpy(s_gridBuf, s_pageBuf[slot], (size_t)m.sw * gridH * sizeof(uint16_t));
                if (localSlot >= 0 && localSlot < m.perPage) {
                    int col = localSlot % m.cols;
                    int row = localSlot / m.cols;
                    int cellX = m.gridStartX + col * m.cellW;
                    int cellY = m.gridStartY + row * m.cellH;
                    s_gridSprite->drawRoundRect(cellX + 2, cellY + 1, m.cellW - 4, m.cellH - 3, 8, TFT_CYAN);
                    s_gridSprite->drawRoundRect(cellX + 3, cellY + 2, m.cellW - 6, m.cellH - 5, 7, TFT_CYAN);
                }
                s_gridSprite->pushSprite(0, m.topBarH);
            } else {
                s_pageSpr[slot]->pushSprite(0, m.topBarH);
            }
            return;
        }
    }

    if (!s_gridSprite || !s_gridBuf) return;

    int offsetPx = (int)roundf(s_gridAnimX);
    int leftPage = (int)floorf(-s_gridAnimX / (float)m.sw);
    int p0 = max(0, leftPage);
    int p1 = min(totalPages - 1, leftPage + 1);

    int slot0 = ensurePageSprite(tftInstance, p0, m.sw, gridH, currentPage, selectedIndex);
    int slot1 = (p1 != p0) ? ensurePageSprite(tftInstance, p1, m.sw, gridH, currentPage, selectedIndex) : -1;

    const uint16_t bgSwapped = (uint16_t)((0x0821 >> 8) | (0x0821 << 8));
    bool needFill = (offsetPx > 0) || (offsetPx + totalPages * m.sw < m.sw);

    for (int y = 0; y < gridH; y++) {
        uint16_t* dstRow = s_gridBuf + y * m.sw;
        if (needFill) {
            for (int x = 0; x < m.sw; x++) dstRow[x] = bgSwapped;
        }
        if (slot0 >= 0) {
            int dx0 = offsetPx + p0 * m.sw;
            int cStart = max(0, dx0);
            int cEnd = min(m.sw, dx0 + m.sw);
            if (cEnd > cStart) {
                int sStart = cStart - dx0;
                memcpy(dstRow + cStart, s_pageBuf[slot0] + y * m.sw + sStart, (size_t)(cEnd - cStart) * 2);
            }
        }
        if (slot1 >= 0) {
            int dx1 = offsetPx + p1 * m.sw;
            int cStart = max(0, dx1);
            int cEnd = min(m.sw, dx1 + m.sw);
            if (cEnd > cStart) {
                int sStart = cStart - dx1;
                memcpy(dstRow + cStart, s_pageBuf[slot1] + y * m.sw + sStart, (size_t)(cEnd - cStart) * 2);
            }
        }
    }

    tftInstance->resetViewport();
    tftInstance->setSwapBytes(false);
    s_gridSprite->pushSprite(0, m.topBarH);
}

static void startPageAnimation(int targetPage, int sw, int totalPages, TFT_eSPI* tft, const GridMetrics& m) {
    // Pre-render target page before starting the animation timer so frame 1 doesn't stall
    int gridH = m.sh - m.topBarH - m.dockH;
    ensurePageSprite(tft, targetPage, sw, gridH, targetPage, 0);
    s_animStartX = s_gridAnimX;
    s_animTargetX = -(float)(targetPage * sw);
    s_animStartMs = millis();
    s_animating = true;
    drawFooterBar(tft, m, targetPage, totalPages);
}

void LauncherUI::draw() {
    if (!tftInstance) return;
    GridMetrics m = computeMetrics(tftInstance);

    if (needsRescan) {
        scanLocalApps();
        needsRescan = false;
    }

    s_showSelector = false;
    s_pageCachePage[0] = -1;
    s_pageCachePage[1] = -1;

    int totalItems = SYS_APP_COUNT + appCount;
    int totalPages = max(1, (totalItems + m.perPage - 1) / m.perPage);
    if (selectedIndex >= totalItems) selectedIndex = max(0, totalItems - 1);
    currentPage = selectedIndex / m.perPage;
    if (currentPage >= totalPages) currentPage = totalPages - 1;
    s_gridAnimX = -(float)(currentPage * m.sw);
    s_animating = false;

    // Pre-warm current & adjacent pages into PSRAM icon cache
    for (int p = max(0, currentPage - 1); p <= min(totalPages - 1, currentPage + 1); p++) {
        int start = p * m.perPage;
        for (int s = 0; s < m.perPage && start + s < totalItems; s++) {
            int idx = start + s;
            String ip = (idx < SYS_APP_COUNT) ? String("") : appIconPaths[idx - SYS_APP_COUNT];
            getOrLoadCachedIcon(idx, m.iconSize, ip);
        }
    }

    drawGridFrame(true, true);

    // Pre-render next page into second PSRAM sprite slot so the first swipe is 100% smooth
    if (totalPages > 1) {
        int nextPg = (currentPage + 1 < totalPages) ? (currentPage + 1) : 0;
        int gridH = m.sh - m.topBarH - m.dockH;
        ensurePageSprite(tftInstance, nextPg, m.sw, gridH, currentPage, selectedIndex);
    }
}

void LauncherUI::tickAnimation() {
    if (!s_animating || !tftInstance || s_isDragging) return;
    uint32_t elapsed = millis() - s_animStartMs;
    if (elapsed >= ANIM_DURATION_MS) {
        s_gridAnimX = s_animTargetX;
        s_animating = false;
        drawGridFrame(false, true);
        return;
    }
    float t = (float)elapsed / (float)ANIM_DURATION_MS;
    float inv = 1.0f - t;
    float ease = 1.0f - inv * inv * inv; // Cubic ease-out
    s_gridAnimX = s_animStartX + (s_animTargetX - s_animStartX) * ease;
    drawGridFrame(false, false);
}

// ============================================================================
// App Launching
// ============================================================================
static void runApp(TFT_eSPI* tft, const String& path, bool isFolder) {
    currentState = 2; // STATE_RUN_APP
    LauncherUI::freeRenderCache();

    String currentPath = path;
    bool currentIsFolder = isFolder;

    while (true) {
        tft->fillScreen(TFT_BLACK);
        tft->setTextDatum(TL_DATUM);

        String filePath;
        if (currentIsFolder) {
            String baseDir = currentPath;
            if (!baseDir.endsWith("/")) baseDir += "/";
            String mainEntry = "main.js";
            String appJsonPath = baseDir + "app.json";
            if (FileSystem::exists(appJsonPath.c_str())) {
                String jsonStr = FileSystem::readTextFile(appJsonPath.c_str());
                String parsedMain = FileSystem::parseJsonValue(jsonStr, "main");
                if (parsedMain.length() > 0) mainEntry = parsedMain;
            }
            filePath = baseDir + mainEntry;
        } else {
            filePath = currentPath;
        }

        String appId = "";
        for (const auto& app : IPCManager::getRegisteredApps()) {
            if (app.appPath == currentPath || currentPath.startsWith(app.appPath)) {
                appId = app.appId;
                break;
            }
        }
        IPCManager::setCurrentAppId(appId);

        HarixKernel::runFile(filePath.c_str());

        if (IPCManager::hasPendingLaunch()) {
            currentPath = IPCManager::getPendingAppPath();
            currentIsFolder = true;
            IPCManager::clearPendingLaunch();
            continue;
        }
        break;
    }

    if (HarixKernel::consumeExplicitExit()) {
        uint16_t ftx = 0, fty = 0;
        while (TouchDriver::getTouch(&ftx, &fty)) { delay(10); esp_task_wdt_reset(); }
        currentState = 0;
        lastState = -1;
        return;
    }

    int16_t sw = tft ? tft->width() : 320;
    tft->fillRoundRect(sw - 40, 0, 40, 30, 5, TFT_RED);
    tft->setTextColor(TFT_WHITE, TFT_RED);
    tft->setTextDatum(MC_DATUM);
    tft->drawString("X", sw - 20, 15, 2);

    // Wait for the tap that exited the app loop to fully release before
    // main.cpp listens for the confirmation tap on the "X" button.
    uint16_t ftx = 0, fty = 0;
    while (TouchDriver::getTouch(&ftx, &fty)) {
        delay(10);
        esp_task_wdt_reset();
    }
    delay(60);
    while (TouchDriver::getTouch(&ftx, &fty)) {
        delay(10);
        esp_task_wdt_reset();
    }
}

void LauncherUI::launchItem(int itemIdx) {
    int totalItems = SYS_APP_COUNT + appCount;
    if (itemIdx < 0 || itemIdx >= totalItems) return;

    if (itemIdx == 0)      { freeRenderCache(); currentState = 13; } // STATE_APP_STORE
    else if (itemIdx == 1) { freeRenderCache(); currentState = 3;  } // STATE_INSTALLER
    else if (itemIdx == 2) { freeRenderCache(); currentState = 16; } // STATE_KRYON_CLOUD
    else if (itemIdx == 3) { BrowserApp::launch(tftInstance);     } // Core Web Browser
    else if (itemIdx == 4) { freeRenderCache(); currentState = 14; } // STATE_HELP_CENTER
    else if (itemIdx == 5) { freeRenderCache(); currentState = 5;  } // STATE_WEB_APP
    else if (itemIdx == 6) { freeRenderCache(); currentState = 1;  } // STATE_SETTINGS
    else {
        int appIdx = itemIdx - SYS_APP_COUNT;
        runApp(tftInstance, appPaths[appIdx], appIsFolder[appIdx]);
    }
}

// ============================================================================
// Touch Swipe & Trackball / Keyboard Input
// ============================================================================
void LauncherUI::handleTouch(uint16_t x, uint16_t y) {
    if (!tftInstance) return;
    GridMetrics m = computeMetrics(tftInstance);
    int totalItems = SYS_APP_COUNT + appCount;
    int totalPages = max(1, (totalItems + m.perPage - 1) / m.perPage);

    s_touchStartX = -1;
    s_touchStartY = -1;
    s_lastDragX = -1;
    s_isDragging = false;

    s_showSelector = false;

    // Minimal footer bar (<  dots  >)
    int dockTop = m.sh - m.dockH;
    if ((int)y >= dockTop) {
        if ((int)x < 48) {
            if (currentPage > 0) {
                currentPage--;
                selectedIndex = currentPage * m.perPage;
                startPageAnimation(currentPage, m.sw, totalPages, tftInstance, m);
            }
        } else if ((int)x >= m.sw - 48) {
            if (currentPage + 1 < totalPages) {
                currentPage++;
                selectedIndex = currentPage * m.perPage;
                startPageAnimation(currentPage, m.sw, totalPages, tftInstance, m);
            }
        }
        return;
    }

    if ((int)y >= m.topBarH && (int)y < dockTop) {
        s_touchStartX = (int)x;
        s_touchStartY = (int)y;
        s_lastDragX = (int)x;
        s_touchStartPage = currentPage;
        s_isDragging = false;
        s_animating = false;
    }
}

void LauncherUI::handleTouchMove(uint16_t x, uint16_t y) {
    if (!tftInstance || s_touchStartX < 0) return;
    if (s_lastDragX >= 0 && abs((int)x - s_lastDragX) < 2) return;

    GridMetrics m = computeMetrics(tftInstance);
    int totalItems = SYS_APP_COUNT + appCount;
    int totalPages = max(1, (totalItems + m.perPage - 1) / m.perPage);

    int dx = (int)x - s_touchStartX;
    if (abs(dx) >= 6) s_isDragging = true;
    s_lastDragX = (int)x;

    if (s_isDragging) {
        float minX = -(float)((totalPages - 1) * m.sw) - 24.0f;
        float nx = -(float)(s_touchStartPage * m.sw) + (float)dx;
        if (nx > 24.0f) nx = 24.0f;
        if (nx < minX) nx = minX;
        s_gridAnimX = nx;
        drawGridFrame(false, false);
    }
    (void)y;
}

void LauncherUI::handleTouchRelease() {
    if (!tftInstance || s_touchStartX < 0) {
        s_touchStartX = -1;
        s_lastDragX = -1;
        s_isDragging = false;
        return;
    }
    GridMetrics m = computeMetrics(tftInstance);
    int totalItems = SYS_APP_COUNT + appCount;
    int totalPages = max(1, (totalItems + m.perPage - 1) / m.perPage);

    if (s_isDragging) {
        int dx = (s_lastDragX >= 0) ? (s_lastDragX - s_touchStartX) : 0;
        int swipeThresh = max(24, m.sw / 8); // ~30-40px natural swipe flips page
        int targetPage = s_touchStartPage;
        if (dx <= -swipeThresh && s_touchStartPage + 1 < totalPages) {
            targetPage = s_touchStartPage + 1;
        } else if (dx >= swipeThresh && s_touchStartPage > 0) {
            targetPage = s_touchStartPage - 1;
        }
        currentPage = targetPage;
        selectedIndex = currentPage * m.perPage;
        s_isDragging = false;
        startPageAnimation(currentPage, m.sw, totalPages, tftInstance, m);
    } else {
        int relX = s_touchStartX - m.gridStartX;
        int relY = s_touchStartY - (m.topBarH + m.gridStartY);
        if (relX >= 0 && relY >= 0) {
            int col = relX / m.cellW;
            int row = relY / m.cellH;
            if (col >= 0 && col < m.cols && row >= 0 && row < m.rows) {
                int tapped = currentPage * m.perPage + row * m.cols + col;
                if (tapped < totalItems) {
                    selectedIndex = tapped;
                    launchItem(tapped);
                }
            }
        }
    }

    s_touchStartX = -1;
    s_touchStartY = -1;
    s_lastDragX = -1;
    s_isDragging = false;
}

void LauncherUI::handleKey(uint8_t bk) {
    if (!tftInstance) return;
    GridMetrics m = computeMetrics(tftInstance);
    int totalItems = SYS_APP_COUNT + appCount;
    if (totalItems <= 0) return;

    s_showSelector = true;

    int prevPage = currentPage;
    if (bk == BOARD_KEY_LEFT) {
        if (selectedIndex > 0) selectedIndex--;
    } else if (bk == BOARD_KEY_RIGHT) {
        if (selectedIndex + 1 < totalItems) selectedIndex++;
    } else if (bk == BOARD_KEY_UP) {
        if (selectedIndex >= m.cols) selectedIndex -= m.cols;
    } else if (bk == BOARD_KEY_DOWN) {
        if (selectedIndex + m.cols < totalItems) selectedIndex += m.cols;
    } else if (bk == BOARD_KEY_ENTER) {
        launchItem(selectedIndex);
        return;
    } else {
        return;
    }

    int totalPages = max(1, (totalItems + m.perPage - 1) / m.perPage);
    currentPage = selectedIndex / m.perPage;
    if (currentPage != prevPage) {
        startPageAnimation(currentPage, m.sw, totalPages, tftInstance, m);
    } else {
        s_gridAnimX = -(float)(currentPage * m.sw);
        drawGridFrame(false, false);
    }
}

const uint16_t* LauncherUI::getSystemAppIcon(const char* appId) {
    if (!appId) return nullptr;
    if (strcmp(appId, "sys.appstore") == 0)   return SYS_ICON_STORE;
    if (strcmp(appId, "sys.installer") == 0)  return SYS_ICON_INSTALLER;
    if (strcmp(appId, "sys.kryoncloud") == 0) return SYS_ICON_CLOUD;
    if (strcmp(appId, "sys.helpcenter") == 0) return SYS_ICON_HELP;
    if (strcmp(appId, "sys.webserver") == 0)  return SYS_ICON_SERVER;
    if (strcmp(appId, "sys.settings") == 0)   return SYS_ICON_SETTINGS;
    return nullptr;
}
