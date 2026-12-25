/**
 * KryonEMU (WAMR Xtensa AOT) - Retro Game Boy Console Engine Frontend
 * Hardware-accelerated DMG/CGB Emulation via KryonEMU Engine
 */

#include "../../../sdk/kryon_wasm.h"

#define SCREEN_W 320
#define SCREEN_H 240

// Joypad button bitmasks (matching src/Emulator/KryonEmuTypes.h)
#define EMU_BTN_UP     (1 << 0)
#define EMU_BTN_DOWN   (1 << 1)
#define EMU_BTN_LEFT   (1 << 2)
#define EMU_BTN_RIGHT  (1 << 3)
#define EMU_BTN_A      (1 << 4)
#define EMU_BTN_B      (1 << 5)
#define EMU_BTN_SELECT (1 << 6)
#define EMU_BTN_START  (1 << 7)

#define EMU_SCALE_ASPECT 1

#define STATE_BROWSER 0
#define STATE_PLAYING 1
#define STATE_MENU    2
#define STATE_HELP    3

#define MAX_ROMS         32
#define MAX_VISIBLE_ROMS 4
#define MENU_ITEMS       10

typedef struct {
    char fileName[64];
    char title[64];
    char path[160];
    char folder[64];
    int32_t size;
    int32_t isGbc;
} RomEntry;

static RomEntry g_roms[MAX_ROMS];
static int32_t g_romCount = 0;
static int32_t g_selectedRomIdx = 0;
static int32_t g_browserScroll = 0;
static int32_t g_sdMounted = 0;
static int32_t g_running = 1;

static int32_t g_appState = STATE_BROWSER;
static int32_t g_helpFromState = STATE_BROWSER;

static int32_t g_currentSlot = 0;
static int32_t g_fastForward = 0;
static int32_t g_inGameMenuIdx = 0;
static const int32_t g_volumeLevels[6] = { 100, 80, 60, 40, 20, 0 };
static int32_t g_volumeIdx = 1;
static int32_t g_currentVolume = 80;

// Input bitmasks & wall-clock hold timers
static int32_t g_touchMask = 0;
static int32_t g_kbMask = 0;
static int32_t g_tbHeldMask = 0;
static int32_t g_lastSentMask = -1;
static uint32_t g_btnHoldUntil[8] = {0};

// Touch debounce
static int32_t g_wasTouched = 0;
static int32_t g_lastTouchX = 0;
static int32_t g_lastTouchY = 0;

// Reusable scratch buffer for fsListDir (keeps stack tiny)
static char g_dirBuf[4096];

// ==========================================
// Minimal String Helpers (nostdlib)
// ==========================================
static int s_len(const char* s) {
    int n = 0;
    while (s && s[n]) n++;
    return n;
}

static void s_copy(char* dst, const char* src, int maxLen) {
    int i = 0;
    if (!dst || maxLen <= 0) return;
    if (src) {
        while (src[i] && i < maxLen - 1) {
            dst[i] = src[i];
            i++;
        }
    }
    dst[i] = '\0';
}

static void s_cat(char* dst, const char* src, int maxLen) {
    int i = s_len(dst);
    int j = 0;
    if (!src) return;
    while (src[j] && i < maxLen - 1) {
        dst[i++] = src[j++];
    }
    dst[i] = '\0';
}

static void s_cat_int(char* dst, int32_t v, int maxLen) {
    char tmp[16];
    int n = 0;
    if (v == 0) {
        s_cat(dst, "0", maxLen);
        return;
    }
    if (v < 0) {
        s_cat(dst, "-", maxLen);
        v = -v;
    }
    while (v > 0 && n < 15) {
        tmp[n++] = (char)('0' + (v % 10));
        v /= 10;
    }
    int cur = s_len(dst);
    while (n > 0 && cur < maxLen - 1) {
        dst[cur++] = tmp[--n];
    }
    dst[cur] = '\0';
}

static int s_eq(const char* a, const char* b) {
    int i = 0;
    while (a[i] && b[i]) {
        if (a[i] != b[i]) return 0;
        i++;
    }
    return a[i] == b[i];
}

static char to_lower_ch(char c) {
    return (c >= 'A' && c <= 'Z') ? (char)(c + 32) : c;
}

static int ends_with_ci(const char* s, const char* suf) {
    int ls = s_len(s), lsf = s_len(suf);
    if (ls < lsf) return 0;
    for (int i = 0; i < lsf; i++) {
        if (to_lower_ch(s[ls - lsf + i]) != to_lower_ch(suf[i])) return 0;
    }
    return 1;
}

// ==========================================
// ROM Scanner
// ==========================================
static void scan_folder(const char* folder) {
    if (g_romCount >= MAX_ROMS) return;
    if (folder[0] == '/' && folder[1] == 's' && folder[2] == 'd' && !g_sdMounted) return;
    if (!kryon_fsExists(folder)) return;

    int32_t cnt = kryon_fsListDir(folder, g_dirBuf, sizeof(g_dirBuf));
    if (cnt <= 0) return;

    char* p = g_dirBuf;
    while (*p && g_romCount < MAX_ROMS) {
        char* nl = p;
        while (*nl && *nl != '\n' && *nl != '\r') nl++;
        char saved = *nl;
        *nl = '\0';

        if (*p) {
            int isGb = ends_with_ci(p, ".gb");
            int isGbc = ends_with_ci(p, ".gbc");
            if (isGb || isGbc) {
                char fullPath[160];
                const char* fileName = p;
                int lastSlash = -1;
                for (int i = 0; p[i]; i++) {
                    if (p[i] == '/') lastSlash = i;
                }
                if (lastSlash >= 0) {
                    fileName = p + lastSlash + 1;
                    s_copy(fullPath, p, sizeof(fullPath));
                } else {
                    s_copy(fullPath, folder, sizeof(fullPath));
                    int fl = s_len(fullPath);
                    if (fl > 0 && fullPath[fl - 1] != '/') s_cat(fullPath, "/", sizeof(fullPath));
                    s_cat(fullPath, p, sizeof(fullPath));
                }

                int dup = 0;
                for (int k = 0; k < g_romCount; k++) {
                    if (s_eq(g_roms[k].path, fullPath)) { dup = 1; break; }
                }

                if (!dup) {
                    RomEntry* r = &g_roms[g_romCount++];
                    s_copy(r->fileName, fileName, sizeof(r->fileName));
                    s_copy(r->path, fullPath, sizeof(r->path));
                    s_copy(r->folder, folder, sizeof(r->folder));
                    r->isGbc = isGbc;
                    r->size = kryon_fsGetFileSize(fullPath);

                    s_copy(r->title, fileName, sizeof(r->title));
                    int dotIdx = -1;
                    for (int i = 0; r->title[i]; i++) {
                        if (r->title[i] == '.') dotIdx = i;
                    }
                    if (dotIdx > 0) r->title[dotIdx] = '\0';
                }
            }
        }

        if (saved == '\0') break;
        p = nl + 1;
        while (*p == '\n' || *p == '\r') p++;
    }
}

static void refresh_roms(void) {
    g_romCount = 0;
    if (!kryon_fsIsSDMounted()) {
        kryon_fsMountSD();
    }
    g_sdMounted = kryon_fsIsSDMounted() ? 1 : 0;

    if (g_sdMounted) {
        scan_folder("/sd/roms/gb");
        scan_folder("/sd/roms");
    }
    scan_folder("/local/roms");
    scan_folder("/local/apps/com.kryonos.emulator.aot/roms");
    scan_folder("/local/apps/com.kryonos.emulator/roms");

    if (g_selectedRomIdx >= g_romCount) g_selectedRomIdx = 0;
    g_browserScroll = 0;
}

// ==========================================
// UI Rendering
// ==========================================
static void draw_browser(void) {
    kryon_setTextSize(1);
    kryon_fillScreen(0x0821);

    // Top Header Bar (26px)
    kryon_fillRect(0, 0, SCREEN_W, 26, 0x10A2);
    kryon_drawFastHLine(0, 26, SCREEN_W, 0x2965);

    kryon_setTextColor(0x07FF, 0x10A2);
    kryon_drawString("KryonEMU", 8, 5, 2);

    // Core + AOT Badge
    kryon_fillRect(92, 5, 52, 16, 0x03E0);
    kryon_setTextColor(0xFFFF, 0x03E0);
    kryon_drawString("GB/AOT", 97, 9, 1);

    // SD Status Badge
    uint16_t sdCol = g_sdMounted ? 0x05E0 : 0x4208;
    kryon_fillRect(150, 5, 48, 16, sdCol);
    kryon_setTextColor(0xFFFF, sdCol);
    kryon_drawString(g_sdMounted ? "SD: OK" : "SD: N/A", 155, 9, 1);

    if (g_romCount > 0) {
        char cntBuf[20] = {0};
        s_cat_int(cntBuf, g_romCount, sizeof(cntBuf));
        s_cat(cntBuf, " ROMs", sizeof(cntBuf));
        kryon_setTextColor(0x94B2, 0x10A2);
        kryon_drawString(cntBuf, 206, 9, 1);
    }

    // [ ? ] Button
    kryon_fillRect(254, 3, 26, 20, 0x03E0);
    kryon_drawRect(254, 3, 26, 20, 0x07E0);
    kryon_setTextColor(0xFFFF, 0x03E0);
    kryon_drawString("?", 263, 5, 2);

    // [ X ] Button
    kryon_fillRect(288, 3, 26, 20, 0xC800);
    kryon_drawRect(288, 3, 26, 20, 0xF800);
    kryon_setTextColor(0xFFFF, 0xC800);
    kryon_drawString("X", 297, 5, 2);

    if (g_romCount == 0) {
        int32_t boxW = 280, boxH = 150;
        int32_t boxX = (SCREEN_W - boxW) / 2;
        int32_t boxY = 40;

        kryon_fillRect(boxX, boxY, boxW, boxH, 0x1082);
        kryon_drawRect(boxX, boxY, boxW, boxH, 0x07FF);

        kryon_fillRect(boxX + 2, boxY + 2, boxW - 4, 22, 0x2124);
        kryon_setTextColor(0xFD20, 0x2124);
        kryon_drawString("NO GAME BOY ROMS FOUND", boxX + 44, boxY + 5, 2);

        kryon_setTextColor(0xFFFF, 0x1082);
        kryon_drawString("Place .gb or .gbc ROM files on SD Card:", boxX + 16, boxY + 36, 1);
        kryon_setTextColor(0x07FF, 0x1082);
        kryon_drawString("/sd/roms/gb/  or  /sd/roms/", boxX + 16, boxY + 52, 1);

        kryon_setTextColor(0xAD55, 0x1082);
        kryon_drawString(g_sdMounted ? "SD Card is mounted and active." : "SD Card is not detected.", boxX + 16, boxY + 74, 1);
        kryon_drawString("Or store locally in: /local/roms/", boxX + 16, boxY + 90, 1);

        kryon_fillRect(boxX + 24, boxY + 112, 100, 26, 0x03E0);
        kryon_setTextColor(0xFFFF, 0x03E0);
        kryon_drawString("REFRESH", boxX + 46, boxY + 117, 2);

        kryon_fillRect(boxX + 156, boxY + 112, 100, 26, 0x8800);
        kryon_setTextColor(0xFFFF, 0x8800);
        kryon_drawString("EXIT APP", boxX + 178, boxY + 117, 2);
    } else {
        int32_t startY = 30, cardH = 42, cardGap = 4;
        for (int32_t i = 0; i < MAX_VISIBLE_ROMS; i++) {
            int32_t idx = g_browserScroll + i;
            if (idx >= g_romCount) break;

            RomEntry* r = &g_roms[idx];
            int32_t isSel = (idx == g_selectedRomIdx);
            int32_t y = startY + (i * (cardH + cardGap));

            uint16_t bgCol = isSel ? 0x0A55 : 0x10A2;
            uint16_t borderCol = isSel ? 0x07FF : 0x2124;

            kryon_fillRect(6, y, SCREEN_W - 12, cardH, bgCol);
            kryon_drawRect(6, y, SCREEN_W - 12, cardH, borderCol);
            if (isSel) kryon_fillRect(6, y, 4, cardH, 0x07FF);

            uint16_t tagBg = r->isGbc ? 0x981F : 0xD3C0;
            kryon_fillRect(16, y + 11, 30, 20, tagBg);
            kryon_setTextColor(0xFFFF, tagBg);
            kryon_drawString(r->isGbc ? "GBC" : "GB", 20, y + 15, 1);

            char titleText[32];
            s_copy(titleText, r->title, sizeof(titleText));
            if (s_len(titleText) > 27) {
                titleText[25] = '.'; titleText[26] = '.'; titleText[27] = '\0';
            }
            kryon_setTextColor(isSel ? 0xFFFF : 0xCE79, bgCol);
            kryon_drawString(titleText, 54, y + 4, 2);

            char subText[48] = {0};
            int32_t szKb = (r->size + 512) / 1024;
            if (szKb > 0) {
                s_cat_int(subText, szKb, sizeof(subText));
                s_cat(subText, " KB", sizeof(subText));
            }
            s_cat(subText, " | ", sizeof(subText));
            s_cat(subText, r->folder, sizeof(subText));
            if (s_len(subText) > 40) {
                subText[38] = '.'; subText[39] = '.'; subText[40] = '\0';
            }
            kryon_setTextColor(isSel ? 0x9DF8 : 0x7BEF, bgCol);
            kryon_drawString(subText, 54, y + 25, 1);
        }
    }

    // Footer Bar
    kryon_fillRect(0, SCREEN_H - 24, SCREEN_W, 24, 0x10A2);
    kryon_drawFastHLine(0, SCREEN_H - 24, SCREEN_W, 0x2965);
    if (g_romCount > 0) {
        char pageText[16] = {0};
        s_cat_int(pageText, g_selectedRomIdx + 1, sizeof(pageText));
        s_cat(pageText, "/", sizeof(pageText));
        s_cat_int(pageText, g_romCount, sizeof(pageText));
        kryon_setTextColor(0x07FF, 0x10A2);
        kryon_drawString(pageText, SCREEN_W - 48, SCREEN_H - 17, 1);
        kryon_setTextColor(0xAD55, 0x10A2);
        kryon_drawString("[?] Controls   [ENTER] Play   [X] Exit", 8, SCREEN_H - 17, 1);
    } else {
        kryon_setTextColor(0xAD55, 0x10A2);
        kryon_drawString("[Trackball/Touch] Tap Refresh or Exit to OS", 8, SCREEN_H - 17, 1);
    }
}

static void draw_in_game_menu(void) {
    kryon_setTextSize(1);
    int32_t menuW = 260, menuH = 208;
    int32_t menuX = (SCREEN_W - menuW) / 2;
    int32_t menuY = (SCREEN_H - menuH) / 2;

    kryon_fillRect(menuX + 3, menuY + 3, menuW, menuH, 0x0000);
    kryon_fillRect(menuX, menuY, menuW, menuH, 0x10A2);
    kryon_drawRect(menuX, menuY, menuW, menuH, 0x07FF);

    kryon_fillRect(menuX + 2, menuY + 2, menuW - 4, 22, 0x03E0);
    kryon_setTextColor(0xFFFF, 0x03E0);
    kryon_drawString("KRYONEMU QUICK MENU", menuX + 36, menuY + 5, 2);

    char line[48];
    int32_t optY = menuY + 28;
    for (int32_t i = 0; i < MENU_ITEMS; i++) {
        line[0] = '\0';
        switch (i) {
            case 0: s_copy(line, "Resume Game", sizeof(line)); break;
            case 1: s_copy(line, "Save State (Slot ", sizeof(line)); s_cat_int(line, g_currentSlot, sizeof(line)); s_cat(line, ")", sizeof(line)); break;
            case 2: s_copy(line, "Load State (Slot ", sizeof(line)); s_cat_int(line, g_currentSlot, sizeof(line)); s_cat(line, ")", sizeof(line)); break;
            case 3: s_copy(line, "Change Slot: [ ", sizeof(line)); s_cat_int(line, g_currentSlot, sizeof(line)); s_cat(line, " ]", sizeof(line)); break;
            case 4:
                s_copy(line, "Volume: ", sizeof(line));
                if (g_currentVolume > 0) { s_cat_int(line, g_currentVolume, sizeof(line)); s_cat(line, "%", sizeof(line)); }
                else s_cat(line, "MUTE", sizeof(line));
                break;
            case 5: s_copy(line, g_fastForward ? "Fast-Forward: ON (2.0x)" : "Fast-Forward: OFF", sizeof(line)); break;
            case 6: s_copy(line, "Controls Guide", sizeof(line)); break;
            case 7: s_copy(line, "Reset Console", sizeof(line)); break;
            case 8: s_copy(line, "Exit to ROM Browser", sizeof(line)); break;
            case 9: s_copy(line, "Exit to KryonOS", sizeof(line)); break;
        }

        if (i == g_inGameMenuIdx) {
            kryon_fillRect(menuX + 6, optY, menuW - 12, 16, 0x07FF);
            kryon_setTextColor(0x0000, 0x07FF);
        } else {
            kryon_setTextColor(0xFFFF, 0x10A2);
        }
        kryon_drawString(line, menuX + 14, optY + 1, 2);
        optY += 17;
    }
}

static void draw_help_guide(void) {
    kryon_setTextSize(1);
    kryon_fillScreen(0x0821);

    kryon_fillRect(0, 0, SCREEN_W, 26, 0x10A2);
    kryon_drawFastHLine(0, 26, SCREEN_W, 0x2965);
    kryon_setTextColor(0x07FF, 0x10A2);
    kryon_drawString("KRYONEMU CONTROLS GUIDE", 8, 5, 2);

    kryon_fillRect(288, 3, 26, 20, 0xC800);
    kryon_drawRect(288, 3, 26, 20, 0xF800);
    kryon_setTextColor(0xFFFF, 0xC800);
    kryon_drawString("X", 297, 5, 2);

    kryon_fillRect(6, 29, SCREEN_W - 12, 185, 0x1082);
    kryon_drawRect(6, 29, SCREEN_W - 12, 185, 0x07FF);

    kryon_fillRect(10, 32, SCREEN_W - 20, 15, 0x2124);
    kryon_setTextColor(0x07FF, 0x2124);
    kryon_drawString("1. PHYSICAL KEYBOARD (T-DECK / CARDPUTER)", 14, 35, 1);

    kryon_setTextColor(0xFFFF, 0x1082);
    kryon_drawString("D-Pad:  W / A / S / D  or  Arrow Keys", 16, 50, 1);
    kryon_drawString("A Button: K, X, L, I, O    B Button: J, Z, H, U, B", 16, 64, 1);
    kryon_drawString("START: Enter, Return, N    SELECT: Space, Tab, C, V", 16, 78, 1);
    kryon_drawString("Menu: Esc, M, Q            Turbo: F (2.0x)", 16, 92, 1);

    kryon_fillRect(10, 107, SCREEN_W - 20, 15, 0x2124);
    kryon_setTextColor(0xFFE0, 0x2124);
    kryon_drawString("2. LILYGO 5-WAY TRACKBALL", 14, 110, 1);

    kryon_setTextColor(0xFFFF, 0x1082);
    kryon_drawString("D-Pad Movement: Roll Up, Down, Left, Right", 16, 125, 1);
    kryon_drawString("Button A (0ms): Click / Hold trackball center down", 16, 139, 1);

    kryon_fillRect(10, 154, SCREEN_W - 20, 15, 0x2124);
    kryon_setTextColor(0x07E0, 0x2124);
    kryon_drawString("3. ON-SCREEN TOUCHSCREEN ZONES", 14, 157, 1);

    kryon_setTextColor(0xFFFF, 0x1082);
    kryon_drawString("Left Third: D-Pad          Right Third: Top=A, Bottom=B", 16, 172, 1);
    kryon_drawString("Center-Bottom: Sel/Start   Top-Center Bar: Quick Menu", 16, 186, 1);

    kryon_fillRect(0, 218, SCREEN_W, 22, 0x10A2);
    kryon_drawFastHLine(0, 218, SCREEN_W, 0x2965);
    kryon_setTextColor(0x07FF, 0x10A2);
    kryon_drawString("[ Tap anywhere or press any key to close ]", 34, 224, 1);
}

static void clear_inputs(void) {
    g_touchMask = 0;
    g_kbMask = 0;
    g_tbHeldMask = 0;
    g_lastSentMask = 0;
    for (int i = 0; i < 8; i++) g_btnHoldUntil[i] = 0;
    kryon_emuSetInputMask(0);
}

static void resume_playing_clean(void) {
    clear_inputs();
    kryon_fillScreen(0x0000);
    kryon_emuResume();
    g_appState = STATE_PLAYING;
}

static void launch_selected_rom(void) {
    if (g_romCount <= 0 || g_selectedRomIdx >= g_romCount) return;
    RomEntry* rom = &g_roms[g_selectedRomIdx];

    kryon_setTextSize(1);
    kryon_fillScreen(0x0000);
    kryon_fillRect(35, 75, 250, 90, 0x10A2);
    kryon_drawRect(35, 75, 250, 90, 0x07FF);
    kryon_setTextColor(0xFFFF, 0x10A2);
    kryon_drawString("STARTING GAME BOY...", 50, 92, 2);
    kryon_setTextColor(0x07FF, 0x10A2);

    char dispName[34];
    s_copy(dispName, rom->fileName, sizeof(dispName));
    if (s_len(dispName) > 32) {
        dispName[30] = '.'; dispName[31] = '.'; dispName[32] = '\0';
    }
    kryon_drawString(dispName, 45, 122, 1);
    kryon_delay(40);

    if (!kryon_emuLoad("gb", rom->path)) {
        kryon_fillRect(35, 75, 250, 90, 0x6000);
        kryon_drawRect(35, 75, 250, 90, 0xF800);
        kryon_setTextColor(0xFFFF, 0x6000);
        kryon_drawString("Failed to load ROM file!", 55, 95, 2);
        kryon_setTextColor(0xFFE0, 0x6000);
        kryon_drawString("Check header or SD card format.", 50, 125, 1);
        kryon_delay(1800);
        draw_browser();
        return;
    }

    kryon_fillScreen(0x0000);
    kryon_emuSetViewport(0, 0, SCREEN_W, SCREEN_H, EMU_SCALE_ASPECT);
    kryon_emuSetVolume(g_currentVolume);
    clear_inputs();
    kryon_emuStart();
    g_appState = STATE_PLAYING;
}

static void execute_menu_option(void) {
    char slotStr[8] = {0};
    s_cat_int(slotStr, g_currentSlot, sizeof(slotStr));

    switch (g_inGameMenuIdx) {
        case 0: resume_playing_clean(); break;
        case 1: kryon_emuSaveState(slotStr); resume_playing_clean(); break;
        case 2: kryon_emuLoadState(slotStr); resume_playing_clean(); break;
        case 3: g_currentSlot = (g_currentSlot + 1) % 10; draw_in_game_menu(); break;
        case 4:
            g_volumeIdx = (g_volumeIdx + 1) % 6;
            g_currentVolume = g_volumeLevels[g_volumeIdx];
            kryon_emuSetVolume(g_currentVolume);
            draw_in_game_menu();
            break;
        case 5:
            g_fastForward = !g_fastForward;
            kryon_emuSetSpeed(g_fastForward ? 2.0f : 1.0f);
            draw_in_game_menu();
            break;
        case 6:
            g_helpFromState = STATE_MENU;
            g_appState = STATE_HELP;
            draw_help_guide();
            break;
        case 7:
            kryon_emuReset(0);
            resume_playing_clean();
            break;
        case 8:
            kryon_emuUnload();
            g_appState = STATE_BROWSER;
            draw_browser();
            break;
        case 9:
            kryon_emuUnload();
            g_running = 0;
            break;
    }
}

static void pulse_button(int32_t bitIdx, int32_t frames) {
    int32_t opp = -1;
    if (bitIdx == 2) opp = 3;
    else if (bitIdx == 3) opp = 2;
    else if (bitIdx == 0) opp = 1;
    else if (bitIdx == 1) opp = 0;
    if (opp >= 0) {
        g_btnHoldUntil[opp] = 0;
        g_kbMask &= ~(1 << opp);
    }
    g_btnHoldUntil[bitIdx] = kryon_millis() + (uint32_t)(frames * 17);
    g_kbMask |= (1 << bitIdx);
}

static void update_button_holds(void) {
    uint32_t now = kryon_millis();
    for (int i = 0; i < 8; i++) {
        if (g_btnHoldUntil[i] != 0 && now >= g_btnHoldUntil[i]) {
            g_kbMask &= ~(1 << i);
            g_btnHoldUntil[i] = 0;
        }
    }
}

static void handle_playing_touch(int32_t tx, int32_t ty, int32_t pressed) {
    if (!pressed) { g_touchMask = 0; return; }

    if (tx >= 280 && ty <= 26) {
        kryon_emuUnload();
        g_running = 0;
        return;
    }
    if (tx >= 110 && tx < 210 && ty <= 26) {
        g_touchMask = 0;
        kryon_emuPause();
        g_appState = STATE_MENU;
        g_inGameMenuIdx = 0;
        draw_in_game_menu();
        return;
    }

    int32_t mask = 0;
    if (tx < 110) {
        if (ty < 85) mask |= EMU_BTN_UP;
        else if (ty > 155) mask |= EMU_BTN_DOWN;
        else if (tx < 55) mask |= EMU_BTN_LEFT;
        else mask |= EMU_BTN_RIGHT;
    } else if (tx > 210) {
        if (ty >= 28 && ty < 135) mask |= EMU_BTN_A;
        else if (ty >= 135) mask |= EMU_BTN_B;
    } else if (ty > 175) {
        if (tx < 160) mask |= EMU_BTN_SELECT;
        else mask |= EMU_BTN_START;
    } else {
        mask |= EMU_BTN_START;
    }
    g_touchMask = mask;
}

int main(void) {
    refresh_roms();
    draw_browser();

    while (g_running && !kryon_shouldExit()) {
        // 1. Hardware Keyboard
        for (int kPoll = 0; kPoll < 4; kPoll++) {
            if (!kryon_kbHasKey()) break;
            int32_t k = kryon_kbGetKey();
            if (k < 0) break;

            int isUp    = (k == 1 || k == 19 || k == 'w' || k == 'W' || k == '1');
            int isDown  = (k == 2 || k == 20 || k == 's' || k == 'S' || k == '4');
            int isLeft  = (k == 3 || k == 'a' || k == 'A' || k == '*');
            int isRight = (k == 4 || k == 'd' || k == 'D' || k == '5');
            int isEnter = (k == 13 || k == 10 || k == '\n' || k == '\r');
            int isSpace = (k == 32 || k == ' ');
            int isBack  = (k == 27 || k == 8 || k == 127 || k == 'q' || k == 'Q' || k == '#');

            if (g_appState == STATE_HELP) {
                if (g_helpFromState == STATE_PLAYING) resume_playing_clean();
                else if (g_helpFromState == STATE_MENU) { g_appState = STATE_MENU; draw_in_game_menu(); }
                else { g_appState = STATE_BROWSER; draw_browser(); }
                break;
            } else if (g_appState == STATE_BROWSER) {
                if (k == '?' || k == 'h' || k == 'H') {
                    g_helpFromState = STATE_BROWSER;
                    g_appState = STATE_HELP;
                    draw_help_guide();
                    break;
                } else if (isUp && g_selectedRomIdx > 0) {
                    g_selectedRomIdx--;
                    if (g_selectedRomIdx < g_browserScroll) g_browserScroll = g_selectedRomIdx;
                    draw_browser();
                } else if (isDown && g_selectedRomIdx < g_romCount - 1) {
                    g_selectedRomIdx++;
                    if (g_selectedRomIdx >= g_browserScroll + MAX_VISIBLE_ROMS)
                        g_browserScroll = g_selectedRomIdx - MAX_VISIBLE_ROMS + 1;
                    draw_browser();
                } else if (isEnter || isSpace || k == 'k' || k == 'K') {
                    launch_selected_rom();
                } else if (k == 'r' || k == 'R') {
                    refresh_roms();
                    draw_browser();
                } else if (isBack) {
                    g_running = 0;
                    break;
                }
            } else if (g_appState == STATE_PLAYING) {
                if (k == 27 || k == 'm' || k == 'M' || k == 'q' || k == 'Q') {
                    kryon_emuPause();
                    g_appState = STATE_MENU;
                    g_inGameMenuIdx = 0;
                    draw_in_game_menu();
                    break;
                } else if (k == 'f' || k == 'F') {
                    g_fastForward = !g_fastForward;
                    kryon_emuSetSpeed(g_fastForward ? 2.0f : 1.0f);
                } else {
                    if (isUp) pulse_button(0, 10);
                    else if (isDown) pulse_button(1, 10);
                    else if (isLeft) pulse_button(2, 10);
                    else if (isRight) pulse_button(3, 10);
                    else if (k == 'k' || k == 'K' || k == 'x' || k == 'X' || k == 'l' || k == 'L' || k == 'i' || k == 'I' || k == 'o' || k == 'O') pulse_button(4, 10);
                    else if (k == 'j' || k == 'J' || k == 'z' || k == 'Z' || k == 'h' || k == 'H' || k == 'u' || k == 'U' || k == 'b' || k == 'B') pulse_button(5, 10);
                    else if (isEnter || k == 'n' || k == 'N') pulse_button(7, 10);
                    else if (isSpace || k == '\t' || k == 'c' || k == 'C' || k == 'v' || k == 'V') pulse_button(6, 10);
                }
            } else if (g_appState == STATE_MENU) {
                if (isUp) { g_inGameMenuIdx = (g_inGameMenuIdx - 1 + MENU_ITEMS) % MENU_ITEMS; draw_in_game_menu(); }
                else if (isDown) { g_inGameMenuIdx = (g_inGameMenuIdx + 1) % MENU_ITEMS; draw_in_game_menu(); }
                else if (isEnter || isSpace || k == 'k' || k == 'K') { execute_menu_option(); }
                else if (isBack || k == 'm' || k == 'M') { resume_playing_clean(); break; }
            }
        }

        // 2. Trackball
        int32_t tbDx = 0, tbDy = 0;
        kryon_trackballGetDelta(&tbDx, &tbDy);
        int32_t tbMoved = (tbDx != 0 || tbDy != 0);
        int32_t tbClick = kryon_trackballIsClicked();
        int32_t tbHeld  = kryon_trackballIsPressed();

        if (g_appState == STATE_PLAYING) {
            if (tbMoved) {
                if (tbDy < 0) pulse_button(0, 6);
                else if (tbDy > 0) pulse_button(1, 6);
                if (tbDx < 0) pulse_button(2, 6);
                else if (tbDx > 0) pulse_button(3, 6);
            }
            g_tbHeldMask = tbHeld ? EMU_BTN_A : 0;
        } else if (g_appState == STATE_BROWSER) {
            if (tbMoved) {
                if (tbDy < 0 && g_selectedRomIdx > 0) {
                    g_selectedRomIdx--;
                    if (g_selectedRomIdx < g_browserScroll) g_browserScroll = g_selectedRomIdx;
                    draw_browser();
                } else if (tbDy > 0 && g_selectedRomIdx < g_romCount - 1) {
                    g_selectedRomIdx++;
                    if (g_selectedRomIdx >= g_browserScroll + MAX_VISIBLE_ROMS)
                        g_browserScroll = g_selectedRomIdx - MAX_VISIBLE_ROMS + 1;
                    draw_browser();
                }
            }
            if (tbClick && g_romCount > 0) launch_selected_rom();
        } else if (g_appState == STATE_MENU) {
            if (tbMoved) {
                if (tbDy < 0) { g_inGameMenuIdx = (g_inGameMenuIdx - 1 + MENU_ITEMS) % MENU_ITEMS; draw_in_game_menu(); }
                else if (tbDy > 0) { g_inGameMenuIdx = (g_inGameMenuIdx + 1) % MENU_ITEMS; draw_in_game_menu(); }
            }
            if (tbClick) execute_menu_option();
        } else if (g_appState == STATE_HELP && tbClick) {
            if (g_helpFromState == STATE_PLAYING) resume_playing_clean();
            else if (g_helpFromState == STATE_MENU) { g_appState = STATE_MENU; draw_in_game_menu(); }
            else { g_appState = STATE_BROWSER; draw_browser(); }
        }

        // 3. Touch Input
        int32_t tx = 0, ty = 0;
        int32_t touched = kryon_getTouch(&tx, &ty);
        if (g_appState == STATE_PLAYING) {
            handle_playing_touch(tx, ty, touched);
        } else {
            if (touched && !g_wasTouched) {
                g_lastTouchX = tx;
                g_lastTouchY = ty;
            } else if (!touched && g_wasTouched) {
                int32_t lx = g_lastTouchX, ly = g_lastTouchY;
                if (g_appState == STATE_HELP) {
                    if (g_helpFromState == STATE_PLAYING) resume_playing_clean();
                    else if (g_helpFromState == STATE_MENU) { g_appState = STATE_MENU; draw_in_game_menu(); }
                    else { g_appState = STATE_BROWSER; draw_browser(); }
                } else if (g_appState == STATE_BROWSER) {
                    if (lx >= 284 && ly <= 28) { g_running = 0; }
                    else if (lx >= 250 && lx < 284 && ly <= 28) {
                        g_helpFromState = STATE_BROWSER; g_appState = STATE_HELP; draw_help_guide();
                    } else if (g_romCount == 0) {
                        if (ly >= 145 && ly <= 185) {
                            if (lx >= 35 && lx <= 155) { refresh_roms(); draw_browser(); }
                            else if (lx >= 165 && lx <= 285) { g_running = 0; }
                        }
                    } else if (ly >= 30 && ly <= 210) {
                        int32_t cardIdx = (ly - 30) / 46;
                        int32_t targetIdx = g_browserScroll + cardIdx;
                        if (targetIdx >= 0 && targetIdx < g_romCount) {
                            if (targetIdx == g_selectedRomIdx) launch_selected_rom();
                            else { g_selectedRomIdx = targetIdx; draw_browser(); }
                        }
                    }
                } else if (g_appState == STATE_MENU) {
                    int32_t menuX = (SCREEN_W - 260) / 2;
                    int32_t menuY = (SCREEN_H - 208) / 2;
                    if (lx >= menuX && lx <= menuX + 260 && ly >= menuY + 28 && ly <= menuY + 28 + MENU_ITEMS * 17) {
                        int32_t optIdx = (ly - (menuY + 28)) / 17;
                        if (optIdx >= 0 && optIdx < MENU_ITEMS) {
                            g_inGameMenuIdx = optIdx;
                            execute_menu_option();
                        }
                    } else if (lx < menuX || lx > menuX + 260 || ly < menuY || ly > menuY + 208) {
                        resume_playing_clean();
                    }
                }
            }
        }
        g_wasTouched = touched;

        // 4. Send Combined Input Mask (only on change) & Yield at 60 Hz
        if (g_appState == STATE_PLAYING) {
            update_button_holds();
            int32_t newMask = g_touchMask | g_kbMask | g_tbHeldMask;
            if (newMask != g_lastSentMask) {
                kryon_emuSetInputMask(newMask);
                g_lastSentMask = newMask;
            }
            kryon_delay(16);
        } else {
            kryon_delay(20);
        }
    }

    if (kryon_emuIsRunning()) {
        kryon_emuUnload();
    }
    return 0;
}
