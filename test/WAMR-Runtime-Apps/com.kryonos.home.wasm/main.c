#include "../../../sdk/kryon_wasm.h"

// KryonHome Nova v2 - Ultra-Smooth Customizable Home Launcher (WAMR .wasm)
// CoverFlow / Focus Deck, System + Installed Apps, Live Widgets, Frontend Customize Settings

#define C_BG       0x0821
#define C_PANEL    0x10A2
#define C_CARD     0x18E4
#define C_CARD_HI  0x2146
#define C_BORDER   0x2965
#define C_WHITE    0xFFFF
#define C_MUTED    0x94B2
#define C_CYAN     0x07FF
#define C_BLUE     0x1B3F
#define C_GREEN    0x07E0
#define C_DKGREEN  0x0320
#define C_AMBER    0xFD20
#define C_PURPLE   0xA11F
#define C_RED      0xF800
#define C_DKRED    0x8800

#define MAX_APPS 48
#define ICON_SIZE 32

typedef struct {
    char id[48];
    char name[32];
    char cat[20];
    char ver[12];
    char rt[10];
    uint16_t accent;
    int32_t isSystem;
} AppItem;

// Persisted user customization (home_cfg.txt)
typedef struct {
    uint8_t themeIdx;    // 0=Cyan, 1=Emerald, 2=Amber, 3=Purple, 4=Crimson
    uint8_t layoutMode;  // 0=CoverFlow, 1=FocusDeck
    uint8_t showSysApps; // 1=ON, 0=OFF
    uint8_t showWidgets; // 1=ON, 0=OFF
    uint8_t animSpeed;   // 0=Smooth, 1=Snappy, 2=Instant
} HomeConfig;

static const uint16_t THEME_COLORS[5] = { C_CYAN, C_GREEN, C_AMBER, C_PURPLE, C_RED };
static const char* THEME_NAMES[5] = { "Cyan", "Emerald", "Amber", "Purple", "Crimson" };
static const char* LAYOUT_NAMES[3] = { "CoverFlow", "FocusDeck", "AndroidGrid" };
static const char* SPEED_NAMES[3] = { "Smooth", "Snappy", "Instant" };

static HomeConfig g_cfg = { 0, 0, 1, 1, 0 };

static int32_t SW = 320, SH = 240;
static int32_t g_useSprite = 0;

static char g_jsonBuf[8192];
static AppItem g_apps[MAX_APPS];
static uint16_t g_iconBuf[MAX_APPS][ICON_SIZE * ICON_SIZE];
static uint8_t  g_iconState[MAX_APPS]; // 0=unloaded, 1=loaded, 2=none
static int32_t g_appCount = 0;
static int32_t g_sel = 0;
static int32_t g_gridPage = 0;
static float g_gridAnimX = 0.0f;
static float g_animPos = 0.0f;
static float g_pulse = 0.0f;
static int32_t g_dirty = 1;

static int32_t g_infoOpen = 0;
static int32_t g_infoBtn = 1; // 0=Uninstall, 1=Close
static int32_t g_cfgOpen = 0;
static int32_t g_cfgSel = 0; // 0..4=options, 5=Set Default, 6=Done
static char g_infoSize[24] = "System";
static char g_infoPath[64] = "";

static char g_wClock[20] = "--:--";
static char g_wRam[20]   = "--K";
static char g_wBat[20]   = "--%";

// ============================================================================
// Minimal stdlib helpers
// ============================================================================
static int s_len(const char* s) { int n = 0; while (s && s[n]) n++; return n; }
static void s_copy(char* d, const char* s, int m) {
    int i = 0;
    while (s && s[i] && i < m - 1) { d[i] = s[i]; i++; }
    d[i] = '\0';
}
static void s_cat(char* d, const char* s, int m) {
    int i = s_len(d), j = 0;
    while (s && s[j] && i < m - 1) d[i++] = s[j++];
    d[i] = '\0';
}
static void u32_to_str(uint32_t v, char* out) {
    if (v == 0) { out[0] = '0'; out[1] = '\0'; return; }
    char tmp[12]; int n = 0;
    while (v > 0 && n < 11) { tmp[n++] = (char)('0' + (v % 10)); v /= 10; }
    int p = 0;
    while (n > 0) out[p++] = tmp[--n];
    out[p] = '\0';
}
static int hit(int32_t tx, int32_t ty, int32_t x, int32_t y, int32_t w, int32_t h) {
    return (tx >= x && tx <= x + w && ty >= y && ty <= y + h);
}
static float f_abs(float x) { return x < 0.0f ? -x : x; }

static int json_get_str(const char* json, int start, int end, const char* key, char* out, int outMax) {
    int kl = s_len(key);
    for (int i = start; i < end - kl - 3; i++) {
        if (json[i] == '"' && json[i + kl + 1] == '"') {
            int match = 1;
            for (int k = 0; k < kl; k++) {
                if (json[i + 1 + k] != key[k]) { match = 0; break; }
            }
            if (!match) continue;
            int p = i + kl + 2;
            while (p < end && (json[p] == ' ' || json[p] == ':')) p++;
            if (p < end && json[p] == '"') {
                p++;
                int oi = 0;
                while (p < end && json[p] != '"' && oi < outMax - 1) out[oi++] = json[p++];
                out[oi] = '\0';
                return 1;
            }
        }
    }
    out[0] = '\0';
    return 0;
}

static uint32_t json_get_u32(const char* json, int start, int end, const char* key) {
    int kl = s_len(key);
    for (int i = start; i < end - kl - 3; i++) {
        if (json[i] == '"' && json[i + kl + 1] == '"') {
            int match = 1;
            for (int k = 0; k < kl; k++) {
                if (json[i + 1 + k] != key[k]) { match = 0; break; }
            }
            if (!match) continue;
            int p = i + kl + 2;
            while (p < end && (json[p] == ' ' || json[p] == ':')) p++;
            uint32_t v = 0;
            while (p < end && json[p] >= '0' && json[p] <= '9') {
                v = v * 10u + (uint32_t)(json[p] - '0');
                p++;
            }
            return v;
        }
    }
    return 0;
}

// ============================================================================
// Frontend Config Persistence (home_cfg.txt)
// ============================================================================
static void loadConfig(void) {
    char buf[32];
    buf[0] = '\0';
    if (kryon_fsExists("home_cfg.txt") && kryon_fsReadText("home_cfg.txt", buf, sizeof(buf)) >= 5) {
        if (buf[0] >= '0' && buf[0] <= '4') g_cfg.themeIdx    = (uint8_t)(buf[0] - '0');
        if (buf[1] >= '0' && buf[1] <= '2') g_cfg.layoutMode  = (uint8_t)(buf[1] - '0');
        if (buf[2] >= '0' && buf[2] <= '1') g_cfg.showSysApps = (uint8_t)(buf[2] - '0');
        if (buf[3] >= '0' && buf[3] <= '1') g_cfg.showWidgets = (uint8_t)(buf[3] - '0');
        if (buf[4] >= '0' && buf[4] <= '2') g_cfg.animSpeed   = (uint8_t)(buf[4] - '0');
    }
}

static void saveConfig(void) {
    char buf[8];
    buf[0] = (char)('0' + g_cfg.themeIdx);
    buf[1] = (char)('0' + g_cfg.layoutMode);
    buf[2] = (char)('0' + g_cfg.showSysApps);
    buf[3] = (char)('0' + g_cfg.showWidgets);
    buf[4] = (char)('0' + g_cfg.animSpeed);
    buf[5] = '\0';
    kryon_fsWriteText("home_cfg.txt", buf);
}

static uint16_t pickAccent(const char* rt, int idx) {
    if (rt[0] == 'n') return THEME_COLORS[g_cfg.themeIdx];
    if (rt[0] == 'a') return C_AMBER;
    if (rt[0] == 'w') return (idx & 1) ? C_CYAN : C_GREEN;
    return (idx & 1) ? C_PURPLE : C_BLUE;
}

static void refreshApps(void) {
    g_appCount = 0;
    for (int k = 0; k < MAX_APPS; k++) g_iconState[k] = 0;
    g_jsonBuf[0] = '\0';
    int32_t n = kryon_sysAppsList(g_jsonBuf, sizeof(g_jsonBuf));
    if (n <= 0) return;

    int i = 0;
    while (g_jsonBuf[i] && g_appCount < MAX_APPS) {
        if (g_jsonBuf[i] == '{') {
            int end = i + 1;
            while (g_jsonBuf[end] && g_jsonBuf[end] != '}') end++;
            if (g_jsonBuf[end] == '}') {
                AppItem a;
                json_get_str(g_jsonBuf, i, end, "id", a.id, sizeof(a.id));
                json_get_str(g_jsonBuf, i, end, "name", a.name, sizeof(a.name));
                json_get_str(g_jsonBuf, i, end, "category", a.cat, sizeof(a.cat));
                json_get_str(g_jsonBuf, i, end, "version", a.ver, sizeof(a.ver));
                json_get_str(g_jsonBuf, i, end, "runtime", a.rt, sizeof(a.rt));
                if (!a.cat[0]) s_copy(a.cat, "Utility", sizeof(a.cat));
                a.isSystem = (a.rt[0] == 'n');
                a.accent = pickAccent(a.rt, g_appCount);

                if (a.id[0] && (g_cfg.showSysApps || !a.isSystem)) {
                    g_apps[g_appCount++] = a;
                }
                i = end + 1;
                continue;
            }
        }
        i++;
    }
    if (g_sel >= g_appCount) g_sel = g_appCount > 0 ? g_appCount - 1 : 0;
    g_animPos = (float)g_sel;
}

static void refreshWidgets(void) {
    if (!g_cfg.showWidgets) return;
    char buf[256];
    if (kryon_sysWidgetsGetData("sys.clock", buf, sizeof(buf)) > 0) {
        json_get_str(buf, 0, s_len(buf), "text", g_wClock, sizeof(g_wClock));
    }
    if (kryon_sysWidgetsGetData("sys.ram", buf, sizeof(buf)) > 0) {
        json_get_str(buf, 0, s_len(buf), "text", g_wRam, sizeof(g_wRam));
    }
    if (kryon_sysWidgetsGetData("sys.battery", buf, sizeof(buf)) > 0) {
        json_get_str(buf, 0, s_len(buf), "text", g_wBat, sizeof(g_wBat));
    }
}

static void openAppInfo(int idx) {
    if (idx < 0 || idx >= g_appCount) return;
    if (g_apps[idx].isSystem) {
        s_copy(g_infoSize, "Built-in", sizeof(g_infoSize));
        s_copy(g_infoPath, "KryonOS Native Service", sizeof(g_infoPath));
    } else {
        char buf[1024];
        buf[0] = '\0';
        int32_t n = kryon_sysAppsInfo(g_apps[idx].id, buf, sizeof(buf));
        if (n > 0) {
            uint32_t bytes = json_get_u32(buf, 0, n, "size_bytes");
            char num[16];
            u32_to_str((bytes + 1023u) / 1024u, num);
            s_copy(g_infoSize, num, sizeof(g_infoSize));
            s_cat(g_infoSize, " KB", sizeof(g_infoSize));
            json_get_str(buf, 0, n, "path", g_infoPath, sizeof(g_infoPath));
        } else {
            s_copy(g_infoSize, "N/A", sizeof(g_infoSize));
            s_copy(g_infoPath, g_apps[idx].id, sizeof(g_infoPath));
        }
    }
    g_infoOpen = 1;
    g_dirty = 1;
}

// ============================================================================
// Card & UI Renderers
// ============================================================================
static int ensureAppIcon(int idx) {
    if (idx < 0 || idx >= g_appCount) return 0;
    if (g_iconState[idx] == 1) return 1;
    if (g_iconState[idx] == 2) return 0;
    int32_t sz = kryon_sysAppsGetIcon(g_apps[idx].id, g_iconBuf[idx], ICON_SIZE * ICON_SIZE, ICON_SIZE);
    g_iconState[idx] = (sz == ICON_SIZE) ? 1 : 2;
    return (g_iconState[idx] == 1);
}

static int drawAppIconBox(int idx, int32_t x, int32_t y, int32_t size, int circular) {
    if (size <= 0 || !ensureAppIcon(idx)) return 0;
    const uint16_t* pix = g_iconBuf[idx];
    int32_t r2 = size * size;
    for (int32_t dy = 0; dy < size; dy++) {
        int32_t sy = (dy * ICON_SIZE) / size;
        int32_t cy = dy * 2 + 1 - size;
        for (int32_t dx = 0; dx < size; dx++) {
            if (circular) {
                int32_t cx = dx * 2 + 1 - size;
                if (cx * cx + cy * cy > r2) continue;
            } else if ((dx == 0 || dx == size - 1) && (dy == 0 || dy == size - 1)) {
                continue;
            }
            int32_t sx = (dx * ICON_SIZE) / size;
            uint16_t c = pix[sy * ICON_SIZE + sx];
            if (c == 0x0000 && g_apps[idx].isSystem) continue;
            kryon_drawPixel(x + dx, y + dy, c);
        }
    }
    return 1;
}

static void drawCarouselCard(int idx, float offset, uint16_t themeCol) {
    if (idx < 0 || idx >= g_appCount) return;
    AppItem* a = &g_apps[idx];

    float absOff = f_abs(offset);
    if (g_cfg.layoutMode == 1 && absOff > 0.65f) return;
    if (absOff > 1.65f) return;

    float scale = 1.0f - absOff * 0.28f;
    if (scale < 0.62f) scale = 0.62f;

    int32_t baseW = (g_cfg.layoutMode == 1) ? 244 : 176;
    int32_t baseH = (g_cfg.layoutMode == 1) ? 132 : 128;
    int32_t cw = (int32_t)((float)baseW * scale);
    int32_t ch = (int32_t)((float)baseH * scale);
    int32_t cx = (SW / 2) + (int32_t)(offset * 136.0f);
    int32_t cy = 108 + (int32_t)(absOff * 6.0f);
    int32_t x = cx - cw / 2;
    int32_t y = cy - ch / 2;

    int isCenter = (absOff < 0.35f);
    uint16_t bg = isCenter ? C_CARD_HI : C_PANEL;
    uint16_t bd = isCenter ? (a->isSystem ? themeCol : a->accent) : C_BORDER;

    kryon_fillRoundRect(x + 3, y + 4, cw, ch, 10, 0x0000);
    kryon_fillRoundRect(x, y, cw, ch, 10, bg);
    kryon_drawRoundRect(x, y, cw, ch, 10, bd);
    if (isCenter) kryon_drawRoundRect(x + 1, y + 1, cw - 2, ch - 2, 9, bd);

    kryon_fillRoundRect(x + 6, y + 6, cw - 12, isCenter ? 6 : 4, 3, bd);

    int32_t ir = isCenter ? 18 : 13;
    int32_t ix = x + 12 + ir;
    int32_t iy = y + 20 + ir;
    kryon_fillCircle(ix, iy, ir, bd);
    kryon_fillCircle(ix, iy, ir - 2, C_BG);
    int32_t iconDiam = (ir - 2) * 2;
    if (!drawAppIconBox(idx, ix - (ir - 2), iy - (ir - 2), iconDiam, 1)) {
        char mono[2];
        mono[0] = a->name[0] ? a->name[0] : 'A';
        if (mono[0] >= 'a' && mono[0] <= 'z') mono[0] = (char)(mono[0] - 32);
        mono[1] = '\0';
        kryon_setTextColor(bd, C_BG);
        kryon_drawString(mono, ix - 4, iy - 7, 2);
    }

    if (isCenter) {
        uint16_t rCol = a->isSystem ? themeCol : ((a->rt[0] == 'a') ? C_AMBER : (a->rt[0] == 'w' ? C_GREEN : C_BLUE));
        kryon_fillRoundRect(x + cw - 54, y + 22, 44, 18, 5, rCol);
        kryon_setTextColor(C_WHITE, rCol);
        kryon_drawString(a->rt, x + cw - 48, y + 27, 1);

        kryon_setTextColor(C_MUTED, bg);
        kryon_drawString(a->cat, x + 56, y + 26, 1);

        kryon_setTextColor(C_WHITE, bg);
        char title[22];
        s_copy(title, a->name, sizeof(title));
        kryon_drawString(title, x + 12, y + 66, 2);

        kryon_fillRoundRect(x + 12, y + ch - 30, cw - 24, 22, 6, C_DKGREEN);
        kryon_drawRoundRect(x + 12, y + ch - 30, cw - 24, 22, 6, C_GREEN);
        kryon_setTextColor(C_WHITE, C_DKGREEN);
        kryon_drawString("TAP TO LAUNCH", x + (cw / 2) - 42, y + ch - 23, 1);
    } else {
        kryon_setTextColor(C_MUTED, bg);
        char shortTitle[12];
        s_copy(shortTitle, a->name, sizeof(shortTitle));
        kryon_drawString(shortTitle, x + 10, y + ch - 26, 1);
    }
}

static void drawAndroidGridPage(int page, int32_t offsetX, uint16_t themeCol) {
    int start = page * 8;
    for (int slot = 0; slot < 8; slot++) {
        int idx = start + slot;
        if (idx >= g_appCount) break;
        AppItem* a = &g_apps[idx];
        int col = slot & 3;
        int row = slot >> 2;
        int32_t cellX = offsetX + 10 + col * 76;
        int32_t cellY = 38 + row * 68;
        if (cellX + 72 < 0 || cellX > SW) continue;

        int isSel = (idx == g_sel);
        uint16_t bd = a->isSystem ? themeCol : a->accent;
        if (isSel) {
            kryon_fillRoundRect(cellX, cellY, 72, 64, 8, C_CARD_HI);
            kryon_drawRoundRect(cellX, cellY, 72, 64, 8, bd);
        }

        // Android-style squircle icon
        int32_t ix = cellX + 17;
        int32_t iy = cellY + 6;
        kryon_fillRoundRect(ix, iy, 38, 38, 10, bd);
        kryon_fillRoundRect(ix + 2, iy + 2, 34, 34, 8, C_PANEL);
        if (!drawAppIconBox(idx, ix + 3, iy + 3, 32, 0)) {
            char mono[2];
            mono[0] = a->name[0] ? a->name[0] : 'A';
            if (mono[0] >= 'a' && mono[0] <= 'z') mono[0] = (char)(mono[0] - 32);
            mono[1] = '\0';
            kryon_setTextColor(bd, C_PANEL);
            kryon_drawString(mono, ix + 14, iy + 11, 2);
        }

        // App name (trimmed to fit 70px)
        char lbl[11];
        s_copy(lbl, a->name, sizeof(lbl));
        int lw = s_len(lbl) * 6;
        int32_t lx = cellX + (72 - lw) / 2;
        if (lx < cellX + 2) lx = cellX + 2;
        kryon_setTextColor(isSel ? C_WHITE : C_MUTED, isSel ? C_CARD_HI : C_BG);
        kryon_drawString(lbl, lx, cellY + 49, 1);
    }
}

static void renderCustomizeModal(uint16_t themeCol) {
    kryon_fillRoundRect(16, 28, SW - 32, 188, 10, C_PANEL);
    kryon_drawRoundRect(16, 28, SW - 32, 188, 10, themeCol);
    kryon_setTextColor(themeCol, C_PANEL);
    kryon_drawString("Launcher Customize", 28, 36, 2);

    const char* labels[5] = { "Theme:", "Layout:", "Sys Apps:", "Widgets:", "Anim:" };
    const char* vals[5] = {
        THEME_NAMES[g_cfg.themeIdx],
        LAYOUT_NAMES[g_cfg.layoutMode],
        g_cfg.showSysApps ? "ON" : "OFF",
        g_cfg.showWidgets ? "ON" : "OFF",
        SPEED_NAMES[g_cfg.animSpeed]
    };

    for (int i = 0; i < 5; i++) {
        int32_t ry = 60 + i * 24;
        int isFocused = (i == g_cfgSel);
        kryon_fillRoundRect(26, ry, SW - 52, 21, 4, isFocused ? C_CARD_HI : C_CARD);
        if (isFocused) kryon_drawRoundRect(26, ry, SW - 52, 21, 4, themeCol);
        kryon_setTextColor(isFocused ? C_WHITE : C_MUTED, isFocused ? C_CARD_HI : C_CARD);
        kryon_drawString(labels[i], 34, ry + 6, 1);
        kryon_setTextColor(themeCol, isFocused ? C_CARD_HI : C_CARD);
        kryon_drawString(vals[i], 130, ry + 6, 1);
    }

    kryon_fillRoundRect(26,  184, 128, 24, 5, C_BLUE);
    if (g_cfgSel == 5) kryon_drawRoundRect(26, 184, 128, 24, 5, C_WHITE);
    kryon_setTextColor(C_WHITE, C_BLUE);
    kryon_drawString("Set Default", 54, 192, 1);

    kryon_fillRoundRect(166, 184, 128, 24, 5, C_DKGREEN);
    if (g_cfgSel == 6) kryon_drawRoundRect(166, 184, 128, 24, 5, C_WHITE);
    kryon_setTextColor(C_WHITE, C_DKGREEN);
    kryon_drawString("Done", 216, 192, 1);
}

static void renderHome(void) {
    uint16_t themeCol = THEME_COLORS[g_cfg.themeIdx];
    if (g_useSprite) kryon_bindSprite(1);
    kryon_fillScreen(C_BG);

    // 1. Top Status & Widget Bar
    kryon_fillRect(0, 0, SW, 30, C_PANEL);
    kryon_drawFastHLine(0, 30, SW, themeCol);

    uint16_t pCol = (g_pulse < 0.5f) ? themeCol : C_GREEN;
    kryon_fillCircle(12, 15, 4, pCol);

    if (g_cfg.showWidgets) {
        kryon_setTextColor(C_WHITE, C_PANEL);
        kryon_drawString(g_wClock, 22, 8, 2);

        kryon_fillRoundRect(92, 6, 74, 18, 4, C_CARD);
        kryon_setTextColor(themeCol, C_CARD);
        kryon_drawString(g_wRam, 98, 11, 1);

        kryon_fillRoundRect(172, 6, 48, 18, 4, C_CARD);
        kryon_setTextColor(C_GREEN, C_CARD);
        kryon_drawString(g_wBat, 178, 11, 1);
    } else {
        kryon_setTextColor(themeCol, C_PANEL);
        kryon_drawString("KryonHome Nova", 22, 8, 2);
    }

    kryon_fillRoundRect(228, 5, 84, 20, 5, C_BLUE);
    kryon_setTextColor(C_WHITE, C_BLUE);
    kryon_drawString("OS Settings", 236, 11, 1);

    // 2. CoverFlow / FocusDeck / Android Grid
    if (g_appCount == 0) {
        kryon_fillRoundRect(64, 52, 192, 116, 10, C_PANEL);
        kryon_drawRoundRect(64, 52, 192, 116, 10, C_BORDER);
        kryon_setTextColor(C_MUTED, C_PANEL);
        kryon_drawString("No apps found", 104, 102, 2);
    } else if (g_cfg.layoutMode == 2) {
        int totalPages = (g_appCount + 7) / 8;
        if (totalPages < 1) totalPages = 1;
        for (int p = 0; p < totalPages; p++) {
            int32_t ox = (int32_t)(g_gridAnimX + (float)(p * SW));
            if (ox > -SW && ox < SW) {
                drawAndroidGridPage(p, ox, themeCol);
            }
        }
        int dotStartX = (SW - totalPages * 12) / 2;
        for (int di = 0; di < totalPages; di++) {
            kryon_fillCircle(dotStartX + di * 12 + 4, 180, (di == g_gridPage) ? 3 : 2,
                             (di == g_gridPage) ? themeCol : C_BORDER);
        }
    } else {
        int center = (int)(g_animPos + 0.5f);
        if (center < 0) center = 0;
        if (center >= g_appCount) center = g_appCount - 1;

        for (int d = 2; d >= 1; d--) {
            int l = center - d;
            int r = center + d;
            if (l >= 0) drawCarouselCard(l, (float)l - g_animPos, themeCol);
            if (r < g_appCount) drawCarouselCard(r, (float)r - g_animPos, themeCol);
        }
        drawCarouselCard(center, (float)center - g_animPos, themeCol);

        int dots = g_appCount < 10 ? g_appCount : 10;
        int dotStartX = (SW - dots * 10) / 2;
        for (int di = 0; di < dots; di++) {
            int activeDot = (g_sel * dots) / (g_appCount > 0 ? g_appCount : 1);
            kryon_fillCircle(dotStartX + di * 10 + 4, 180, (di == activeDot) ? 3 : 2,
                             (di == activeDot) ? themeCol : C_BORDER);
        }
    }

    // 3. Floating Bottom Dock
    int32_t dy = SH - 42;
    kryon_fillRoundRect(8, dy - 2, SW - 16, 38, 10, C_PANEL);
    kryon_drawRoundRect(8, dy - 2, SW - 16, 38, 10, C_BORDER);

    kryon_fillRoundRect(14,  dy + 2, 38, 30, 6, C_CARD);
    kryon_setTextColor(themeCol, C_CARD);
    kryon_drawString("<", 28, dy + 9, 2);

    kryon_fillRoundRect(58,  dy + 2, 74, 30, 6, C_DKGREEN);
    kryon_drawRoundRect(58,  dy + 2, 74, 30, 6, C_GREEN);
    kryon_setTextColor(C_WHITE, C_DKGREEN);
    kryon_drawString("Launch", 72, dy + 9, 2);

    kryon_fillRoundRect(138, dy + 2, 54, 30, 6, C_CARD);
    kryon_setTextColor(C_WHITE, C_CARD);
    kryon_drawString("Info", 150, dy + 9, 2);

    kryon_fillRoundRect(198, dy + 2, 68, 30, 6, C_BLUE);
    kryon_setTextColor(C_WHITE, C_BLUE);
    kryon_drawString("Custom", 210, dy + 13, 1);

    kryon_fillRoundRect(270, dy + 2, 38, 30, 6, C_CARD);
    kryon_setTextColor(themeCol, C_CARD);
    kryon_drawString(">", 284, dy + 9, 2);

    // 4. Modals
    if (g_cfgOpen) {
        renderCustomizeModal(themeCol);
    } else if (g_infoOpen && g_sel >= 0 && g_sel < g_appCount) {
        AppItem* a = &g_apps[g_sel];
        kryon_fillRoundRect(24, 36, SW - 48, 168, 10, C_PANEL);
        kryon_drawRoundRect(24, 36, SW - 48, 168, 10, themeCol);
        kryon_setTextColor(themeCol, C_PANEL);
        kryon_drawString(a->name, 36, 46, 2);
        if (ensureAppIcon(g_sel)) {
            kryon_fillRoundRect(SW - 72, 42, 36, 36, 6, C_CARD);
            kryon_drawRoundRect(SW - 72, 42, 36, 36, 6, themeCol);
            drawAppIconBox(g_sel, SW - 70, 44, 32, 0);
        }
        kryon_setTextColor(C_MUTED, C_PANEL);
        kryon_drawString(a->id, 36, 70, 1);
        kryon_drawString(g_infoPath, 36, 86, 1);

        char meta[48];
        s_copy(meta, "Ver: ", sizeof(meta)); s_cat(meta, a->ver, sizeof(meta));
        s_cat(meta, "  |  Size: ", sizeof(meta)); s_cat(meta, g_infoSize, sizeof(meta));
        kryon_setTextColor(C_WHITE, C_PANEL);
        kryon_drawString(meta, 36, 106, 1);

        if (!a->isSystem) {
            kryon_fillRoundRect(36, 158, 114, 32, 6, C_DKRED);
            kryon_drawRoundRect(36, 158, 114, 32, 6, (g_infoBtn == 0) ? C_WHITE : C_RED);
            kryon_setTextColor(C_WHITE, C_DKRED);
            kryon_drawString("Uninstall", 56, 166, 2);
        }

        kryon_fillRoundRect(166, 158, 114, 32, 6, C_CARD);
        kryon_drawRoundRect(166, 158, 114, 32, 6, (g_infoBtn == 1) ? themeCol : C_BORDER);
        kryon_setTextColor(C_WHITE, C_CARD);
        kryon_drawString("Close", 202, 166, 2);
    }

    if (g_useSprite) {
        kryon_bindSprite(0);
        kryon_pushSprite(0, 0);
    }
}

int main(void) {
    SW = kryon_screenWidth();
    SH = kryon_screenHeight();
    if (SW <= 0) SW = 320;
    if (SH <= 0) SH = 240;

    g_useSprite = kryon_createSprite(SW, SH);
    loadConfig();
    refreshApps();
    refreshWidgets();
    renderHome();

    int32_t hasTb = kryon_deviceHasTrackball();
    if (hasTb) kryon_trackballReset();
    int32_t tbAccX = 0, tbAccY = 0;

    uint32_t lastWidgetMs = kryon_millis();
    int32_t wasTouched = 0;
    int32_t dragStartX = 0, dragStartY = 0, lastX = 0;
    int32_t dragging = 0;

    while (!kryon_shouldExit()) {
        uint32_t now = kryon_millis();
        if (now - lastWidgetMs > 5000) {
            refreshWidgets();
            lastWidgetMs = now;
            g_dirty = 1;
        }

        int animating = 0;
        if (g_cfg.layoutMode == 2) {
            float targetX = -(float)(g_gridPage * SW);
            float gdiff = targetX - g_gridAnimX;
            if (!dragging && f_abs(gdiff) > 0.5f) {
                if (g_cfg.animSpeed == 2) g_gridAnimX = targetX;
                else g_gridAnimX += gdiff * ((g_cfg.animSpeed == 1) ? 0.45f : 0.28f);
                animating = 1;
                g_dirty = 1;
            } else if (!dragging && g_gridAnimX != targetX) {
                g_gridAnimX = targetX;
                g_dirty = 1;
            }
        } else {
            float diff = (float)g_sel - g_animPos;
            if (!dragging && f_abs(diff) > 0.005f) {
                if (g_cfg.animSpeed == 2) g_animPos = (float)g_sel;
                else g_animPos += diff * ((g_cfg.animSpeed == 1) ? 0.48f : 0.28f);
                animating = 1;
                g_dirty = 1;
            } else if (!dragging && g_animPos != (float)g_sel) {
                g_animPos = (float)g_sel;
                g_dirty = 1;
            }
        }

        g_pulse += 0.04f;
        if (g_pulse >= 1.0f) g_pulse -= 1.0f;

        if (g_dirty) {
            renderHome();
            g_dirty = 0;
        }

        int32_t tx = 0, ty = 0;
        int32_t touched = kryon_getTouch(&tx, &ty);

        if (touched && !wasTouched) {
            dragStartX = tx; dragStartY = ty; lastX = tx; dragging = 0;
        } else if (touched && wasTouched) {
            if (!g_infoOpen && !g_cfgOpen && g_appCount > 1 && dragStartY >= 36 && dragStartY <= 176) {
                int32_t dx = tx - lastX;
                if (f_abs((float)(tx - dragStartX)) > 8.0f) dragging = 1;
                if (dragging && dx != 0) {
                    if (g_cfg.layoutMode == 2) {
                        int totalPages = (g_appCount + 7) / 8;
                        g_gridAnimX += (float)dx;
                        float minX = -(float)((totalPages - 1) * SW) - 30.0f;
                        if (g_gridAnimX > 30.0f) g_gridAnimX = 30.0f;
                        if (g_gridAnimX < minX) g_gridAnimX = minX;
                    } else {
                        g_animPos -= (float)dx / 120.0f;
                        if (g_animPos < -0.3f) g_animPos = -0.3f;
                        if (g_animPos > (float)(g_appCount - 1) + 0.3f) g_animPos = (float)(g_appCount - 1) + 0.3f;
                    }
                    g_dirty = 1;
                }
                lastX = tx;
            }
        } else if (!touched && wasTouched) {
            if (dragging) {
                if (g_cfg.layoutMode == 2) {
                    int totalPages = (g_appCount + 7) / 8;
                    int32_t snapP = (int32_t)((-g_gridAnimX + (float)(SW / 2)) / (float)SW);
                    if (snapP < 0) snapP = 0;
                    if (snapP >= totalPages) snapP = totalPages - 1;
                    g_gridPage = snapP;
                    g_sel = g_gridPage * 8;
                } else {
                    int32_t snap = (int32_t)(g_animPos + 0.5f);
                    if (snap < 0) snap = 0;
                    if (snap >= g_appCount) snap = g_appCount - 1;
                    g_sel = snap;
                }
                dragging = 0;
                g_dirty = 1;
            } else if (g_cfgOpen) {
                for (int i = 0; i < 5; i++) {
                    if (hit(dragStartX, dragStartY, 26, 60 + i * 24, SW - 52, 21)) {
                        if (i == 0) g_cfg.themeIdx = (uint8_t)((g_cfg.themeIdx + 1) % 5);
                        else if (i == 1) {
                            g_cfg.layoutMode = (uint8_t)((g_cfg.layoutMode + 1) % 3);
                            g_gridPage = g_sel / 8;
                            g_gridAnimX = -(float)(g_gridPage * SW);
                        }
                        else if (i == 2) { g_cfg.showSysApps = (uint8_t)(!g_cfg.showSysApps); refreshApps(); }
                        else if (i == 3) { g_cfg.showWidgets = (uint8_t)(!g_cfg.showWidgets); refreshWidgets(); }
                        else if (i == 4) g_cfg.animSpeed = (uint8_t)((g_cfg.animSpeed + 1) % 3);
                        saveConfig();
                        g_dirty = 1;
                    }
                }
                if (hit(dragStartX, dragStartY, 26, 184, 128, 24)) {
                    kryon_sysRoleRequest("home_launcher");
                    g_dirty = 1;
                } else if (hit(dragStartX, dragStartY, 166, 184, 128, 24)) {
                    g_cfgOpen = 0;
                    g_dirty = 1;
                }
            } else if (g_infoOpen) {
                if (!g_apps[g_sel].isSystem && hit(dragStartX, dragStartY, 36, 158, 114, 32) && g_sel < g_appCount) {
                    if (kryon_sysAppsUninstall(g_apps[g_sel].id)) {
                        g_infoOpen = 0;
                        refreshApps();
                    }
                    g_dirty = 1;
                } else if (hit(dragStartX, dragStartY, 166, 158, 114, 32)) {
                    g_infoOpen = 0;
                    g_dirty = 1;
                }
            } else {
                if (hit(dragStartX, dragStartY, 228, 4, 84, 24)) {
                    kryon_sysAppsLaunch("sys.settings", "{}");
                } else if (g_cfg.layoutMode == 2 && dragStartY >= 36 && dragStartY <= 172) {
                    int col = (dragStartX - 10) / 76;
                    int row = (dragStartY - 38) / 68;
                    if (col >= 0 && col < 4 && row >= 0 && row < 2) {
                        int tappedIdx = g_gridPage * 8 + row * 4 + col;
                        if (tappedIdx >= 0 && tappedIdx < g_appCount) {
                            if (g_sel == tappedIdx) {
                                kryon_sysAppsLaunch(g_apps[tappedIdx].id, "{}");
                            } else {
                                g_sel = tappedIdx;
                                g_dirty = 1;
                            }
                        }
                    }
                } else if (hit(dragStartX, dragStartY, 74, 42, 172, 130) && g_sel < g_appCount) {
                    kryon_sysAppsLaunch(g_apps[g_sel].id, "{}");
                } else if (hit(dragStartX, dragStartY, 0, 46, 68, 120) && g_sel > 0) {
                    g_sel--; g_dirty = 1;
                } else if (hit(dragStartX, dragStartY, SW - 68, 46, 68, 120) && g_sel + 1 < g_appCount) {
                    g_sel++; g_dirty = 1;
                }

                int32_t dy = SH - 42;
                if (hit(dragStartX, dragStartY, 14, dy + 2, 38, 30)) {
                    if (g_cfg.layoutMode == 2 && g_gridPage > 0) { g_gridPage--; g_sel = g_gridPage * 8; g_dirty = 1; }
                    else if (g_sel > 0) { g_sel--; g_dirty = 1; }
                } else if (hit(dragStartX, dragStartY, 58, dy + 2, 74, 30) && g_sel < g_appCount) {
                    kryon_sysAppsLaunch(g_apps[g_sel].id, "{}");
                } else if (hit(dragStartX, dragStartY, 138, dy + 2, 54, 30) && g_sel < g_appCount) {
                    openAppInfo(g_sel);
                } else if (hit(dragStartX, dragStartY, 198, dy + 2, 68, 30)) {
                    g_cfgOpen = 1; g_dirty = 1;
                } else if (hit(dragStartX, dragStartY, 270, dy + 2, 38, 30)) {
                    int totalPages = (g_appCount + 7) / 8;
                    if (g_cfg.layoutMode == 2 && g_gridPage + 1 < totalPages) { g_gridPage++; g_sel = g_gridPage * 8; g_dirty = 1; }
                    else if (g_sel + 1 < g_appCount) { g_sel++; g_dirty = 1; }
                }
            }
        }
        wasTouched = touched;

        if (kryon_kbHasKey()) {
            int32_t k = kryon_kbGetKey();
            if ((k == 'a' || k == 'A' || k == 0xB4) && g_sel > 0) {
                g_sel--;
                if (g_cfg.layoutMode == 2) g_gridPage = g_sel / 8;
                g_dirty = 1;
            }
            if ((k == 'd' || k == 'D' || k == 0xB7) && g_sel + 1 < g_appCount) {
                g_sel++;
                if (g_cfg.layoutMode == 2) g_gridPage = g_sel / 8;
                g_dirty = 1;
            }
            if ((k == '\r' || k == '\n') && g_sel < g_appCount) kryon_sysAppsLaunch(g_apps[g_sel].id, "{}");
        }

        // T-Deck Trackball full navigation & click
        if (hasTb) {
            int32_t tdx = 0, tdy = 0;
            kryon_trackballGetDelta(&tdx, &tdy);
            tbAccX += tdx;
            tbAccY += tdy;
            int32_t tbClick = kryon_trackballIsClicked();

            if (g_cfgOpen) {
                if (tbAccY >= 2 || tbAccX >= 2) {
                    g_cfgSel = (g_cfgSel + 1) % 7;
                    tbAccX = 0; tbAccY = 0; g_dirty = 1;
                } else if (tbAccY <= -2 || tbAccX <= -2) {
                    g_cfgSel = (g_cfgSel + 6) % 7;
                    tbAccX = 0; tbAccY = 0; g_dirty = 1;
                }
                if (tbClick) {
                    if (g_cfgSel == 0) g_cfg.themeIdx = (uint8_t)((g_cfg.themeIdx + 1) % 5);
                    else if (g_cfgSel == 1) {
                        g_cfg.layoutMode = (uint8_t)((g_cfg.layoutMode + 1) % 3);
                        g_gridPage = g_sel / 8;
                        g_gridAnimX = -(float)(g_gridPage * SW);
                    }
                    else if (g_cfgSel == 2) { g_cfg.showSysApps = (uint8_t)(!g_cfg.showSysApps); refreshApps(); }
                    else if (g_cfgSel == 3) { g_cfg.showWidgets = (uint8_t)(!g_cfg.showWidgets); refreshWidgets(); }
                    else if (g_cfgSel == 4) g_cfg.animSpeed = (uint8_t)((g_cfg.animSpeed + 1) % 3);
                    else if (g_cfgSel == 5) kryon_sysRoleRequest("home_launcher");
                    else if (g_cfgSel == 6) g_cfgOpen = 0;
                    saveConfig();
                    g_dirty = 1;
                }
            } else if (g_infoOpen) {
                if (!g_apps[g_sel].isSystem && (tbAccX <= -2 || tbAccX >= 2 || tbAccY <= -2 || tbAccY >= 2)) {
                    g_infoBtn = !g_infoBtn;
                    tbAccX = 0; tbAccY = 0; g_dirty = 1;
                }
                if (tbClick) {
                    if (g_infoBtn == 0 && !g_apps[g_sel].isSystem && g_sel < g_appCount) {
                        if (kryon_sysAppsUninstall(g_apps[g_sel].id)) {
                            g_infoOpen = 0;
                            refreshApps();
                        }
                    } else {
                        g_infoOpen = 0;
                    }
                    g_dirty = 1;
                }
            } else if (g_appCount > 0) {
                if (g_cfg.layoutMode == 2) {
                    if (tbAccX >= 2 && g_sel + 1 < g_appCount) { g_sel++; tbAccX = 0; tbAccY = 0; g_dirty = 1; }
                    else if (tbAccX <= -2 && g_sel > 0) { g_sel--; tbAccX = 0; tbAccY = 0; g_dirty = 1; }
                    else if (tbAccY >= 2 && g_sel + 4 < g_appCount) { g_sel += 4; tbAccX = 0; tbAccY = 0; g_dirty = 1; }
                    else if (tbAccY <= -2 && g_sel >= 4) { g_sel -= 4; tbAccX = 0; tbAccY = 0; g_dirty = 1; }
                    g_gridPage = g_sel / 8;
                } else {
                    if ((tbAccX >= 2 || tbAccY >= 2) && g_sel + 1 < g_appCount) { g_sel++; tbAccX = 0; tbAccY = 0; g_dirty = 1; }
                    else if ((tbAccX <= -2 || tbAccY <= -2) && g_sel > 0) { g_sel--; tbAccX = 0; tbAccY = 0; g_dirty = 1; }
                }
                if (tbClick && g_sel < g_appCount) {
                    kryon_sysAppsLaunch(g_apps[g_sel].id, "{}");
                }
            }
        }

        kryon_delay(animating || dragging ? 12 : 25);
    }

    if (g_useSprite) kryon_deleteSprite();
    return 0;
}
