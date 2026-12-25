#include "KryonCloudUI.h"
#include "../../../Keyboard/MyKeyboard.h"
#include "../../../Hal/Boards/Board.h"
#include "../../../FileSystem/Dialogs/FilePickerDialog.h"
#include <WiFi.h>
#include <esp_task_wdt.h>
#include <math.h>

extern int currentState;
extern int lastState;

TFT_eSPI *KryonCloudUI::tftInstance = nullptr;
CloudUISubState KryonCloudUI::currentSubState = CLOUD_STATE_PAIRING;
int KryonCloudUI::selectedIndex = 0;
int KryonCloudUI::scrollOffset = 0;
unsigned long KryonCloudUI::lastWaitPollTime = 0;

String KryonCloudUI::activePairingCode = "";
String KryonCloudUI::activePairingId = "";
String KryonCloudUI::activeChallenge = "";
int KryonCloudUI::pairingExpiresIn = 1200;
bool KryonCloudUI::isWaitingForClaim = false;
unsigned long KryonCloudUI::pairingStartTime = 0;

std::vector<BeamMessage> KryonCloudUI::cachedBeamMessages;
std::vector<BeamMessage> KryonCloudUI::cachedPublicMessages;
std::vector<SentBeamItem> KryonCloudUI::sentBeamHistory;
bool KryonCloudUI::beamInboxLoaded = false;
bool KryonCloudUI::beamPublicLoaded = false;
bool KryonCloudUI::beamPublicScope = false;
String KryonCloudUI::beamTargetHandle = "";
int KryonCloudUI::beamMsgTypeIndex = 0;
String KryonCloudUI::beamContent = "";
String KryonCloudUI::beamStatusToast = "";
unsigned long KryonCloudUI::beamStatusToastTime = 0;

std::vector<CloudFileItem> KryonCloudUI::cachedSharedFiles;
std::vector<CloudFileItem> KryonCloudUI::cachedDeviceFiles;
bool KryonCloudUI::manifestLoaded = false;
bool KryonCloudUI::storageScopeDevice = true;
String KryonCloudUI::storageStatusToast = "";
unsigned long KryonCloudUI::storageStatusToastTime = 0;

std::vector<AIChatTurn> KryonCloudUI::aiChatHistory;
String KryonCloudUI::aiConsolePrompt = "";
String KryonCloudUI::aiConsoleResponse = "";
bool KryonCloudUI::aiStreamingActive = false;
int KryonCloudUI::aiRemainingTokens = 100;

CloudBanStatus KryonCloudUI::cachedBanStatus;

// Palette
static constexpr uint16_t C_BG       = 0x0821;
static constexpr uint16_t C_PANEL    = 0x10A2;
static constexpr uint16_t C_CARD     = 0x18E4;
static constexpr uint16_t C_BORDER   = 0x2965;
static constexpr uint16_t C_MUTED    = 0x94B2;
static constexpr uint16_t C_CYAN     = 0x07FF;
static constexpr uint16_t C_BLUE     = 0x1B3F;
static constexpr uint16_t C_EMERALD  = 0x0326;
static constexpr uint16_t C_GREEN    = 0x07E0;
static constexpr uint16_t C_AMBER    = 0xFD20;
static constexpr uint16_t C_RED      = 0xF800;

// Offscreen PSRAM Sprite + Smooth Scroll State
static TFT_eSprite* s_cloudSprite = nullptr;
static int s_cloudSprW = 0;
static int s_cloudSprH = 0;

static float s_scrollY = 0.0f;
static float s_scrollTargetY = 0.0f;
static float s_maxScrollY = 0.0f;
static bool  s_scrollAnimating = false;
static int   s_touchStartX = -1;
static int   s_touchStartY = -1;
static int   s_lastDragY = -1;
static float s_touchStartScrollY = 0.0f;
static bool  s_isDragging = false;

struct HitZone {
    int16_t x, y, w, h;
    int action; // meaning depends on screen
};
static std::vector<HitZone> s_hitZones;

// Normalize @handle: prepend '@' only if not already starting with '@' or '#'
static String formatHandle(const String& raw) {
    String h = raw;
    h.trim();
    if (h.length() == 0) return "";
    if (h.startsWith("@") || h.startsWith("#")) return h;
    return "@" + h;
}

static void wrapTextLines(const String& text, int maxChars, std::vector<String>& outLines) {
    outLines.clear();
    if (maxChars < 4) maxChars = 4;
    int len = text.length();
    int i = 0;
    while (i < len) {
        if (text[i] == '\n') {
            outLines.push_back("");
            i++;
            continue;
        }
        int lineEnd = i;
        int lastSpace = -1;
        while (lineEnd < len && text[lineEnd] != '\n' && (lineEnd - i) < maxChars) {
            if (text[lineEnd] == ' ' || text[lineEnd] == '-' || text[lineEnd] == '/') {
                lastSpace = lineEnd;
            }
            lineEnd++;
        }
        if (lineEnd < len && text[lineEnd] != '\n' && lastSpace > i) {
            lineEnd = (text[lastSpace] == ' ') ? lastSpace : (lastSpace + 1);
        }
        String line = text.substring(i, lineEnd);
        line.trim();
        outLines.push_back(line);
        i = lineEnd;
        while (i < len && text[i] == ' ') i++;
        if (i < len && text[i] == '\n') i++;
    }
    if (outLines.empty()) outLines.push_back("");
}

static String stripMarkdownForDisplay(const String& raw) {
    String out;
    out.reserve(raw.length());
    int len = raw.length();
    for (int i = 0; i < len; i++) {
        char c = raw[i];
        // Strip ``` code fences
        if (c == '`' && i + 2 < len && raw[i + 1] == '`' && raw[i + 2] == '`') {
            i += 2;
            while (i + 1 < len && raw[i + 1] != '\n') i++;
            continue;
        }
        // Strip inline backticks and bold/italic markers (**)
        if (c == '`') continue;
        if (c == '*' && i + 1 < len && raw[i + 1] == '*') { i++; continue; }
        if (c == '_' && i + 1 < len && raw[i + 1] == '_') { i++; continue; }
        // Strip leading markdown heading '#' characters at line start
        if (c == '#' && (i == 0 || raw[i - 1] == '\n')) {
            while (i < len && raw[i] == '#') i++;
            while (i < len && raw[i] == ' ') i++;
            i--;
            continue;
        }
        out += c;
    }
    return out;
}

static TFT_eSprite* ensureCloudSprite(TFT_eSPI* tft, int w, int h) {
    if (!tft || w <= 0 || h <= 0) return nullptr;
    if (s_cloudSprite && (s_cloudSprW != w || s_cloudSprH != h)) {
        s_cloudSprite->deleteSprite();
        delete s_cloudSprite;
        s_cloudSprite = nullptr;
    }
    if (!s_cloudSprite) {
        s_cloudSprite = new TFT_eSprite(tft);
        if (s_cloudSprite) {
            s_cloudSprite->setColorDepth(16);
            if (!s_cloudSprite->createSprite(w, h)) {
                delete s_cloudSprite;
                s_cloudSprite = nullptr;
            } else {
                s_cloudSprW = w;
                s_cloudSprH = h;
            }
        }
    }
    return s_cloudSprite;
}

static void drawScrollbar(TFT_eSprite* spr, int w, int h, float scrollY, float maxScroll) {
    if (!spr || maxScroll <= 1.0f) return;
    int trackX = w - 4;
    int trackH = h - 8;
    int thumbH = max(16, (int)((float)trackH * ((float)h / ((float)h + maxScroll))));
    int thumbY = 4 + (int)((scrollY / maxScroll) * (float)(trackH - thumbH));
    spr->fillRoundRect(trackX, 4, 3, trackH, 1, C_PANEL);
    spr->fillRoundRect(trackX, thumbY, 3, thumbH, 1, C_CYAN);
}

void KryonCloudUI::freeRenderCache() {
    if (s_cloudSprite) {
        s_cloudSprite->deleteSprite();
        delete s_cloudSprite;
        s_cloudSprite = nullptr;
    }
    s_cloudSprW = 0;
    s_cloudSprH = 0;
    s_hitZones.clear();
}

bool KryonCloudUI::isAnimatingOrDragging() {
    return s_scrollAnimating || s_isDragging;
}

void KryonCloudUI::showLoadingScreen(const String& status, int progressPct) {
    if (!tftInstance) return;
    int sw = tftInstance->width();
    int sh = tftInstance->height();
    tftInstance->fillScreen(C_BG);

    tftInstance->setTextDatum(MC_DATUM);
    tftInstance->setTextColor(C_CYAN, C_BG);
    tftInstance->drawString("KryonCloud", sw / 2, sh / 2 - 28, 4);

    int barW = min(220, sw - 48);
    int barX = (sw - barW) / 2;
    int barY = sh / 2 + 4;
    tftInstance->drawRoundRect(barX, barY, barW, 12, 4, C_BORDER);
    int fillW = (constrain(progressPct, 0, 100) * (barW - 4)) / 100;
    if (fillW > 0) tftInstance->fillRoundRect(barX + 2, barY + 2, fillW, 8, 2, C_CYAN);

    tftInstance->setTextColor(C_MUTED, C_BG);
    tftInstance->drawString(status, sw / 2, sh / 2 + 30, 1);
}

void KryonCloudUI::init(TFT_eSPI *tft) {
    tftInstance = tft;
}

void KryonCloudUI::resetToHome() {
    selectedIndex = 0;
    scrollOffset = 0;
    s_scrollY = 0.0f;
    s_scrollTargetY = 0.0f;
    s_maxScrollY = 0.0f;
    s_scrollAnimating = false;
    manifestLoaded = false;
    storageScopeDevice = true;
    beamInboxLoaded = false;
    beamPublicLoaded = false;
    aiStreamingActive = false;

    showLoadingScreen("Connecting to KryonCloud...", 20);
    if (KryonCloudManager::isPaired()) {
        currentSubState = CLOUD_STATE_OVERVIEW;
        showLoadingScreen("Checking Status...", 45);
        KryonCloudManager::checkBanStatus(cachedBanStatus);
        if (cachedBanStatus.isBanned) {
            currentSubState = CLOUD_STATE_BAN_STATUS;
            draw();
            return;
        }
        showLoadingScreen("Syncing Profile & Quotas...", 75);
        KryonCloudManager::syncHeartbeat();
        KryonCloudManager::fetchAccountLimits();
        aiRemainingTokens = KryonCloudManager::getLimits().dailyAiRemaining;
        showLoadingScreen("Ready!", 100);
    } else {
        currentSubState = CLOUD_STATE_PAIRING;
        activePairingCode = "";
        isWaitingForClaim = false;
        showLoadingScreen("Pairing Wizard Ready", 100);
    }
}

// ============================================================================
// Top Navigation Bar (y = 0..50)
// ============================================================================
void KryonCloudUI::drawTopNav() {
    int sw = tftInstance->width();
    tftInstance->resetViewport();
    tftInstance->setSwapBytes(false);

    // Header row (y = 0..24)
    tftInstance->fillRect(0, 0, sw, 25, C_PANEL);
    tftInstance->fillCircle(12, 12, 4, WiFi.status() == WL_CONNECTED ? C_GREEN : C_RED);
    tftInstance->setTextDatum(ML_DATUM);
    tftInstance->setTextColor(TFT_WHITE, C_PANEL);
    tftInstance->drawString("KryonCloud", 22, 12, 2);

    String h = formatHandle(KryonCloudManager::getBeamHandle());
    if (h.length() > 0 && sw >= 280) {
        tftInstance->setTextDatum(MR_DATUM);
        tftInstance->setTextColor(C_CYAN, C_PANEL);
        tftInstance->drawString(h, sw - 40, 12, 1);
    }

    // Exit [X] button
    tftInstance->fillRoundRect(sw - 34, 3, 28, 19, 4, 0xB800);
    tftInstance->setTextDatum(MC_DATUM);
    tftInstance->setTextColor(TFT_WHITE, 0xB800);
    tftInstance->drawString("X", sw - 20, 12, 1);

    // Tab strip (y = 25..50)
    tftInstance->fillRect(0, 25, sw, 25, C_BG);
    tftInstance->drawFastHLine(0, 50, sw, C_BORDER);

    const char* tabs[5] = { "Home", "AI", "Beam", "Drive", "Limits" };
    CloudUISubState states[5] = {
        CLOUD_STATE_OVERVIEW, CLOUD_STATE_KRYON_AI, CLOUD_STATE_KRYON_BEAM,
        CLOUD_STATE_STORAGE, CLOUD_STATE_LIMITS
    };
    int tabW = sw / 5;
    for (int i = 0; i < 5; i++) {
        bool active = (currentSubState == states[i]);
        int tx = i * tabW;
        tftInstance->fillRoundRect(tx + 2, 27, tabW - 4, 21, 4, active ? C_CARD : C_BG);
        if (active) {
            tftInstance->drawFastHLine(tx + 6, 48, tabW - 12, C_CYAN);
        }
        tftInstance->setTextColor(active ? C_CYAN : C_MUTED, active ? C_CARD : C_BG);
        tftInstance->drawString(tabs[i], tx + tabW / 2, 37, 1);
    }
    tftInstance->setTextDatum(TL_DATUM);
}

void KryonCloudUI::handleTopNavTouch(uint16_t x, uint16_t y) {
    int sw = tftInstance->width();
    if (y <= 25 && (int)x >= sw - 40) {
        freeRenderCache();
        currentState = 0; // STATE_LAUNCHER
        lastState = -1;
        return;
    }
    if (y >= 24 && y <= 52) {
        int tabW = sw / 5;
        int idx = constrain((int)x / tabW, 0, 4);
        CloudUISubState states[5] = {
            CLOUD_STATE_OVERVIEW, CLOUD_STATE_KRYON_AI, CLOUD_STATE_KRYON_BEAM,
            CLOUD_STATE_STORAGE, CLOUD_STATE_LIMITS
        };
        if (currentSubState != states[idx]) {
            currentSubState = states[idx];
            s_scrollY = 0.0f;
            s_scrollTargetY = 0.0f;
            s_maxScrollY = 0.0f;
            s_scrollAnimating = false;
            draw();
        }
    }
}

void KryonCloudUI::draw() {
    if (!tftInstance) return;
    if (!KryonCloudManager::isPaired() && currentSubState != CLOUD_STATE_PAIRING) {
        currentSubState = CLOUD_STATE_PAIRING;
    }
    if (currentSubState == CLOUD_STATE_PAIRING) {
        drawPairingScreen();
        return;
    }
    drawTopNav();
    switch (currentSubState) {
        case CLOUD_STATE_OVERVIEW:   drawOverviewScreen(); break;
        case CLOUD_STATE_KRYON_AI:   drawKryonAIScreen();  break;
        case CLOUD_STATE_KRYON_BEAM: drawBeamScreen();     break;
        case CLOUD_STATE_STORAGE:    drawStorageScreen();  break;
        case CLOUD_STATE_LIMITS:     drawLimitsScreen();   break;
        case CLOUD_STATE_BAN_STATUS: drawBanStatusScreen();break;
        default:                     drawOverviewScreen(); break;
    }
}

// ============================================================================
// 1. PAIRING WIZARD
// ============================================================================
void KryonCloudUI::startPairingInit() {
    showLoadingScreen("Requesting Pairing Code...", 40);
    if (KryonCloudManager::initPairingSession(activePairingCode, activePairingId, activeChallenge, pairingExpiresIn)) {
        isWaitingForClaim = true;
        pairingStartTime = millis();
        lastWaitPollTime = millis();
    } else {
        activePairingCode = "";
        isWaitingForClaim = false;
    }
    draw();
}

void KryonCloudUI::drawPairingScreen() {
    int sw = tftInstance->width();
    int sh = tftInstance->height();
    tftInstance->fillScreen(C_BG);

    tftInstance->fillRect(0, 0, sw, 28, C_PANEL);
    tftInstance->drawFastHLine(0, 28, sw, C_CYAN);
    tftInstance->setTextDatum(ML_DATUM);
    tftInstance->setTextColor(TFT_WHITE, C_PANEL);
    tftInstance->drawString("KryonCloud Pairing", 10, 14, 2);

    tftInstance->fillRoundRect(sw - 34, 4, 28, 20, 4, 0xB800);
    tftInstance->setTextDatum(MC_DATUM);
    tftInstance->setTextColor(TFT_WHITE, 0xB800);
    tftInstance->drawString("X", sw - 20, 14, 1);

    int cardW = sw - 24;
    tftInstance->fillRoundRect(12, 40, cardW, sh - 92, 8, C_CARD);
    tftInstance->drawRoundRect(12, 40, cardW, sh - 92, 8, C_BORDER);

    if (activePairingCode.length() > 0 && isWaitingForClaim) {
        tftInstance->setTextColor(C_MUTED, C_CARD);
        tftInstance->drawString("Enter code in KryonCloud Web:", sw / 2, 64, 2);
        tftInstance->setTextColor(C_CYAN, C_CARD);
        tftInstance->drawString(activePairingCode, sw / 2, 102, 4);
        tftInstance->setTextColor(C_AMBER, C_CARD);
        tftInstance->drawString("Waiting for device claim...", sw / 2, 140, 1);
    } else {
        tftInstance->setTextColor(TFT_WHITE, C_CARD);
        tftInstance->drawString("Link this device to KryonCloud", sw / 2, 76, 2);
        tftInstance->setTextColor(C_MUTED, C_CARD);
        tftInstance->drawString("Unlocks KryonAI, Beam & Drive", sw / 2, 100, 1);
    }

    int btnY = sh - 42;
    tftInstance->fillRoundRect(12, btnY, cardW, 32, 6, C_BLUE);
    tftInstance->setTextColor(TFT_WHITE, C_BLUE);
    tftInstance->drawString(isWaitingForClaim ? "Regenerate Code" : "Generate Pairing Code", sw / 2, btnY + 16, 2);
}

void KryonCloudUI::handlePairingTouch(uint16_t x, uint16_t y) {
    int sw = tftInstance->width();
    int sh = tftInstance->height();
    if (y <= 32 && (int)x >= sw - 40) {
        freeRenderCache();
        currentState = 0;
        lastState = -1;
        return;
    }
    if ((int)y >= sh - 48) {
        startPairingInit();
    }
}

// ============================================================================
// 2. OVERVIEW (HOME)
// ============================================================================
void KryonCloudUI::drawOverviewScreen() {
    int sw = tftInstance->width();
    int sh = tftInstance->height();
    tftInstance->fillRect(0, 51, sw, sh - 51, C_BG);

    const CloudLimits& lim = KryonCloudManager::getLimits();
    String handle = formatHandle(KryonCloudManager::getBeamHandle());
    String uname  = KryonCloudManager::getUserName();
    String dev    = KryonCloudManager::getDeviceName();

    // Account Card
    int cardW = sw - 16;
    tftInstance->fillRoundRect(8, 58, cardW, 56, 6, C_CARD);
    tftInstance->drawRoundRect(8, 58, cardW, 56, 6, C_BORDER);
    tftInstance->setTextDatum(TL_DATUM);
    tftInstance->setTextColor(TFT_WHITE, C_CARD);
    tftInstance->drawString(uname.length() ? uname : "Kryon User", 16, 64, 2);
    tftInstance->setTextColor(C_CYAN, C_CARD);
    tftInstance->drawString(handle.length() ? handle : "@device", 16, 84, 1);
    tftInstance->setTextColor(C_MUTED, C_CARD);
    tftInstance->drawString(dev, 16, 98, 1);

    tftInstance->setTextDatum(TR_DATUM);
    tftInstance->setTextColor(C_AMBER, C_CARD);
    tftInstance->drawString("AI: " + String(lim.dailyAiRemaining) + " left", sw - 16, 66, 1);
    tftInstance->setTextColor(C_GREEN, C_CARD);
    tftInstance->drawString("Drive: " + String(lim.storageRemainingBytes / 1024) + " KB", sw - 16, 82, 1);

    // 4 Quick Tiles (2x2)
    int tileW = (cardW - 8) / 2;
    int tileH = (sh < 260) ? 36 : 52;
    int gridY = 122;
    const char* titles[4] = { "KryonAI", "KryonBeam", "KryonDrive", "Usage Limits" };
    const char* subs[4]   = { "Chat Assistant", "Chat With Others", "Cloud Files", "Quotas & Disk" };
    uint16_t cols[4]      = { C_AMBER, C_GREEN, C_CYAN, C_BLUE };

    for (int i = 0; i < 4; i++) {
        int col = i % 2, row = i / 2;
        int tx = 8 + col * (tileW + 8);
        int ty = gridY + row * (tileH + 6);
        tftInstance->fillRoundRect(tx, ty, tileW, tileH, 6, C_PANEL);
        tftInstance->drawRoundRect(tx, ty, tileW, tileH, 6, cols[i]);
        tftInstance->setTextDatum(TL_DATUM);
        tftInstance->setTextColor(cols[i], C_PANEL);
        tftInstance->drawString(titles[i], tx + 10, ty + 6, 2);
        if (tileH >= 36) {
            tftInstance->setTextColor(C_MUTED, C_PANEL);
            tftInstance->drawString(subs[i], tx + 10, ty + 23, 1);
        }
    }

    // Bottom Sync / Unpair buttons
    int btnY = sh - 34;
    tftInstance->fillRoundRect(8, btnY, tileW, 26, 5, C_BLUE);
    tftInstance->setTextDatum(MC_DATUM);
    tftInstance->setTextColor(TFT_WHITE, C_BLUE);
    tftInstance->drawString("Sync Fresh", 8 + tileW / 2, btnY + 13, 1);

    tftInstance->fillRoundRect(8 + tileW + 8, btnY, tileW, 26, 5, 0x9000);
    tftInstance->setTextColor(TFT_WHITE, 0x9000);
    tftInstance->drawString("Unpair", 8 + tileW + 8 + tileW / 2, btnY + 13, 1);
    tftInstance->setTextDatum(TL_DATUM);
}

void KryonCloudUI::handleOverviewTouch(uint16_t x, uint16_t y) {
    if (y <= 50) { handleTopNavTouch(x, y); return; }
    int sw = tftInstance->width();
    int sh = tftInstance->height();
    int cardW = sw - 16;
    int tileW = (cardW - 8) / 2;
    int tileH = (sh < 260) ? 36 : 52;
    int gridY = 122;

    for (int i = 0; i < 4; i++) {
        int col = i % 2, row = i / 2;
        int tx = 8 + col * (tileW + 8);
        int ty = gridY + row * (tileH + 6);
        if ((int)x >= tx && (int)x <= tx + tileW && (int)y >= ty && (int)y <= ty + tileH) {
            CloudUISubState targets[4] = {
                CLOUD_STATE_KRYON_AI, CLOUD_STATE_KRYON_BEAM, CLOUD_STATE_STORAGE, CLOUD_STATE_LIMITS
            };
            currentSubState = targets[i];
            s_scrollY = 0.0f; s_scrollTargetY = 0.0f;
            draw();
            return;
        }
    }

    int btnY = sh - 34;
    if ((int)y >= btnY && (int)y <= btnY + 28) {
        if ((int)x <= 8 + tileW) {
            showLoadingScreen("Syncing Account...", 50);
            KryonCloudManager::syncAllFreshData();
            KryonCloudManager::fetchAccountLimits();
            draw();
        } else {
            KryonCloudManager::unpair();
            currentSubState = CLOUD_STATE_PAIRING;
            draw();
        }
    }
}

// ============================================================================
// 3. KRYON AI (Smooth Chat Conversation UI)
// ============================================================================
void KryonCloudUI::drawKryonAIScreen() {
    int sw = tftInstance->width();
    int sh = tftInstance->height();

    // Sub-bar (y = 51..75)
    tftInstance->fillRect(0, 51, sw, 25, C_PANEL);
    tftInstance->drawFastHLine(0, 75, sw, C_BORDER);
    tftInstance->setTextDatum(ML_DATUM);
    tftInstance->setTextColor(C_AMBER, C_PANEL);
    tftInstance->drawString("KryonAI Chat", 10, 63, 2);

    aiRemainingTokens = KryonCloudManager::getLimits().dailyAiRemaining;
    tftInstance->fillRoundRect(sw - 116, 54, 62, 18, 4, C_CARD);
    tftInstance->setTextDatum(MC_DATUM);
    tftInstance->setTextColor(C_GREEN, C_CARD);
    tftInstance->drawString(String(aiRemainingTokens) + " left", sw - 85, 63, 1);

    tftInstance->fillRoundRect(sw - 48, 54, 42, 18, 4, 0x39E7);
    tftInstance->setTextColor(TFT_WHITE, 0x39E7);
    tftInstance->drawString("Clear", sw - 27, 63, 1);

    // Chat viewport (y = 76 .. sh - 34)
    int chatTop = 76;
    int barH = 32;
    int chatH = sh - chatTop - barH;
    TFT_eSprite* spr = ensureCloudSprite(tftInstance, sw, chatH);
    s_hitZones.clear();

    if (spr) {
        spr->fillSprite(C_BG);
        int maxBubW = sw - 46;
        int maxChars = max(12, (maxBubW - 14) / 6);

        if (aiChatHistory.empty()) {
            spr->setTextDatum(MC_DATUM);
            spr->setTextColor(C_MUTED, C_BG);
            spr->drawString("Tap a quick prompt or ask below:", sw / 2, 22, 1);

            const char* chips[3] = {
                "Explain ESP32 PSRAM simply",
                "Give me 3 FreeRTOS tips",
                "Write a C++ blink helper"
            };
            for (int i = 0; i < 3; i++) {
                int cy = 40 + i * 32;
                if (cy + 26 > chatH) break;
                spr->fillRoundRect(16, cy, sw - 32, 26, 6, C_CARD);
                spr->drawRoundRect(16, cy, sw - 32, 26, 6, C_CYAN);
                spr->setTextColor(C_CYAN, C_CARD);
                spr->drawString(chips[i], sw / 2, cy + 13, 1);
                s_hitZones.push_back({ (int16_t)16, (int16_t)(chatTop + cy), (int16_t)(sw - 32), 26, i });
            }
            s_maxScrollY = 0.0f;
            s_scrollY = 0.0f;
        } else {
            int yCursor = 8 - (int)s_scrollY;
            int totalContentH = 8;
            std::vector<String> lines;

            for (size_t i = 0; i < aiChatHistory.size(); i++) {
                const AIChatTurn& t = aiChatHistory[i];

                // User Prompt Bubble (Right-aligned)
                wrapTextLines(t.prompt, maxChars, lines);
                int uH = 10 + (int)lines.size() * 11;
                int uW = min(maxBubW, max(72, (int)t.prompt.length() * 6 + 18));
                int uX = sw - 10 - uW;
                if (yCursor + uH >= 0 && yCursor < chatH) {
                    spr->fillRoundRect(uX, yCursor, uW, uH, 7, C_BLUE);
                    spr->setTextDatum(TL_DATUM);
                    spr->setTextColor(TFT_WHITE, C_BLUE);
                    for (size_t li = 0; li < lines.size(); li++) {
                        spr->drawString(lines[li], uX + 8, yCursor + 5 + (int)li * 11, 1);
                    }
                }
                yCursor += uH + 6;
                totalContentH += uH + 6;

                // AI Response Bubble (Left-aligned)
                String resp = t.isStreaming
                    ? (t.response.length() ? stripMarkdownForDisplay(t.response) + "..." : "Thinking...")
                    : stripMarkdownForDisplay(t.response);
                wrapTextLines(resp, maxChars, lines);
                int aH = 10 + (int)lines.size() * 11;
                int aW = maxBubW;
                int aX = 8;
                if (yCursor + aH >= 0 && yCursor < chatH) {
                    spr->fillRoundRect(aX, yCursor, aW, aH, 7, C_CARD);
                    spr->drawRoundRect(aX, yCursor, aW, aH, 7, t.isStreaming ? C_AMBER : C_BORDER);
                    spr->setTextDatum(TL_DATUM);
                    spr->setTextColor(t.isStreaming ? C_AMBER : TFT_WHITE, C_CARD);
                    for (size_t li = 0; li < lines.size(); li++) {
                        spr->drawString(lines[li], aX + 8, yCursor + 5 + (int)li * 11, 1);
                    }
                }
                yCursor += aH + 10;
                totalContentH += aH + 10;
            }

            s_maxScrollY = max(0.0f, (float)(totalContentH - chatH));
            if (s_scrollY > s_maxScrollY) s_scrollY = s_maxScrollY;
            drawScrollbar(spr, sw, chatH, s_scrollY, s_maxScrollY);
        }
        tftInstance->resetViewport();
        tftInstance->setSwapBytes(false);
        spr->pushSprite(0, chatTop);
    }

    // Persistent Bottom Input Bar (y = sh - 32 .. sh)
    int barY = sh - barH;
    tftInstance->fillRect(0, barY, sw, barH, C_PANEL);
    tftInstance->drawFastHLine(0, barY, sw, C_BORDER);

    int askW = 56;
    int boxW = sw - 16 - askW - 6;
    tftInstance->fillRoundRect(8, barY + 4, boxW, 24, 5, C_CARD);
    tftInstance->drawRoundRect(8, barY + 4, boxW, 24, 5, C_BORDER);
    tftInstance->setTextDatum(ML_DATUM);
    tftInstance->setTextColor(aiConsolePrompt.length() ? TFT_WHITE : C_MUTED, C_CARD);
    String pShow = aiConsolePrompt.length() ? aiConsolePrompt : "Ask KryonAI...";
    if ((int)pShow.length() > (boxW - 12) / 6) pShow = pShow.substring(0, (boxW - 12) / 6 - 2) + "..";
    tftInstance->drawString(pShow, 14, barY + 16, 1);

    tftInstance->fillRoundRect(sw - 8 - askW, barY + 4, askW, 24, 5, C_AMBER);
    tftInstance->setTextDatum(MC_DATUM);
    tftInstance->setTextColor(TFT_BLACK, C_AMBER);
    tftInstance->drawString("Ask", sw - 8 - askW / 2, barY + 16, 2);
    tftInstance->setTextDatum(TL_DATUM);
}

static void submitAIPrompt(const String& prompt, TFT_eSPI* tft) {
    if (prompt.length() == 0) return;
    AIChatTurn turn;
    turn.prompt = prompt;
    turn.response = "";
    turn.isStreaming = true;
    KryonCloudUI::draw();

    // Push turn and stream live
    extern void kryonCloudRunAIStream(const String& prompt);
    kryonCloudRunAIStream(prompt);
    (void)tft;
}

void kryonCloudRunAIStream(const String& prompt) {
    AIChatTurn turn;
    turn.prompt = prompt;
    turn.response = "";
    turn.isStreaming = true;
    // Note: accessed via friend-like static helper? Let's keep inside KryonCloudUI method instead!
    (void)turn;
}

void KryonCloudUI::handleKryonAITouch(uint16_t x, uint16_t y) {
    int sw = tftInstance->width();
    int sh = tftInstance->height();
    if (y <= 50) { handleTopNavTouch(x, y); return; }

    // Clear button
    if (y >= 51 && y <= 75 && (int)x >= sw - 52) {
        aiChatHistory.clear();
        aiConsolePrompt = "";
        s_scrollY = 0.0f; s_scrollTargetY = 0.0f; s_maxScrollY = 0.0f;
        drawKryonAIScreen();
        return;
    }

    // Bottom bar
    int barY = sh - 32;
    if ((int)y >= barY) {
        int askW = 56;
        if ((int)x >= sw - 8 - askW) {
            if (aiConsolePrompt.length() == 0) {
                aiConsolePrompt = MyKeyboard::getString("", "Ask KryonAI:", 140);
                drawTopNav();
            }
            if (aiConsolePrompt.length() > 0) {
                String q = aiConsolePrompt;
                aiConsolePrompt = "";
                AIChatTurn t = { q, "", true };
                aiChatHistory.push_back(t);
                int turnIdx = (int)aiChatHistory.size() - 1;
                s_scrollY = 99999.0f;
                drawKryonAIScreen();
                s_scrollY = s_maxScrollY;
                s_scrollTargetY = s_maxScrollY;
                drawKryonAIScreen();

                const String aiSysPrompt =
                    "You are KryonAI on a compact embedded ESP32 screen. "
                    "Reply in clean plain text only: NEVER use markdown syntax "
                    "(no **, *, #, `, ``` code fences, or [links](url)). "
                    "Use short paragraphs, simple '-' bullets, and concise answers.";

                unsigned long lastDraw = millis();
                bool ok = KryonCloudAI::stream(q,
                    [&](const String& tok) {
                        aiChatHistory[turnIdx].response += tok;
                        if (millis() - lastDraw > 120) {
                            lastDraw = millis();
                            s_scrollY = s_maxScrollY + 40.0f;
                            drawKryonAIScreen();
                            s_scrollY = s_maxScrollY;
                        }
                    },
                    [&](const String& fullText, const AiUsageStats& usage) {
                        aiChatHistory[turnIdx].response = fullText;
                        aiChatHistory[turnIdx].isStreaming = false;
                        aiRemainingTokens = usage.remaining;
                    },
                    [&](const String& err) {
                        aiChatHistory[turnIdx].response = "Error: " + err;
                        aiChatHistory[turnIdx].isStreaming = false;
                    },
                    0.3f, true, aiSysPrompt);
                if (!ok && aiChatHistory[turnIdx].isStreaming) {
                    aiChatHistory[turnIdx].isStreaming = false;
                    if (aiChatHistory[turnIdx].response.length() == 0) {
                        aiChatHistory[turnIdx].response = "Request failed. Check WiFi/Quota.";
                    }
                }
                s_scrollY = s_maxScrollY + 60.0f;
                drawKryonAIScreen();
                s_scrollY = s_maxScrollY;
                s_scrollTargetY = s_maxScrollY;
                drawKryonAIScreen();
            } else {
                drawKryonAIScreen();
            }
        } else {
            String inp = MyKeyboard::getString(aiConsolePrompt, "Ask KryonAI:", 140);
            if (inp.length() > 0) aiConsolePrompt = inp;
            drawTopNav();
            drawKryonAIScreen();
        }
        return;
    }

    // Quick Prompt Chips when empty
    for (const auto& hz : s_hitZones) {
        if ((int)x >= hz.x && (int)x <= hz.x + hz.w && (int)y >= hz.y && (int)y <= hz.y + hz.h) {
            const char* chips[3] = {
                "Explain ESP32 PSRAM simply",
                "Give me 3 FreeRTOS tips",
                "Write a C++ blink helper"
            };
            if (hz.action >= 0 && hz.action < 3) {
                aiConsolePrompt = chips[hz.action];
                handleKryonAITouch((uint16_t)(sw - 20), (uint16_t)(sh - 16));
            }
            return;
        }
    }
}

// ============================================================================
// 4. KRYON BEAM (WhatsApp-Style Chat Bubbles)
// ============================================================================
void KryonCloudUI::drawBeamScreen() {
    int sw = tftInstance->width();
    int sh = tftInstance->height();

    if (beamStatusToast.length() > 0 && millis() - beamStatusToastTime > 3000) {
        beamStatusToast = "";
    }

    // Lazy fetch on first open
    if (!beamPublicScope && !beamInboxLoaded) {
        tftInstance->fillRect(0, 51, sw, sh - 51, C_BG);
        tftInstance->setTextDatum(MC_DATUM);
        tftInstance->setTextColor(C_CYAN, C_BG);
        tftInstance->drawString("Loading KryonBeam...", sw / 2, sh / 2, 2);
        KryonCloudManager::pollBeamInbox(cachedBeamMessages, 3);
        beamInboxLoaded = true;
    } else if (beamPublicScope && !beamPublicLoaded) {
        tftInstance->fillRect(0, 51, sw, sh - 51, C_BG);
        tftInstance->setTextDatum(MC_DATUM);
        tftInstance->setTextColor(C_CYAN, C_BG);
        tftInstance->drawString("Loading #public...", sw / 2, sh / 2, 2);
        KryonCloudManager::pollPublicBeamMessages(cachedPublicMessages, "public", 10, 1);
        beamPublicLoaded = true;
    }

    // Sub-bar (y = 51..75): Direct | #public | Refresh
    tftInstance->fillRect(0, 51, sw, 25, C_PANEL);
    tftInstance->drawFastHLine(0, 75, sw, C_BORDER);

    int pillW = 68;
    tftInstance->fillRoundRect(8, 54, pillW, 18, 4, !beamPublicScope ? C_GREEN : C_CARD);
    tftInstance->setTextDatum(MC_DATUM);
    tftInstance->setTextColor(!beamPublicScope ? TFT_BLACK : C_MUTED, !beamPublicScope ? C_GREEN : C_CARD);
    tftInstance->drawString("Direct", 8 + pillW / 2, 63, 1);

    tftInstance->fillRoundRect(8 + pillW + 6, 54, pillW, 18, 4, beamPublicScope ? C_CYAN : C_CARD);
    tftInstance->setTextColor(beamPublicScope ? TFT_BLACK : C_MUTED, beamPublicScope ? C_CYAN : C_CARD);
    tftInstance->drawString("#public", 8 + pillW + 6 + pillW / 2, 63, 1);

    tftInstance->fillRoundRect(sw - 62, 54, 54, 18, 4, C_BLUE);
    tftInstance->setTextColor(TFT_WHITE, C_BLUE);
    tftInstance->drawString("Refresh", sw - 35, 63, 1);

    // Chat canvas (y = 76 .. sh - 34)
    int chatTop = 76;
    int barH = 34;
    int chatH = sh - chatTop - barH;
    TFT_eSprite* spr = ensureCloudSprite(tftInstance, sw, chatH);
    s_hitZones.clear();

    if (spr) {
        spr->fillSprite(C_BG);
        const auto& list = beamPublicScope ? cachedPublicMessages : cachedBeamMessages;
        String myHandle = formatHandle(KryonCloudManager::getBeamHandle());

        int maxBubW = sw - 48;
        int maxChars = max(12, (maxBubW - 16) / 6);
        int yCursor = 8 - (int)s_scrollY;
        int totalContentH = 8;
        std::vector<String> lines;

        if (list.empty() && sentBeamHistory.empty()) {
            spr->setTextDatum(MC_DATUM);
            spr->setTextColor(C_MUTED, C_BG);
            spr->drawString("No messages yet. Send one below!", sw / 2, chatH / 2, 2);
            s_maxScrollY = 0.0f;
            s_scrollY = 0.0f;
        } else {
            // Render received messages
            for (size_t i = 0; i < list.size(); i++) {
                const BeamMessage& m = list[i];
                String sender = formatHandle(m.senderHandle);
                bool isMine = (myHandle.length() > 0 && sender.equalsIgnoreCase(myHandle));

                wrapTextLines(m.content, maxChars, lines);
                int bH = 22 + (int)lines.size() * 11;
                int bW = max(96, min(maxBubW, max((int)sender.length() * 6 + 24, (int)m.content.length() * 6 + 20)));
                int bX = isMine ? (sw - 10 - bW) : 8;
                uint16_t bgCol = isMine ? C_EMERALD : C_CARD;
                uint16_t bdCol = isMine ? C_GREEN : C_BORDER;

                if (yCursor + bH >= 0 && yCursor < chatH) {
                    spr->fillRoundRect(bX, yCursor, bW, bH, 8, bgCol);
                    spr->drawRoundRect(bX, yCursor, bW, bH, 8, bdCol);
                    spr->setTextDatum(TL_DATUM);
                    spr->setTextColor(isMine ? C_GREEN : C_CYAN, bgCol);
                    spr->drawString(isMine ? "You" : sender, bX + 8, yCursor + 4, 1);

                    spr->setTextColor(TFT_WHITE, bgCol);
                    for (size_t li = 0; li < lines.size(); li++) {
                        spr->drawString(lines[li], bX + 8, yCursor + 17 + (int)li * 11, 1);
                    }
                    if (!isMine) {
                        s_hitZones.push_back({ (int16_t)bX, (int16_t)(chatTop + yCursor), (int16_t)bW, (int16_t)bH, (int)i });
                    }
                }
                yCursor += bH + 8;
                totalContentH += bH + 8;
            }

            // Render locally sent messages (right-aligned WhatsApp green bubbles)
            for (size_t i = 0; i < sentBeamHistory.size(); i++) {
                const SentBeamItem& s = sentBeamHistory[i];
                if (beamPublicScope && s.targetHandle != "#public") continue;
                if (!beamPublicScope && s.targetHandle == "#public") continue;

                wrapTextLines(s.content, maxChars, lines);
                int bH = 22 + (int)lines.size() * 11;
                String hdr = "To " + formatHandle(s.targetHandle);
                int bW = max(96, min(maxBubW, max((int)hdr.length() * 6 + 24, (int)s.content.length() * 6 + 20)));
                int bX = sw - 10 - bW;
                if (yCursor + bH >= 0 && yCursor < chatH) {
                    spr->fillRoundRect(bX, yCursor, bW, bH, 8, C_EMERALD);
                    spr->drawRoundRect(bX, yCursor, bW, bH, 8, C_GREEN);
                    spr->setTextDatum(TL_DATUM);
                    spr->setTextColor(C_GREEN, C_EMERALD);
                    spr->drawString(hdr, bX + 8, yCursor + 4, 1);
                    spr->setTextColor(TFT_WHITE, C_EMERALD);
                    for (size_t li = 0; li < lines.size(); li++) {
                        spr->drawString(lines[li], bX + 8, yCursor + 17 + (int)li * 11, 1);
                    }
                }
                yCursor += bH + 8;
                totalContentH += bH + 8;
            }

            s_maxScrollY = max(0.0f, (float)(totalContentH - chatH));
            if (s_scrollY > s_maxScrollY) s_scrollY = s_maxScrollY;
            drawScrollbar(spr, sw, chatH, s_scrollY, s_maxScrollY);
        }

        if (beamStatusToast.length() > 0) {
            spr->fillRoundRect(16, 4, sw - 32, 18, 4, C_EMERALD);
            spr->setTextDatum(MC_DATUM);
            spr->setTextColor(TFT_WHITE, C_EMERALD);
            spr->drawString(beamStatusToast, sw / 2, 13, 1);
        }

        tftInstance->resetViewport();
        tftInstance->setSwapBytes(false);
        spr->pushSprite(0, chatTop);
    }

    // Persistent Bottom Compose Bar (y = sh - 34 .. sh)
    int barY = sh - barH;
    tftInstance->fillRect(0, barY, sw, barH, C_PANEL);
    tftInstance->drawFastHLine(0, barY, sw, C_BORDER);

    int toW = (sw < 260) ? 68 : 88;
    int sendW = 48;
    int msgW = sw - 16 - toW - sendW - 8;

    String tgtShow = beamPublicScope ? "#public" : (beamTargetHandle.length() ? formatHandle(beamTargetHandle) : "@target");
    if ((int)tgtShow.length() > (toW - 8) / 6) tgtShow = tgtShow.substring(0, (toW - 8) / 6 - 1) + ".";
    tftInstance->fillRoundRect(6, barY + 5, toW, 24, 5, C_CARD);
    tftInstance->drawRoundRect(6, barY + 5, toW, 24, 5, C_CYAN);
    tftInstance->setTextDatum(MC_DATUM);
    tftInstance->setTextColor(C_CYAN, C_CARD);
    tftInstance->drawString(tgtShow, 6 + toW / 2, barY + 17, 1);

    int msgX = 6 + toW + 4;
    tftInstance->fillRoundRect(msgX, barY + 5, msgW, 24, 5, C_CARD);
    tftInstance->drawRoundRect(msgX, barY + 5, msgW, 24, 5, C_BORDER);
    tftInstance->setTextDatum(ML_DATUM);
    tftInstance->setTextColor(beamContent.length() ? TFT_WHITE : C_MUTED, C_CARD);
    String mShow = beamContent.length() ? beamContent : "Message...";
    if ((int)mShow.length() > (msgW - 10) / 6) mShow = mShow.substring(0, (msgW - 10) / 6 - 2) + "..";
    tftInstance->drawString(mShow, msgX + 6, barY + 17, 1);

    int sendX = sw - 6 - sendW;
    tftInstance->fillRoundRect(sendX, barY + 5, sendW, 24, 5, C_GREEN);
    tftInstance->setTextDatum(MC_DATUM);
    tftInstance->setTextColor(TFT_BLACK, C_GREEN);
    tftInstance->drawString("Send", sendX + sendW / 2, barY + 17, 1);
    tftInstance->setTextDatum(TL_DATUM);
}

void KryonCloudUI::handleBeamTouch(uint16_t x, uint16_t y) {
    int sw = tftInstance->width();
    int sh = tftInstance->height();
    if (y <= 50) { handleTopNavTouch(x, y); return; }

    // Sub-bar
    if (y >= 51 && y <= 75) {
        int pillW = 68;
        if ((int)x <= 8 + pillW) {
            beamPublicScope = false;
            s_scrollY = 0.0f; s_scrollTargetY = 0.0f;
            drawBeamScreen();
        } else if ((int)x <= 8 + pillW * 2 + 10) {
            beamPublicScope = true;
            s_scrollY = 0.0f; s_scrollTargetY = 0.0f;
            drawBeamScreen();
        } else if ((int)x >= sw - 66) {
            if (beamPublicScope) beamPublicLoaded = false;
            else beamInboxLoaded = false;
            drawBeamScreen();
        }
        return;
    }

    // Bottom compose bar
    int barY = sh - 34;
    if ((int)y >= barY) {
        int toW = (sw < 260) ? 68 : 88;
        int sendW = 48;
        if ((int)x <= 6 + toW) {
            if (!beamPublicScope) {
                String t = MyKeyboard::getString(beamTargetHandle, "Recipient Handle (@user):", 32);
                if (t.length() > 0) beamTargetHandle = formatHandle(t);
                drawTopNav();
                drawBeamScreen();
            }
        } else if ((int)x >= sw - 6 - sendW) {
            bool kbdOpened = false;
            String target = beamPublicScope ? String("#public") : formatHandle(beamTargetHandle);
            if (!beamPublicScope && target.length() == 0) {
                String t = MyKeyboard::getString("", "Recipient Handle (@user):", 32);
                kbdOpened = true;
                if (t.length() > 0) beamTargetHandle = formatHandle(t);
                target = beamTargetHandle;
            }
            if (beamContent.length() == 0) {
                beamContent = MyKeyboard::getString("", "Message:", 160);
                kbdOpened = true;
            }
            if (kbdOpened) drawTopNav();
            if (target.length() > 0 && beamContent.length() > 0) {
                bool ok = beamPublicScope
                    ? KryonCloudManager::broadcastPublicBeam(beamContent, "public")
                    : KryonCloudManager::sendBeamMessage(target, beamContent, "TEXT");
                if (ok) {
                    sentBeamHistory.push_back({ target, beamContent, "TEXT" });
                    beamContent = "";
                    beamStatusToast = "Sent!";
                    beamStatusToastTime = millis();
                    s_scrollY = 99999.0f;
                } else {
                    beamStatusToast = "Send Failed";
                    beamStatusToastTime = millis();
                }
            }
            drawBeamScreen();
            s_scrollY = s_maxScrollY;
            s_scrollTargetY = s_maxScrollY;
            drawBeamScreen();
        } else {
            String m = MyKeyboard::getString(beamContent, "Type message:", 160);
            if (m.length() > 0) beamContent = m;
            drawTopNav();
            drawBeamScreen();
        }
        return;
    }

    // Tap received bubble -> 1-tap reply target
    const auto& list = beamPublicScope ? cachedPublicMessages : cachedBeamMessages;
    for (const auto& hz : s_hitZones) {
        if ((int)x >= hz.x && (int)x <= hz.x + hz.w && (int)y >= hz.y && (int)y <= hz.y + hz.h) {
            if (hz.action >= 0 && hz.action < (int)list.size()) {
                beamTargetHandle = formatHandle(list[hz.action].senderHandle);
                beamPublicScope = false;
                beamStatusToast = "Reply to " + beamTargetHandle;
                beamStatusToastTime = millis();
                drawBeamScreen();
            }
            return;
        }
    }
}

// ============================================================================
// 5. KRYON DRIVE (Clean Explorer — Backup & Restore Removed)
// ============================================================================
void KryonCloudUI::drawStorageScreen() {
    int sw = tftInstance->width();
    int sh = tftInstance->height();

    if (storageStatusToast.length() > 0 && millis() - storageStatusToastTime > 3000) {
        storageStatusToast = "";
    }

    if (!manifestLoaded) {
        tftInstance->fillRect(0, 51, sw, sh - 51, C_BG);
        tftInstance->setTextDatum(MC_DATUM);
        tftInstance->setTextColor(C_CYAN, C_BG);
        tftInstance->drawString("Loading KryonDrive...", sw / 2, sh / 2, 2);
        KryonCloudManager::fetchStorageManifest(cachedSharedFiles, cachedDeviceFiles);
        manifestLoaded = true;
    }

    // Sub-bar (y = 51..75): Device | Shared | Upload | Refresh
    tftInstance->fillRect(0, 51, sw, 25, C_PANEL);
    tftInstance->drawFastHLine(0, 75, sw, C_BORDER);

    int pillW = (sw < 260) ? 48 : 58;
    int upW   = (sw < 260) ? 50 : 58;
    int refW  = (sw < 260) ? 50 : 58;

    // 1. Device (first)
    tftInstance->fillRoundRect(6, 54, pillW, 18, 4, storageScopeDevice ? C_BLUE : C_CARD);
    tftInstance->setTextDatum(MC_DATUM);
    tftInstance->setTextColor(storageScopeDevice ? TFT_WHITE : C_MUTED, storageScopeDevice ? C_BLUE : C_CARD);
    tftInstance->drawString("Device", 6 + pillW / 2, 63, 1);

    // 2. Shared (second)
    int shX = 6 + pillW + 4;
    tftInstance->fillRoundRect(shX, 54, pillW, 18, 4, !storageScopeDevice ? C_BLUE : C_CARD);
    tftInstance->setTextColor(!storageScopeDevice ? TFT_WHITE : C_MUTED, !storageScopeDevice ? C_BLUE : C_CARD);
    tftInstance->drawString("Shared", shX + pillW / 2, 63, 1);

    // 3. Upload (FilePicker)
    int refX = sw - 6 - refW;
    int upX  = refX - 4 - upW;
    tftInstance->fillRoundRect(upX, 54, upW, 18, 4, C_EMERALD);
    tftInstance->drawRoundRect(upX, 54, upW, 18, 4, C_GREEN);
    tftInstance->setTextColor(TFT_WHITE, C_EMERALD);
    tftInstance->drawString("Upload", upX + upW / 2, 63, 1);

    // 4. Refresh
    tftInstance->fillRoundRect(refX, 54, refW, 18, 4, C_CARD);
    tftInstance->drawRoundRect(refX, 54, refW, 18, 4, C_CYAN);
    tftInstance->setTextColor(C_CYAN, C_CARD);
    tftInstance->drawString("Refresh", refX + refW / 2, 63, 1);

    // File list sprite (y = 76 .. sh)
    int listTop = 76;
    int listH = sh - listTop;
    TFT_eSprite* spr = ensureCloudSprite(tftInstance, sw, listH);
    s_hitZones.clear();

    if (spr) {
        spr->fillSprite(C_BG);
        const auto& list = storageScopeDevice ? cachedDeviceFiles : cachedSharedFiles;

        if (list.empty()) {
            spr->setTextDatum(MC_DATUM);
            spr->setTextColor(C_MUTED, C_BG);
            spr->drawString("No files in this drive scope", sw / 2, listH / 2, 2);
            s_maxScrollY = 0.0f;
            s_scrollY = 0.0f;
        } else {
            int rowH = 38;
            int yCursor = 6 - (int)s_scrollY;
            for (size_t i = 0; i < list.size(); i++) {
                const CloudFileItem& cf = list[i];
                if (yCursor + rowH >= 0 && yCursor < listH) {
                    spr->fillRoundRect(8, yCursor, sw - 18, 34, 5, C_CARD);
                    spr->drawRoundRect(8, yCursor, sw - 18, 34, 5, C_BORDER);

                    spr->setTextDatum(TL_DATUM);
                    spr->setTextColor(TFT_WHITE, C_CARD);
                    String fn = cf.filename;
                    int maxFn = max(10, (sw - 120) / 6);
                    if ((int)fn.length() > maxFn) fn = fn.substring(0, maxFn - 2) + "..";
                    spr->drawString(fn, 14, yCursor + 5, 1);

                    spr->setTextColor(C_MUTED, C_CARD);
                    spr->drawString(String((cf.fileSize + 1023) / 1024) + " KB", 14, yCursor + 19, 1);

                    // [DL] and [Del] buttons
                    int dlX = sw - 82;
                    spr->fillRoundRect(dlX, yCursor + 6, 32, 22, 4, C_BLUE);
                    spr->setTextDatum(MC_DATUM);
                    spr->setTextColor(TFT_WHITE, C_BLUE);
                    spr->drawString("DL", dlX + 16, yCursor + 17, 1);
                    s_hitZones.push_back({ (int16_t)dlX, (int16_t)(listTop + yCursor + 6), 32, 22, (int)i * 2 });

                    int delX = sw - 44;
                    spr->fillRoundRect(delX, yCursor + 6, 30, 22, 4, 0x9000);
                    spr->setTextColor(TFT_WHITE, 0x9000);
                    spr->drawString("Del", delX + 15, yCursor + 17, 1);
                    s_hitZones.push_back({ (int16_t)delX, (int16_t)(listTop + yCursor + 6), 30, 22, (int)i * 2 + 1 });
                }
                yCursor += rowH;
            }
            int totalH = 12 + (int)list.size() * rowH;
            s_maxScrollY = max(0.0f, (float)(totalH - listH));
            if (s_scrollY > s_maxScrollY) s_scrollY = s_maxScrollY;
            drawScrollbar(spr, sw, listH, s_scrollY, s_maxScrollY);
        }

        if (storageStatusToast.length() > 0) {
            spr->fillRoundRect(16, 4, sw - 32, 18, 4, C_BLUE);
            spr->setTextDatum(MC_DATUM);
            spr->setTextColor(TFT_WHITE, C_BLUE);
            spr->drawString(storageStatusToast, sw / 2, 13, 1);
        }

        tftInstance->resetViewport();
        tftInstance->setSwapBytes(false);
        spr->pushSprite(0, listTop);
    }
}

static void drawDriveTransferBar(TFT_eSPI* tft, const char* title, size_t cur, size_t tot, uint16_t accent) {
    if (!tft) return;
    int sw = tft->width();
    int sh = tft->height();
    int mw = sw - 40, mh = 86, mx = 20, my = (sh - mh) / 2;
    int pct = (tot > 0) ? (int)min(100ULL, ((uint64_t)cur * 100ULL) / tot) : 0;

    tft->fillRoundRect(mx, my, mw, mh, 6, C_PANEL);
    tft->drawRoundRect(mx, my, mw, mh, 6, accent);
    tft->setTextDatum(TC_DATUM);
    tft->setTextColor(accent, C_PANEL);
    tft->drawString(String(title) + " (" + String(pct) + "%)", sw / 2, my + 10, 2);

    int barW = mw - 30, barH = 14, barX = mx + 15, barY = my + 36;
    tft->drawRect(barX, barY, barW, barH, TFT_WHITE);
    int fillW = map(constrain(pct, 0, 100), 0, 100, 0, barW - 2);
    if (fillW > 0) tft->fillRect(barX + 1, barY + 1, fillW, barH - 2, accent);

    tft->setTextColor(C_MUTED, C_PANEL);
    String sub = String((cur + 1023) / 1024) + " KB" + (tot > 0 ? (" / " + String((tot + 1023) / 1024) + " KB") : "");
    tft->drawString(sub, sw / 2, my + 60, 1);
    esp_task_wdt_reset();
}

void KryonCloudUI::handleStorageTouch(uint16_t x, uint16_t y) {
    int sw = tftInstance->width();
    if (y <= 50) { handleTopNavTouch(x, y); return; }

    if (y >= 51 && y <= 75) {
        int pillW = (sw < 260) ? 48 : 58;
        int upW   = (sw < 260) ? 50 : 58;
        int refW  = (sw < 260) ? 50 : 58;
        int shX   = 6 + pillW + 4;
        int refX  = sw - 6 - refW;
        int upX   = refX - 4 - upW;

        if ((int)x <= 6 + pillW) {
            storageScopeDevice = true;
            s_scrollY = 0.0f; s_scrollTargetY = 0.0f;
            drawStorageScreen();
        } else if ((int)x >= shX && (int)x <= shX + pillW) {
            storageScopeDevice = false;
            s_scrollY = 0.0f; s_scrollTargetY = 0.0f;
            drawStorageScreen();
        } else if ((int)x >= upX && (int)x < refX) {
            FilePickerOptions opts;
            opts.title = "Upload to KryonDrive";
            opts.startPath = "/local";
            opts.allowDrives = true;
            String chosen = FilePickerDialog::show(tftInstance, opts);
            drawTopNav();
            drawStorageScreen();
            if (chosen.length() > 0) {
                int sl = chosen.lastIndexOf('/');
                String fname = (sl >= 0) ? chosen.substring(sl + 1) : chosen;
                String scope = storageScopeDevice ? "device" : "shared";
                drawDriveTransferBar(tftInstance, "Uploading to Drive", 0, 1, C_GREEN);
                bool ok = KryonCloudManager::uploadCloudFile(chosen, fname, scope,
                    [&](size_t s, size_t tot) { drawDriveTransferBar(tftInstance, "Uploading to Drive", s, tot, C_GREEN); });
                storageStatusToast = ok ? ("Uploaded: " + fname) : "Upload Failed";
                storageStatusToastTime = millis();
                manifestLoaded = false;
                drawStorageScreen();
            }
        } else if ((int)x >= refX) {
            manifestLoaded = false;
            drawStorageScreen();
        }
        return;
    }

    const auto& list = storageScopeDevice ? cachedDeviceFiles : cachedSharedFiles;
    for (const auto& hz : s_hitZones) {
        if ((int)x >= hz.x && (int)x <= hz.x + hz.w && (int)y >= hz.y && (int)y <= hz.y + hz.h) {
            int idx = hz.action / 2;
            bool isDel = (hz.action % 2) == 1;
            if (idx >= 0 && idx < (int)list.size()) {
                if (isDel) {
                    bool ok = KryonCloudManager::deleteCloudFile(list[idx].path, list[idx].scope);
                    storageStatusToast = ok ? "Deleted!" : "Delete Failed";
                    storageStatusToastTime = millis();
                    manifestLoaded = false;
                } else {
                    String localDest = "/local/cloud_" + list[idx].filename;
                    size_t fsz = list[idx].fileSize;
                    drawDriveTransferBar(tftInstance, "Downloading File", 0, fsz, C_CYAN);
                    bool ok = KryonCloudManager::downloadCloudFile(
                        list[idx].downloadUrl.length() ? list[idx].downloadUrl : list[idx].path,
                        localDest, list[idx].scope,
                        [&](size_t r, size_t tot) { drawDriveTransferBar(tftInstance, "Downloading File", r, tot > 0 ? tot : fsz, C_CYAN); });
                    storageStatusToast = ok ? ("Saved: " + localDest) : "Download Failed";
                    storageStatusToastTime = millis();
                }
                drawStorageScreen();
            }
            return;
        }
    }
}

// ============================================================================
// 6. USAGE & QUOTAS + BAN STATUS
// ============================================================================
void KryonCloudUI::drawLimitsScreen() {
    int sw = tftInstance->width();
    int sh = tftInstance->height();
    tftInstance->fillRect(0, 51, sw, sh - 51, C_BG);

    const CloudLimits& lim = KryonCloudManager::getLimits();
    int cardW = sw - 16;

    // AI Quota Card
    tftInstance->fillRoundRect(8, 60, cardW, 64, 6, C_CARD);
    tftInstance->drawRoundRect(8, 60, cardW, 64, 6, C_BORDER);
    tftInstance->setTextDatum(TL_DATUM);
    tftInstance->setTextColor(TFT_WHITE, C_CARD);
    tftInstance->drawString("Daily AI Requests", 16, 68, 2);
    tftInstance->setTextDatum(TR_DATUM);
    tftInstance->setTextColor(C_AMBER, C_CARD);
    tftInstance->drawString(String(lim.dailyAiUsed) + " / " + String(lim.dailyAiLimit), sw - 16, 70, 2);

    int trackW = cardW - 16;
    tftInstance->drawRoundRect(16, 94, trackW, 10, 3, C_BORDER);
    int aiW = (lim.dailyAiLimit > 0) ? (lim.dailyAiUsed * (trackW - 4)) / lim.dailyAiLimit : 0;
    aiW = constrain(aiW, 0, trackW - 4);
    if (aiW > 0) tftInstance->fillRoundRect(18, 96, aiW, 6, 2, C_AMBER);
    tftInstance->setTextDatum(TL_DATUM);
    tftInstance->setTextColor(C_MUTED, C_CARD);
    tftInstance->drawString("Remaining: " + String(lim.dailyAiRemaining), 16, 109, 1);

    // Storage Quota Card
    tftInstance->fillRoundRect(8, 132, cardW, 64, 6, C_CARD);
    tftInstance->drawRoundRect(8, 132, cardW, 64, 6, C_BORDER);
    tftInstance->setTextColor(TFT_WHITE, C_CARD);
    tftInstance->drawString("KryonDrive Quota", 16, 140, 2);
    tftInstance->setTextDatum(TR_DATUM);
    tftInstance->setTextColor(C_GREEN, C_CARD);
    tftInstance->drawString(String(lim.storageUsedBytes / 1024) + " KB / " + String(lim.storageQuotaMb) + " MB", sw - 16, 142, 1);

    tftInstance->drawRoundRect(16, 166, trackW, 10, 3, C_BORDER);
    int strW = (lim.storageQuotaBytes > 0) ? (int)((lim.storageUsedBytes * (uint64_t)(trackW - 4)) / lim.storageQuotaBytes) : 0;
    strW = constrain(strW, 0, trackW - 4);
    if (strW > 0) tftInstance->fillRoundRect(18, 168, strW, 6, 2, C_GREEN);
    tftInstance->setTextDatum(TL_DATUM);
    tftInstance->setTextColor(C_MUTED, C_CARD);
    tftInstance->drawString("Free: " + String(lim.storageRemainingBytes / 1024) + " KB", 16, 181, 1);
}

void KryonCloudUI::handleLimitsTouch(uint16_t x, uint16_t y) {
    if (y <= 50) { handleTopNavTouch(x, y); return; }
    KryonCloudManager::fetchAccountLimits();
    drawLimitsScreen();
}

void KryonCloudUI::drawBanStatusScreen() {
    int sw = tftInstance->width();
    int sh = tftInstance->height();
    tftInstance->fillRect(0, 51, sw, sh - 51, C_BG);
    tftInstance->fillRoundRect(12, 68, sw - 24, sh - 88, 8, C_CARD);
    tftInstance->drawRoundRect(12, 68, sw - 24, sh - 88, 8, C_RED);
    tftInstance->setTextDatum(MC_DATUM);
    tftInstance->setTextColor(C_RED, C_CARD);
    tftInstance->drawString("Device Suspended", sw / 2, 96, 2);
    tftInstance->setTextColor(TFT_WHITE, C_CARD);
    tftInstance->drawString(cachedBanStatus.banReason.length() ? cachedBanStatus.banReason : "Check KryonCloud Web", sw / 2, 128, 1);
}

void KryonCloudUI::handleBanStatusTouch(uint16_t x, uint16_t y) {
    if (y <= 50) handleTopNavTouch(x, y);
}

// ============================================================================
// LOOP, SMOOTH SCROLL & TOUCH/KEY DISPATCHERS
// ============================================================================
void KryonCloudUI::loop() {
    if (currentSubState == CLOUD_STATE_PAIRING && isWaitingForClaim && activePairingCode.length() > 0) {
        if (millis() - lastWaitPollTime > 3000) {
            lastWaitPollTime = millis();
            if (KryonCloudManager::pollPairingWait(activePairingCode, 5000)) {
                isWaitingForClaim = false;
                activePairingCode = "";
                resetToHome();
                draw();
            }
        }
    }
    tickAnimation();
}

void KryonCloudUI::tickAnimation() {
    if (!s_scrollAnimating || s_isDragging || !tftInstance) return;
    float diff = s_scrollTargetY - s_scrollY;
    if (fabsf(diff) < 1.5f) {
        s_scrollY = s_scrollTargetY;
        s_scrollAnimating = false;
    } else {
        s_scrollY += diff * 0.42f;
    }
    if (currentSubState == CLOUD_STATE_KRYON_AI) drawKryonAIScreen();
    else if (currentSubState == CLOUD_STATE_KRYON_BEAM) drawBeamScreen();
    else if (currentSubState == CLOUD_STATE_STORAGE) drawStorageScreen();
}

void KryonCloudUI::handleTouch(uint16_t x, uint16_t y) {
    if (!tftInstance) return;
    s_touchStartX = (int)x;
    s_touchStartY = (int)y;
    s_lastDragY = (int)y;
    s_touchStartScrollY = s_scrollY;
    s_isDragging = false;
    s_scrollAnimating = false;
}

void KryonCloudUI::handleTouchMove(uint16_t x, uint16_t y) {
    if (!tftInstance || s_touchStartY < 0) return;
    if (currentSubState != CLOUD_STATE_KRYON_AI &&
        currentSubState != CLOUD_STATE_KRYON_BEAM &&
        currentSubState != CLOUD_STATE_STORAGE) return;
    if (s_touchStartY <= 75) return;
    if (currentSubState != CLOUD_STATE_STORAGE && s_touchStartY >= tftInstance->height() - 34) return;

    if (s_lastDragY >= 0 && abs((int)y - s_lastDragY) < 2) return;
    int dy = (int)y - s_touchStartY;
    if (abs(dy) >= 6) s_isDragging = true;
    s_lastDragY = (int)y;

    if (s_isDragging) {
        float ny = s_touchStartScrollY - (float)dy;
        if (ny < 0.0f) ny = 0.0f;
        if (ny > s_maxScrollY) ny = s_maxScrollY;
        s_scrollY = ny;
        s_scrollTargetY = ny;
        if (currentSubState == CLOUD_STATE_KRYON_AI) drawKryonAIScreen();
        else if (currentSubState == CLOUD_STATE_KRYON_BEAM) drawBeamScreen();
        else if (currentSubState == CLOUD_STATE_STORAGE) drawStorageScreen();
    }
    (void)x;
}

void KryonCloudUI::handleTouchRelease() {
    if (!tftInstance || s_touchStartX < 0) {
        s_touchStartX = -1;
        s_touchStartY = -1;
        s_lastDragY = -1;
        s_isDragging = false;
        return;
    }

    if (!s_isDragging) {
        uint16_t tx = (uint16_t)s_touchStartX;
        uint16_t ty = (uint16_t)s_touchStartY;
        switch (currentSubState) {
            case CLOUD_STATE_PAIRING:    handlePairingTouch(tx, ty); break;
            case CLOUD_STATE_OVERVIEW:   handleOverviewTouch(tx, ty); break;
            case CLOUD_STATE_KRYON_AI:   handleKryonAITouch(tx, ty); break;
            case CLOUD_STATE_KRYON_BEAM: handleBeamTouch(tx, ty); break;
            case CLOUD_STATE_STORAGE:    handleStorageTouch(tx, ty); break;
            case CLOUD_STATE_LIMITS:     handleLimitsTouch(tx, ty); break;
            case CLOUD_STATE_BAN_STATUS: handleBanStatusTouch(tx, ty); break;
        }
    }

    s_touchStartX = -1;
    s_touchStartY = -1;
    s_lastDragY = -1;
    s_isDragging = false;
}

void KryonCloudUI::handleKey(uint8_t bk) {
    if (!tftInstance) return;
    if (bk == BOARD_KEY_ESC || bk == BOARD_KEY_BACK || bk == BOARD_KEY_DEL) {
        freeRenderCache();
        currentState = 0; // STATE_LAUNCHER
        lastState = -1;
        return;
    }
    if (bk == BOARD_KEY_UP) {
        s_scrollTargetY = max(0.0f, s_scrollTargetY - 40.0f);
        s_scrollAnimating = true;
    } else if (bk == BOARD_KEY_DOWN) {
        s_scrollTargetY = min(s_maxScrollY, s_scrollTargetY + 40.0f);
        s_scrollAnimating = true;
    } else if (bk == BOARD_KEY_LEFT || bk == BOARD_KEY_RIGHT) {
        CloudUISubState states[5] = {
            CLOUD_STATE_OVERVIEW, CLOUD_STATE_KRYON_AI, CLOUD_STATE_KRYON_BEAM,
            CLOUD_STATE_STORAGE, CLOUD_STATE_LIMITS
        };
        int cur = 0;
        for (int i = 0; i < 5; i++) if (currentSubState == states[i]) cur = i;
        if (bk == BOARD_KEY_LEFT && cur > 0) cur--;
        else if (bk == BOARD_KEY_RIGHT && cur < 4) cur++;
        currentSubState = states[cur];
        s_scrollY = 0.0f; s_scrollTargetY = 0.0f;
        draw();
    }
}
