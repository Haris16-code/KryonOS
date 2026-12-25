#include "../../../sdk/kryon_wasm.h"
#include <stdint.h>
#include <stddef.h>

#define C_BG      0x0821
#define C_PANEL   0x10A2
#define C_CARD    0x18E4
#define C_BORDER  0x2965
#define C_WHITE   0xFFFF
#define C_MUTED   0x94B2
#define C_CYAN    0x07FF
#define C_GREEN   0x07E0
#define C_DKGREEN 0x0320
#define C_AMBER   0xFD20
#define C_RED     0xF800

// KryonEmu::EmuButton bitmasks
#define BTN_UP     (1 << 0)
#define BTN_DOWN   (1 << 1)
#define BTN_LEFT   (1 << 2)
#define BTN_RIGHT  (1 << 3)
#define BTN_A      (1 << 4) // FIRE
#define BTN_B      (1 << 5) // RSK
#define BTN_SELECT (1 << 6) // LSK

// KryonEmu::ScaleMode
#define SCALE_NEAREST 0
#define SCALE_ASPECT  1
#define SCALE_STRETCH 3

#define MAX_JAR_FILES 16
#define CFG_FILE      "j2me_cfg.bin"
#define CFG_MAGIC     0x4A324D45u // "J2ME"

typedef struct {
    const char *label;
    const char *opt; // NULL = Auto (matches active viewport)
    int32_t scaleMode;
} J2meSizePreset;

static const J2meSizePreset g_sizePresets[] = {
    { "Auto",          0,         SCALE_ASPECT  },
    { "Full 320x212",  "320x212", SCALE_NEAREST },
    { "240x212 (1:1)", "240x212", SCALE_NEAREST },
    { "Fit 240x320",   "240x320", SCALE_ASPECT  },
    { "176x208 (1:1)", "176x208", SCALE_NEAREST },
    { "128x160 (1:1)", "128x160", SCALE_NEAREST }
};
#define NUM_PRESETS 6

// Configurable actions: 0=UP, 1=DOWN, 2=LEFT, 3=RIGHT, 4=FIRE, 5=LSK, 6=RSK, 7=QUIT
#define NUM_ACTIONS 8
static const char *g_actionNames[NUM_ACTIONS] = {
    "UP", "DOWN", "LEFT", "RIGHT", "FIRE", "LSK", "RSK", "QUIT"
};
static const int32_t g_actionMasks[NUM_ACTIONS] = {
    BTN_UP, BTN_DOWN, BTN_LEFT, BTN_RIGHT, BTN_A, BTN_SELECT, BTN_B, 0
};

typedef struct {
    uint32_t magic;
    int32_t  sizeIdx;
    int32_t  showSoftkeys;     // 0 = hidden (full screen), 1 = visible
    int32_t  keys[NUM_ACTIONS]; // 0 = disabled/unassigned
} J2meConfig;

static J2meConfig g_cfg;
static int32_t SW = 320, SH = 240;
static int32_t g_useSprite = 0;
static char    g_jarFiles[MAX_JAR_FILES][64];
static int32_t g_jarCount = 0;
static char    g_statusMsg[64] = "Select a .jar (Native KryonEMU)";
static uint16_t g_statusCol = C_CYAN;

static int s_len(const char *s) { int n = 0; while (s && s[n]) n++; return n; }
static void s_copy(char *d, const char *s, int m) {
    int i = 0; while (s && s[i] && i < m - 1) { d[i] = s[i]; i++; } d[i] = '\0';
}
static int endsWithJar(const char *s) {
    int l = s_len(s);
    if (l < 4) return 0;
    const char *e = s + l - 4;
    return (e[0] == '.' &&
            (e[1] == 'j' || e[1] == 'J') &&
            (e[2] == 'a' || e[2] == 'A') &&
            (e[3] == 'r' || e[3] == 'R'));
}
static int hit(int32_t tx, int32_t ty, int32_t x, int32_t y, int32_t w, int32_t h) {
    return (tx >= x && tx <= x + w && ty >= y && ty <= y + h);
}

static void resetDefaultConfig(void) {
    g_cfg.magic = CFG_MAGIC;
    g_cfg.sizeIdx = 0; // Auto
    g_cfg.showSoftkeys = kryon_kbIsAvailable() ? 0 : 1;
    g_cfg.keys[0] = 'w';  // UP
    g_cfg.keys[1] = 's';  // DOWN
    g_cfg.keys[2] = 'a';  // LEFT
    g_cfg.keys[3] = 'd';  // RIGHT
    g_cfg.keys[4] = '\r'; // FIRE (Enter)
    g_cfg.keys[5] = '[';  // LSK
    g_cfg.keys[6] = ']';  // RSK
    g_cfg.keys[7] = 'q';  // QUIT
}

static void loadConfig(void) {
    resetDefaultConfig();
    if (kryon_fsExists(CFG_FILE)) {
        J2meConfig tmp;
        if (kryon_fsReadBinary(CFG_FILE, (uint8_t*)&tmp, sizeof(tmp)) == (int32_t)sizeof(tmp) && tmp.magic == CFG_MAGIC) {
            g_cfg = tmp;
            if (g_cfg.sizeIdx < 0 || g_cfg.sizeIdx >= NUM_PRESETS) g_cfg.sizeIdx = 0;
            g_cfg.showSoftkeys = g_cfg.showSoftkeys ? 1 : 0;
        }
    }
}

static void saveConfig(void) {
    g_cfg.magic = CFG_MAGIC;
    kryon_fsWriteBinary(CFG_FILE, (const uint8_t*)&g_cfg, sizeof(g_cfg));
}

static void formatKeyName(int32_t k, char *out, int maxLen) {
    if (k == 0) { s_copy(out, "OFF", maxLen); return; }
    if (k == '\r' || k == '\n') { s_copy(out, "ENTER", maxLen); return; }
    if (k == ' ') { s_copy(out, "SPACE", maxLen); return; }
    if (k == 27) { s_copy(out, "ESC", maxLen); return; }
    if (k == 8 || k == 127) { s_copy(out, "BKSP", maxLen); return; }
    if (k == 0xB5) { s_copy(out, "UP", maxLen); return; }
    if (k == 0xB6) { s_copy(out, "DOWN", maxLen); return; }
    if (k == 0xB4) { s_copy(out, "LEFT", maxLen); return; }
    if (k == 0xB7) { s_copy(out, "RIGHT", maxLen); return; }
    if (k >= 'a' && k <= 'z') { out[0] = (char)(k - 32); out[1] = '\0'; return; }
    if (k >= 33 && k <= 126) { out[0] = (char)k; out[1] = '\0'; return; }
    s_copy(out, "KEY", maxLen);
}

static int32_t normalizeKey(int32_t k) {
    if (k >= 'A' && k <= 'Z') return k + 32;
    if (k == '\n') return '\r';
    return k;
}

static void scanLocalJars(void) {
    g_jarCount = 0;
    char dirBuf[1024]; dirBuf[0] = '\0';
    if (kryon_fsListDir(".", dirBuf, sizeof(dirBuf)) <= 0) return;
    int p = 0;
    while (dirBuf[p] && g_jarCount < MAX_JAR_FILES) {
        char name[64]; int ni = 0;
        while (dirBuf[p] && dirBuf[p] != '\n' && dirBuf[p] != '\r' && dirBuf[p] != ',') {
            if (ni < 62) name[ni++] = dirBuf[p];
            p++;
        }
        name[ni] = '\0';
        while (dirBuf[p] == '\n' || dirBuf[p] == '\r' || dirBuf[p] == ',') p++;
        if (ni > 4 && endsWithJar(name)) {
            s_copy(g_jarFiles[g_jarCount++], name, 64);
        }
    }
}

static void renderLauncher(void) {
    if (g_useSprite) kryon_bindSprite(1);
    kryon_fillScreen(C_BG);

    // Header
    kryon_fillRect(0, 0, SW, 34, C_PANEL);
    kryon_drawFastHLine(0, 34, SW, C_CYAN);
    kryon_setTextColor(C_CYAN, C_PANEL);
    kryon_drawString("J2ME Emulator", 10, 9, 2);

    // Settings button in header (shifted left of top-right OS X area)
    kryon_fillRoundRect(SW - 92, 5, 56, 24, 5, C_CARD);
    kryon_drawRoundRect(SW - 92, 5, 56, 24, 5, C_AMBER);
    kryon_setTextColor(C_AMBER, C_CARD);
    kryon_drawString("CONFIG", SW - 82, 13, 1);

    // Browse & Size Selector row
    int32_t browseW = (SW - 26) * 56 / 100;
    int32_t sizeX = 10 + browseW + 6;
    int32_t sizeW = SW - 10 - sizeX;
    kryon_fillRoundRect(10, 42, browseW, 34, 8, C_DKGREEN);
    kryon_drawRoundRect(10, 42, browseW, 34, 8, C_GREEN);
    kryon_setTextColor(C_WHITE, C_DKGREEN);
    kryon_drawString("Browse .jar...", 16, 52, 2);

    kryon_fillRoundRect(sizeX, 42, sizeW, 34, 8, C_CARD);
    kryon_drawRoundRect(sizeX, 42, sizeW, 34, 8, C_CYAN);
    kryon_setTextColor(C_CYAN, C_CARD);
    kryon_drawString("SIZE", sizeX + 8, 46, 1);
    kryon_setTextColor(C_WHITE, C_CARD);
    kryon_drawString(g_sizePresets[g_cfg.sizeIdx].label, sizeX + 8, 58, 1);

    // Status bar
    kryon_fillRoundRect(10, 82, SW - 20, 22, 5, C_PANEL);
    kryon_setTextColor(g_statusCol, C_PANEL);
    kryon_drawString(g_statusMsg, 16, 89, 1);

    // Local .jar list
    kryon_setTextColor(C_MUTED, C_BG);
    kryon_drawString("LOCAL .JAR GAMES", 12, 110, 1);

    if (g_jarCount == 0) {
        kryon_fillRoundRect(10, 124, SW - 20, 44, 6, C_PANEL);
        kryon_drawRoundRect(10, 124, SW - 20, 44, 6, C_BORDER);
        kryon_setTextColor(C_MUTED, C_PANEL);
        kryon_drawString("No .jar in app folder. Tap Browse.", 24, 142, 1);
    } else {
        int32_t maxRows = (SH - 128) / 34;
        if (maxRows > 3) maxRows = 3;
        for (int32_t i = 0; i < maxRows && i < g_jarCount; i++) {
            int32_t ry = 124 + i * 34;
            kryon_fillRoundRect(10, ry, SW - 20, 30, 6, C_CARD);
            kryon_drawRoundRect(10, ry, SW - 20, 30, 6, C_BORDER);
            kryon_fillRoundRect(10, ry, 5, 30, 3, C_AMBER);
            kryon_setTextColor(C_WHITE, C_CARD);
            kryon_drawString(g_jarFiles[i], 22, ry + 11, 1);
            kryon_setTextColor(C_GREEN, C_CARD);
            kryon_drawString("PLAY", SW - 44, ry + 11, 1);
        }
    }

    if (g_useSprite) { kryon_bindSprite(0); kryon_pushSprite(0, 0); }
}

static void renderSettings(int32_t waitAction) {
    if (g_useSprite) kryon_bindSprite(1);
    kryon_fillScreen(C_BG);

    // Header
    kryon_fillRect(0, 0, SW, 32, C_PANEL);
    kryon_drawFastHLine(0, 32, SW, C_AMBER);
    kryon_setTextColor(C_AMBER, C_PANEL);
    kryon_drawString("Controls & UI", 10, 8, 2);

    kryon_fillRoundRect(SW - 86, 4, 50, 24, 5, C_DKGREEN);
    kryon_drawRoundRect(SW - 86, 4, 50, 24, 5, C_GREEN);
    kryon_setTextColor(C_WHITE, C_DKGREEN);
    kryon_drawString("BACK", SW - 74, 12, 1);

    // Softkeys toggle + Reset Defaults
    int32_t halfW = (SW - 26) / 2;
    uint16_t skCol = g_cfg.showSoftkeys ? C_DKGREEN : C_CARD;
    kryon_fillRoundRect(10, 38, halfW, 26, 6, skCol);
    kryon_drawRoundRect(10, 38, halfW, 26, 6, g_cfg.showSoftkeys ? C_GREEN : C_BORDER);
    kryon_setTextColor(C_WHITE, skCol);
    kryon_drawString(g_cfg.showSoftkeys ? "Softkeys: ON" : "Softkeys: OFF", 24, 47, 1);

    kryon_fillRoundRect(16 + halfW, 38, halfW, 26, 6, C_CARD);
    kryon_drawRoundRect(16 + halfW, 38, halfW, 26, 6, C_AMBER);
    kryon_setTextColor(C_AMBER, C_CARD);
    kryon_drawString("Reset Defaults", 28 + halfW, 47, 1);

    // 2x4 Grid for Key Assignments + Disable button on right of each cell
    int32_t colW = (SW - 26) / 2;
    for (int32_t i = 0; i < NUM_ACTIONS; i++) {
        int32_t col = i & 1;
        int32_t row = i >> 1;
        int32_t cx = 10 + col * (colW + 6);
        int32_t cy = 72 + row * 34;

        uint16_t bg = (waitAction == i) ? C_DKGREEN : C_CARD;
        uint16_t bd = (waitAction == i) ? C_GREEN : C_BORDER;
        kryon_fillRoundRect(cx, cy, colW - 26, 28, 5, bg);
        kryon_drawRoundRect(cx, cy, colW - 26, 28, 5, bd);

        kryon_setTextColor(C_CYAN, bg);
        kryon_drawString(g_actionNames[i], cx + 6, cy + 10, 1);

        char kbuf[12];
        if (waitAction == i) s_copy(kbuf, "PRESS KEY", sizeof(kbuf));
        else formatKeyName(g_cfg.keys[i], kbuf, sizeof(kbuf));
        kryon_setTextColor(g_cfg.keys[i] ? C_WHITE : C_MUTED, bg);
        kryon_drawString(kbuf, cx + 48, cy + 10, 1);

        // Disable ("X") button for this binding
        kryon_fillRoundRect(cx + colW - 22, cy, 22, 28, 5, C_PANEL);
        kryon_drawRoundRect(cx + colW - 22, cy, 22, 28, 5, C_RED);
        kryon_setTextColor(C_RED, C_PANEL);
        kryon_drawString("X", cx + colW - 14, cy + 10, 1);
    }

    // Bottom hint
    kryon_setTextColor(C_MUTED, C_BG);
    kryon_drawString("Tap action then press T-Deck key; X disables.", 10, SH - 14, 1);

    if (g_useSprite) { kryon_bindSprite(0); kryon_pushSprite(0, 0); }
}

static void runSettingsScreen(void) {
    int32_t waitAction = -1;
    int32_t wasTouched = 0, downX = 0, downY = 0;
    int32_t dirty = 1;
    kryon_kbClear();

    while (!kryon_shouldExit()) {
        if (dirty) {
            renderSettings(waitAction);
            dirty = 0;
        }

        if (waitAction >= 0 && kryon_kbHasKey()) {
            int32_t k = normalizeKey(kryon_kbGetKey());
            g_cfg.keys[waitAction] = (k == 27) ? 0 : k; // Esc clears/cancels
            waitAction = -1;
            saveConfig();
            dirty = 1;
        }

        int32_t tx = 0, ty = 0;
        int32_t touched = kryon_getTouch(&tx, &ty);
        if (touched && !wasTouched) {
            downX = tx; downY = ty;
        } else if (!touched && wasTouched) {
            int32_t halfW = (SW - 26) / 2;
            if (hit(downX, downY, SW - 86, 4, 50, 24)) {
                saveConfig();
                return;
            } else if (hit(downX, downY, 10, 38, halfW, 26)) {
                g_cfg.showSoftkeys = !g_cfg.showSoftkeys;
                saveConfig();
                dirty = 1;
            } else if (hit(downX, downY, 16 + halfW, 38, halfW, 26)) {
                resetDefaultConfig();
                waitAction = -1;
                saveConfig();
                dirty = 1;
            } else {
                int32_t colW = (SW - 26) / 2;
                for (int32_t i = 0; i < NUM_ACTIONS; i++) {
                    int32_t col = i & 1;
                    int32_t row = i >> 1;
                    int32_t cx = 10 + col * (colW + 6);
                    int32_t cy = 72 + row * 34;
                    if (hit(downX, downY, cx + colW - 22, cy, 22, 28)) {
                        g_cfg.keys[i] = 0; // Disable binding
                        if (waitAction == i) waitAction = -1;
                        saveConfig();
                        dirty = 1;
                        break;
                    } else if (hit(downX, downY, cx, cy, colW - 26, 28)) {
                        waitAction = (waitAction == i) ? -1 : i;
                        kryon_kbClear();
                        dirty = 1;
                        break;
                    }
                }
            }
        }
        wasTouched = touched;
        kryon_delay(20);
    }
}

static void drawSoftkeyBar(void) {
    int32_t by = SH - 28;
    int32_t bw = (SW - 10) / 4;
    static const char *labels[4] = { "LSK", "FIRE", "RSK", "EXIT" };
    static const uint16_t cols[4] = { C_CARD, C_PANEL, C_CARD, C_RED };

    kryon_fillRect(0, by, SW, 28, C_PANEL);
    kryon_drawFastHLine(0, by, SW, C_CYAN);
    for (int32_t i = 0; i < 4; i++) {
        int32_t bx = 2 + i * (bw + 2);
        kryon_fillRoundRect(bx, by + 3, bw, 22, 4, cols[i]);
        kryon_drawRoundRect(bx, by + 3, bw, 22, 4, C_BORDER);
        kryon_setTextColor(C_WHITE, cols[i]);
        int32_t lx = bx + (bw - s_len(labels[i]) * 6) / 2;
        kryon_drawString(labels[i], lx, by + 10, 1);
    }
}

static void launchJar(const char *path) {
    if (!path || !path[0]) return;

    if (g_useSprite) { kryon_deleteSprite(); g_useSprite = 0; }
    kryon_fillScreen(C_BG);
    kryon_setTextColor(C_CYAN, C_BG);
    kryon_drawString("Starting Native J2ME...", 36, SH / 2 - 8, 2);

    int32_t gameH = g_cfg.showSoftkeys ? (SH - 28) : SH;
    const J2meSizePreset *pre = &g_sizePresets[g_cfg.sizeIdx];
    const char *sizeOpt = pre->opt;
    if (!sizeOpt) {
        sizeOpt = g_cfg.showSoftkeys ? "320x212" : "320x240";
    }

    if (!kryon_emuLoadWithOptions("j2me", path, sizeOpt)) {
        s_copy(g_statusMsg, "Failed to load .jar in KryonEMU", sizeof(g_statusMsg));
        g_statusCol = C_RED;
        g_useSprite = kryon_createSprite(SW, SH);
        return;
    }

    kryon_emuSetViewport(0, 0, SW, gameH, pre->scaleMode);
    if (!kryon_emuStart()) {
        kryon_emuUnload();
        s_copy(g_statusMsg, "Failed to start J2ME core", sizeof(g_statusMsg));
        g_statusCol = C_RED;
        g_useSprite = kryon_createSprite(SW, SH);
        return;
    }

    if (g_cfg.showSoftkeys) drawSoftkeyBar();

    int32_t hasTb = kryon_deviceHasTrackball();
    int32_t wasTouched = 0;
    int32_t activeBtn = 0;
    int32_t kbMask = 0;
    uint32_t kbClearAt = 0;

    while (!kryon_shouldExit() && kryon_emuIsRunning()) {
        int32_t frameMask = 0;

        // Hardware keyboard input (using custom key map + arrow fallback)
        while (kryon_kbHasKey()) {
            int32_t k = normalizeKey(kryon_kbGetKey());
            if (k == 27 || (g_cfg.keys[7] && k == g_cfg.keys[7])) {
                kryon_emuUnload();
                s_copy(g_statusMsg, "MIDlet closed", sizeof(g_statusMsg));
                g_statusCol = C_CYAN;
                g_useSprite = kryon_createSprite(SW, SH);
                return;
            }
            for (int32_t a = 0; a < 7; a++) {
                if (g_cfg.keys[a] && k == g_cfg.keys[a]) {
                    frameMask |= g_actionMasks[a];
                }
            }
            // Always support hardware arrows & Space as convenient fallbacks if unassigned
            if (k == 0xB5) frameMask |= BTN_UP;
            else if (k == 0xB6) frameMask |= BTN_DOWN;
            else if (k == 0xB4) frameMask |= BTN_LEFT;
            else if (k == 0xB7) frameMask |= BTN_RIGHT;
        }

        // Trackball input
        if (hasTb) {
            int32_t dx = 0, dy = 0;
            kryon_trackballGetDelta(&dx, &dy);
            if (dx <= -2) frameMask |= BTN_LEFT;
            else if (dx >= 2) frameMask |= BTN_RIGHT;
            if (dy <= -2) frameMask |= BTN_UP;
            else if (dy >= 2) frameMask |= BTN_DOWN;
            if (kryon_trackballIsClicked()) frameMask |= BTN_A;
        }

        if (frameMask) {
            kbMask = frameMask;
            kbClearAt = kryon_millis() + 90u;
        } else if (kbMask && kryon_millis() >= kbClearAt) {
            kbMask = 0;
        }

        // Touch input (optional softkeys or MIDlet canvas pointer)
        int32_t tx = 0, ty = 0;
        int32_t touched = kryon_getTouch(&tx, &ty);
        if (touched && !wasTouched) {
            if (g_cfg.showSoftkeys && ty >= gameH) {
                int32_t bw = (SW - 10) / 4;
                int32_t idx = (tx - 2) / (bw + 2);
                if (idx == 0) activeBtn = BTN_SELECT;
                else if (idx == 1) activeBtn = BTN_A;
                else if (idx == 2) activeBtn = BTN_B;
                else if (idx == 3) {
                    kryon_emuUnload();
                    s_copy(g_statusMsg, "MIDlet closed", sizeof(g_statusMsg));
                    g_statusCol = C_CYAN;
                    g_useSprite = kryon_createSprite(SW, SH);
                    return;
                }
            } else {
                kryon_emuSetPointer(tx, ty, 1);
            }
        } else if (touched && wasTouched) {
            if (!activeBtn && (!g_cfg.showSoftkeys || ty < gameH)) {
                kryon_emuSetPointer(tx, ty, 1);
            }
        } else if (!touched && wasTouched) {
            if (activeBtn) activeBtn = 0;
            else kryon_emuSetPointer(tx, ty, 0);
        }
        wasTouched = touched;

        kryon_emuSetInputMask(kbMask | activeBtn);
        kryon_delay(16);
    }

    int32_t st = kryon_emuGetState();
    kryon_emuUnload();
    if (st == 4) { // EMU_STATE_ERROR
        s_copy(g_statusMsg, "J2ME VM error (check serial)", sizeof(g_statusMsg));
        g_statusCol = C_RED;
    } else {
        s_copy(g_statusMsg, "MIDlet finished cleanly", sizeof(g_statusMsg));
        g_statusCol = C_GREEN;
    }
    g_useSprite = kryon_createSprite(SW, SH);
}

int main(void) {
    SW = kryon_screenWidth();
    SH = kryon_screenHeight();
    if (SW <= 0 || SW > 320) SW = 320;
    if (SH <= 0 || SH > 240) SH = 240;

    loadConfig();
    g_useSprite = kryon_createSprite(SW, SH);
    scanLocalJars();

    int32_t wasTouched = 0, downX = 0, downY = 0;
    int32_t dirty = 1;

    while (!kryon_shouldExit()) {
        if (dirty) {
            renderLauncher();
            dirty = 0;
        }

        int32_t tx = 0, ty = 0;
        int32_t touched = kryon_getTouch(&tx, &ty);
        if (touched && !wasTouched) {
            downX = tx; downY = ty;
        } else if (!touched && wasTouched) {
            int32_t browseW = (SW - 26) * 56 / 100;
            int32_t sizeX = 10 + browseW + 6;
            int32_t sizeW = SW - 10 - sizeX;
            if (hit(downX, downY, SW - 92, 5, 56, 24)) {
                runSettingsScreen();
                dirty = 1;
            } else if (hit(downX, downY, 10, 42, browseW, 34)) {
                char picked[192]; picked[0] = '\0';
                if (kryon_fsPick("Select J2ME .jar", 0, picked, sizeof(picked)) > 0 && picked[0]) {
                    launchJar(picked);
                    scanLocalJars();
                }
                dirty = 1;
            } else if (hit(downX, downY, sizeX, 42, sizeW, 34)) {
                g_cfg.sizeIdx = (g_cfg.sizeIdx + 1) % NUM_PRESETS;
                saveConfig();
                dirty = 1;
            } else {
                int32_t maxRows = (SH - 128) / 34;
                if (maxRows > 3) maxRows = 3;
                for (int32_t i = 0; i < maxRows && i < g_jarCount; i++) {
                    int32_t ry = 124 + i * 34;
                    if (hit(downX, downY, 10, ry, SW - 20, 30)) {
                        launchJar(g_jarFiles[i]);
                        dirty = 1;
                        break;
                    }
                }
            }
        }
        wasTouched = touched;
        kryon_delay(20);
    }

    if (g_useSprite) kryon_deleteSprite();
    return 0;
}
