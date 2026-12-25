#include "../../../sdk/kryon_wasm.h"

// KryonBrowser v2 (KDRAW/1) - 60fps Vector CSS Layout Browser via Node.js Proxy
// Renders real CSS boxes, colors, positioned text, <img> thumbnails, and hitboxes

#define C_BG      0x0821
#define C_PANEL   0x10A2
#define C_CARD    0x18E4
#define C_BORDER  0x2965
#define C_WHITE   0xFFFF
#define C_MUTED   0x94B2
#define C_CYAN    0x07FF
#define C_BLUE    0x1B3F
#define C_GREEN   0x07E0
#define C_DKGREEN 0x0320
#define C_AMBER   0xFD20
#define C_RED     0xF800

enum ScreenMode { SCR_HOME = 0, SCR_PAGE = 1, SCR_PROXY = 2, SCR_MEDIA = 3, SCR_HISTORY = 4 };

#define MAX_BOXES      400
#define MAX_TEXTS      550
#define MAX_IMGS       42
#define MAX_HLINES     320
#define MAX_LINKS      160
#define MAX_INPUTS     20
#define MAX_ACTS       120
#define MAX_MEDIAS     10
#define MAX_HIST       12
#define MAX_SAVED_HIST 16
#define MAX_ICONS      32
#define MAX_ICON_RUNS  2400
#define URL_LEN        192

typedef struct { int16_t x, y, w, h; uint16_t bg, bd, ord; uint8_t r, fill; } DrawBox;
typedef struct { int16_t x, y; uint16_t fg, bg, ord; uint8_t fs; char txt[72]; } DrawTxt;
typedef struct { int16_t x, y, w, h; uint16_t ord; char file[16]; uint8_t ok, isIcon; } DrawImg;
typedef struct { uint8_t dx, dy, len; uint16_t col; } IconRun;
typedef struct { int16_t x, y, w, h; uint16_t ord, startRun, runCount; } DrawIcon;
typedef struct { int16_t x, y, w; uint16_t col, ord; } DrawHLine;
typedef struct { int16_t x, y, w, h; char url[URL_LEN]; } HitLink;
typedef struct { int16_t x, y, w, h; uint16_t kid; uint8_t autoSub; char ph[40]; } HitInput;
typedef struct { int16_t x, y, w, h; uint16_t kid; } HitAct;
typedef struct { int16_t x, y, w, h; uint16_t mid; uint8_t isVideo; char title[44]; } HitMedia;
typedef struct { char title[44]; char url[URL_LEN]; } SavedHist;

static int32_t SW = 320, SH = 240;
static int32_t g_useSprite = 0;
static int32_t g_scr = SCR_HOME;
static int32_t g_dirty = 1;
static int32_t g_menuOpen = 0;

static char g_proxyUrl[URL_LEN] = "http://kryon-os-web-browser-proxy-40e7caa40184.herokuapp.com";
static char g_userAgent[256] = "";
static int32_t g_homeMode = 1; // 0 = Browser Default, 1 = Server Default (/home)
static char g_proxyStatus[64] = "Ready";
static uint16_t g_proxyStatCol = C_MUTED;

static char g_netBuf[245760];
static uint32_t g_imgHashes[MAX_IMGS];
static uint16_t g_pageBg = C_BG;
static int32_t  g_totalH = 240;
static int32_t  g_scrollY = 0;

static DrawBox   g_boxes[MAX_BOXES];   static int32_t g_boxCount = 0;
static DrawTxt   g_texts[MAX_TEXTS];   static int32_t g_textCount = 0;
static DrawImg   g_imgs[MAX_IMGS];     static int32_t g_imgCount = 0;
static DrawIcon  g_icons[MAX_ICONS];   static int32_t g_iconCount = 0;
static IconRun   g_iconRuns[MAX_ICON_RUNS]; static int32_t g_iconRunCount = 0;
static DrawHLine g_hlines[MAX_HLINES]; static int32_t g_hlineCount = 0;
static HitLink   g_links[MAX_LINKS];   static int32_t g_linkCount = 0;
static HitInput  g_inputs[MAX_INPUTS]; static int32_t g_inputCount = 0;
static HitAct    g_acts[MAX_ACTS];     static int32_t g_actCount = 0;
static HitMedia  g_medias[MAX_MEDIAS]; static int32_t g_mediaCount = 0;
static uint16_t  g_ordCount = 0;
static char      g_loadingSub[48] = "";

// Lite Media Player State
static uint16_t  g_mId = 0;
static uint8_t   g_mIsVideo = 0, g_mPlaying = 0, g_mPaused = 0, g_mHasFrame = 0, g_mHasAudio = 0;
static int32_t   g_mTimeSec = 0, g_mVol = 80, g_vPackCount = 0, g_vPackIdx = 0;
static uint32_t  g_mLastTick = 0;
static char      g_mTitle[44] = "Media";
static char      g_mStat[36] = "Ready";

static char g_pageTitle[64] = "Start Page";
static char g_curUrl[URL_LEN] = "";
static char g_history[MAX_HIST][URL_LEN];
static int32_t g_histLen = 0, g_histIdx = -1;
static SavedHist g_savedHist[MAX_SAVED_HIST];
static int32_t g_savedHistCount = 0, g_histScroll = 0;

// ============================================================================
// Minimal stdlib helpers
// ============================================================================
static int s_len(const char* s) { int n = 0; while (s && s[n]) n++; return n; }
static void s_copy(char* d, const char* s, int m) {
    int i = 0; while (s && s[i] && i < m - 1) { d[i] = s[i]; i++; } d[i] = '\0';
}
static void s_cat(char* d, const char* s, int m) {
    int i = s_len(d), j = 0; while (s && s[j] && i < m - 1) d[i++] = s[j++]; d[i] = '\0';
}
static int s_starts(const char* s, const char* pfx) {
    int i = 0; while (pfx[i]) { if (s[i] != pfx[i]) return 0; i++; } return 1;
}
static int hit(int32_t tx, int32_t ty, int32_t x, int32_t y, int32_t w, int32_t h) {
    return (tx >= x && tx <= x + w && ty >= y && ty <= y + h);
}
static int32_t parseInt(const char* s) {
    int32_t sign = 1, v = 0, i = 0;
    if (s[0] == '-') { sign = -1; i++; }
    while (s[i] >= '0' && s[i] <= '9') { v = v * 10 + (s[i] - '0'); i++; }
    return v * sign;
}
static uint16_t hexTo565(const char* h, uint16_t fb) {
    if (!h || s_len(h) < 4) return fb;
    uint32_t v = 0;
    for (int i = 0; i < 4; i++) {
        char c = h[i]; v <<= 4;
        if (c >= '0' && c <= '9') v |= (uint32_t)(c - '0');
        else if (c >= 'A' && c <= 'F') v |= (uint32_t)(c - 'A' + 10);
        else if (c >= 'a' && c <= 'f') v |= (uint32_t)(c - 'a' + 10);
        else return fb;
    }
    return (uint16_t)v;
}
static void u32_to_str(uint32_t v, char* out) {
    if (v == 0) { out[0] = '0'; out[1] = '\0'; return; }
    char tmp[12]; int n = 0;
    while (v > 0 && n < 11) { tmp[n++] = (char)('0' + (v % 10)); v /= 10; }
    int p = 0; while (n > 0) out[p++] = tmp[--n]; out[p] = '\0';
}
static char* nextField(char* s, char sep) {
    while (*s && *s != sep) s++;
    if (*s == sep) { *s = '\0'; return s + 1; }
    return 0;
}

static void urlEncode(const char* src, char* dst, int maxLen) {
    static const char HEX[] = "0123456789ABCDEF";
    int p = 0;
    for (int i = 0; src && src[i] && p < maxLen - 4; i++) {
        uint8_t c = (uint8_t)src[i];
        if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
            (c >= '0' && c <= '9') || c == '-' || c == '_' || c == '.' || c == '~') {
            dst[p++] = (char)c;
        } else {
            dst[p++] = '%'; dst[p++] = HEX[(c >> 4) & 0xF]; dst[p++] = HEX[c & 0xF];
        }
    }
    dst[p] = '\0';
}

static void normalizeProxyBase(char* url) {
    int len = s_len(url);
    while (len > 0 && (url[len - 1] == '/' || url[len - 1] == ' ')) url[--len] = '\0';
    const char* sfx1 = "/kryon_proxy.php";
    const char* sfx2 = "/render";
    int l1 = s_len(sfx1), l2 = s_len(sfx2);
    if (len > l1) {
        int m = 1;
        for (int i = 0; i < l1; i++) if (url[len - l1 + i] != sfx1[i]) { m = 0; break; }
        if (m) url[len - l1] = '\0';
    } else if (len > l2) {
        int m = 1;
        for (int i = 0; i < l2; i++) if (url[len - l2 + i] != sfx2[i]) { m = 0; break; }
        if (m) url[len - l2] = '\0';
    }
}

static void loadProxyConfig(void) {
    /* Proxy URL is fixed to the cloud Heroku endpoint; ignore legacy proxy_cfg.txt */
    normalizeProxyBase(g_proxyUrl);
}
static void saveProxyConfig(void) {
    normalizeProxyBase(g_proxyUrl);
    kryon_fsWriteText("proxy_cfg.txt", g_proxyUrl);
}

static void loadHomeConfig(void) {
    char buf[16]; buf[0] = '\0';
    if (kryon_fsExists("home_cfg.txt") && kryon_fsReadText("home_cfg.txt", buf, sizeof(buf)) > 0) {
        g_homeMode = (buf[0] == '1') ? 1 : 0;
    }
}
static void saveHomeConfig(void) {
    kryon_fsWriteText("home_cfg.txt", g_homeMode ? "1" : "0");
}

static void initUserAgent(void) {
    char buf[256]; buf[0] = '\0';
    if (kryon_fsExists("ua_cfg.txt") && kryon_fsReadText("ua_cfg.txt", buf, sizeof(buf)) > 10) {
        int len = s_len(buf);
        while (len > 0 && (buf[len - 1] == '\n' || buf[len - 1] == '\r' || buf[len - 1] == ' ')) buf[--len] = '\0';
        if (len >= 10) { s_copy(g_userAgent, buf, sizeof(g_userAgent)); return; }
    }
    char osVer[32]; osVer[0] = '\0';
    char devName[48]; devName[0] = '\0';
    if (kryon_getOSVersion(osVer, sizeof(osVer)) <= 0 || !osVer[0]) s_copy(osVer, "4.0.0", sizeof(osVer));
    if (kryon_deviceGetName(devName, sizeof(devName)) <= 0 || !devName[0]) s_copy(devName, "ESP32-S3", sizeof(devName));

    s_copy(g_userAgent, "Mozilla/5.0 (Linux; Embedded; ", sizeof(g_userAgent));
    s_cat(g_userAgent, devName, sizeof(g_userAgent));
    s_cat(g_userAgent, "; Mobile) AppleWebKit/537.36 (KHTML, like Gecko) KryonOS/", sizeof(g_userAgent));
    s_cat(g_userAgent, osVer, sizeof(g_userAgent));
    s_cat(g_userAgent, " Mobile Safari/537.36", sizeof(g_userAgent));
}

static void appendDeviceParams(char* reqUrl, int maxLen) {
    char swS[8], shS[8];
    u32_to_str((uint32_t)SW, swS);
    u32_to_str((uint32_t)SH, shS);
    s_cat(reqUrl, "&sw=", maxLen); s_cat(reqUrl, swS, maxLen);
    s_cat(reqUrl, "&sh=", maxLen); s_cat(reqUrl, shS, maxLen);
    if (g_userAgent[0]) {
        char encUa[384];
        urlEncode(g_userAgent, encUa, sizeof(encUa));
        s_cat(reqUrl, "&ua=", maxLen);
        s_cat(reqUrl, encUa, maxLen);
    }
}

static void beginFrame(uint16_t bg) { if (g_useSprite) kryon_bindSprite(1); kryon_fillScreen(bg); }
static void drawMenuOverlay(void) {
    if (!g_menuOpen) return;
    int32_t mx = SW - 134, my = 34, mw = 122, mh = 102;
    kryon_fillRoundRect(mx, my, mw, mh, 8, C_PANEL);
    kryon_drawRoundRect(mx, my, mw, mh, 8, C_CYAN);

    kryon_fillRoundRect(mx + 6, my + 6, mw - 12, 26, 5, C_CARD);
    kryon_setTextColor(C_WHITE, C_CARD); kryon_drawString("Settings", mx + 16, my + 11, 2);

    kryon_fillRoundRect(mx + 6, my + 38, mw - 12, 26, 5, C_CARD);
    kryon_setTextColor(C_AMBER, C_CARD); kryon_drawString("History", mx + 16, my + 43, 2);

    kryon_fillRoundRect(mx + 6, my + 70, mw - 12, 26, 5, C_CARD);
    kryon_setTextColor(C_GREEN, C_CARD); kryon_drawString("Home", mx + 16, my + 75, 2);
}
static void endFrame(void) { drawMenuOverlay(); if (g_useSprite) { kryon_bindSprite(0); kryon_pushSprite(0, 0); } }

static void drawTopChrome(void) {
    kryon_fillRect(0, 0, SW, 32, C_PANEL);
    kryon_drawFastHLine(0, 32, SW, C_CYAN);

    kryon_fillRoundRect(4, 4, 24, 24, 4, (g_histIdx > 0) ? C_CARD : C_BG);
    kryon_setTextColor((g_histIdx > 0) ? C_CYAN : C_BORDER, (g_histIdx > 0) ? C_CARD : C_BG);
    kryon_drawString("<", 12, 8, 2);

    kryon_fillRoundRect(30, 4, 24, 24, 4, (g_histIdx + 1 < g_histLen) ? C_CARD : C_BG);
    kryon_setTextColor((g_histIdx + 1 < g_histLen) ? C_CYAN : C_BORDER, (g_histIdx + 1 < g_histLen) ? C_CARD : C_BG);
    kryon_drawString(">", 38, 8, 2);

    int32_t barW = SW - 156;
    if (barW < 60) barW = 60;
    kryon_fillRoundRect(58, 4, barW, 24, 5, C_BG);
    kryon_drawRoundRect(58, 4, barW, 24, 5, C_BORDER);
    kryon_setTextColor(C_WHITE, C_BG);
    char barTxt[36];
    s_copy(barTxt, (g_scr == SCR_PAGE && g_pageTitle[0]) ? g_pageTitle : "Search or URL...", sizeof(barTxt));
    int32_t maxBarC = (barW - 12) / 6;
    if (maxBarC > 0 && maxBarC < (int32_t)sizeof(barTxt)) barTxt[maxBarC] = '\0';
    kryon_drawString(barTxt, 64, 12, 1);

    kryon_fillRoundRect(SW - 94, 4, 26, 24, 4, C_CARD);
    kryon_setTextColor(C_GREEN, C_CARD); kryon_drawString("H", SW - 85, 8, 2);

    // 3-dot menu button (placed left of top-right reserved OS X corner)
    kryon_fillRoundRect(SW - 64, 4, 26, 24, 4, g_menuOpen ? C_BLUE : C_CARD);
    uint16_t dotCol = g_menuOpen ? C_WHITE : C_CYAN;
    kryon_fillRect(SW - 52, 9, 3, 3, dotCol);
    kryon_fillRect(SW - 52, 15, 3, 3, dotCol);
    kryon_fillRect(SW - 52, 21, 3, 3, dotCol);
}

static void showLoadingProgress(int32_t pct, const char* stage, const char* sub) {
    if (pct < 0) pct = 0;
    if (pct > 100) pct = 100;
    beginFrame(C_BG);
    drawTopChrome();

    // Slim 3px browser progress bar right beneath the top chrome
    int32_t topBarW = (SW * pct) / 100;
    kryon_fillRect(0, 32, SW, 3, C_PANEL);
    if (topBarW > 0) kryon_fillRect(0, 32, topBarW, 3, (pct >= 100) ? C_GREEN : C_CYAN);

    // Centered loading card
    int32_t cx = 22, cy = 64, cw = SW - 44, ch = 106;
    kryon_fillRoundRect(cx, cy, cw, ch, 10, C_PANEL);
    kryon_drawRoundRect(cx, cy, cw, ch, 10, C_CYAN);
    kryon_fillRoundRect(cx, cy, cw, 26, 10, C_CARD);
    kryon_fillRect(cx, cy + 16, cw, 10, C_CARD);
    kryon_drawFastHLine(cx, cy + 26, cw, C_BORDER);

    kryon_setTextColor(C_CYAN, C_CARD);
    kryon_drawString("LOADING PAGE", cx + 12, cy + 9, 1);

    char pctStr[8];
    u32_to_str((uint32_t)pct, pctStr);
    s_cat(pctStr, "%", sizeof(pctStr));
    kryon_setTextColor(C_GREEN, C_CARD);
    kryon_drawString(pctStr, cx + cw - 34, cy + 9, 1);

    kryon_setTextColor(C_WHITE, C_PANEL);
    kryon_drawString(stage, cx + 12, cy + 38, 2);

    // Progress bar track + fill
    int32_t bx = cx + 12, by = cy + 64, bw = cw - 24, bh = 12;
    kryon_fillRoundRect(bx, by, bw, bh, 5, C_BG);
    kryon_drawRoundRect(bx, by, bw, bh, 5, C_BORDER);
    int32_t fillW = ((bw - 4) * pct) / 100;
    if (fillW > 2) {
        kryon_fillRoundRect(bx + 2, by + 2, fillW, bh - 4, 3, (pct >= 100) ? C_GREEN : C_CYAN);
    }

    kryon_setTextColor(C_MUTED, C_PANEL);
    char s[42]; s_copy(s, sub, sizeof(s));
    kryon_drawString(s, cx + 12, cy + 86, 1);
    endFrame();
}

// ============================================================================
// KDRAW/1 Stream Parser
// ============================================================================
static void parseKdrawStream(void) {
    g_boxCount = 0; g_textCount = 0; g_imgCount = 0; g_iconCount = 0; g_iconRunCount = 0; g_hlineCount = 0;
    g_linkCount = 0; g_inputCount = 0; g_actCount = 0; g_mediaCount = 0; g_ordCount = 0;
    g_scrollY = 0; g_totalH = 240; g_pageBg = C_BG;

    // Pre-count IMG| and ICON| lines so the loading bar advances smoothly
    int32_t totalImgs = 0, doneImgs = 0;
    for (int i = 0; g_netBuf[i]; i++) {
        if ((i == 0 || g_netBuf[i - 1] == '\n') &&
            (s_starts(&g_netBuf[i], "IMG|") || s_starts(&g_netBuf[i], "ICON|"))) totalImgs++;
    }
    if (totalImgs > MAX_IMGS) totalImgs = MAX_IMGS;
    showLoadingProgress(45, "Parsing Layout...", g_loadingSub);

    int pos = 0;
    while (g_netBuf[pos]) {
        char line[512];
        int li = 0;
        while (g_netBuf[pos] && g_netBuf[pos] != '\n' && g_netBuf[pos] != '\r') {
            if (li < 510) line[li++] = g_netBuf[pos];
            pos++;
        }
        line[li] = '\0';
        while (g_netBuf[pos] == '\n' || g_netBuf[pos] == '\r') pos++;
        if (li == 0 || s_starts(line, "KDRAW/")) continue;

        if (s_starts(line, "T|")) {
            s_copy(g_pageTitle, line + 2, sizeof(g_pageTitle));
        } else if (s_starts(line, "U|")) {
            s_copy(g_curUrl, line + 2, sizeof(g_curUrl));
        } else if (s_starts(line, "H|")) {
            char* f1 = line + 2;
            char* f2 = nextField(f1, '|');
            g_totalH = parseInt(f1);
            if (g_totalH < 240) g_totalH = 240;
            if (f2) g_pageBg = hexTo565(f2, C_BG);
        } else if (s_starts(line, "BOX|") && g_boxCount < MAX_BOXES) {
            char* f1 = line + 4;
            char* f2 = nextField(f1, '|');
            char* f3 = f2 ? nextField(f2, '|') : 0;
            char* f4 = f3 ? nextField(f3, '|') : 0;
            char* f5 = f4 ? nextField(f4, '|') : 0;
            char* f6 = f5 ? nextField(f5, '|') : 0;
            char* f7 = f6 ? nextField(f6, '|') : 0;
            if (f2 && f3 && f4 && f5 && f6) {
                DrawBox* b = &g_boxes[g_boxCount++];
                b->x = (int16_t)parseInt(f1); b->y = (int16_t)parseInt(f2);
                b->w = (int16_t)parseInt(f3); b->h = (int16_t)parseInt(f4);
                b->fill = (f5[0] == 'N') ? 0 : 1;
                b->bg = b->fill ? hexTo565(f5, C_CARD) : g_pageBg;
                b->bd = hexTo565(f6, b->bg);
                b->r = f7 ? (uint8_t)parseInt(f7) : 0;
                b->ord = g_ordCount++;
            }
        } else if (s_starts(line, "HLINE|") && g_hlineCount < MAX_HLINES) {
            char* f1 = line + 6;
            char* f2 = nextField(f1, '|');
            char* f3 = f2 ? nextField(f2, '|') : 0;
            char* f4 = f3 ? nextField(f3, '|') : 0;
            if (f2 && f3 && f4) {
                DrawHLine* hl = &g_hlines[g_hlineCount++];
                hl->x = (int16_t)parseInt(f1); hl->y = (int16_t)parseInt(f2);
                hl->w = (int16_t)parseInt(f3);
                hl->col = hexTo565(f4, C_BORDER);
                hl->ord = g_ordCount++;
            }
        } else if (s_starts(line, "TXT|") && g_textCount < MAX_TEXTS) {
            char* f1 = line + 4;
            char* f2 = nextField(f1, '|');
            char* f3 = f2 ? nextField(f2, '|') : 0;
            char* f4 = f3 ? nextField(f3, '|') : 0;
            char* f5 = f4 ? nextField(f4, '|') : 0;
            char* f6 = f5 ? nextField(f5, '|') : 0;
            if (f2 && f3 && f4 && f5 && f6) {
                DrawTxt* t = &g_texts[g_textCount++];
                t->x = (int16_t)parseInt(f1); t->y = (int16_t)parseInt(f2);
                t->fg = hexTo565(f3, C_WHITE);
                t->bg = hexTo565(f4, g_pageBg);
                t->fs = (uint8_t)parseInt(f5);
                if (t->fs < 1 || t->fs > 2) t->fs = 1;
                t->ord = g_ordCount++;
                s_copy(t->txt, f6, sizeof(t->txt));
            }
        } else if ((s_starts(line, "IMG|") || s_starts(line, "ICON|")) && g_imgCount < MAX_IMGS) {
            int isIcon = s_starts(line, "ICON|") ? 1 : 0;
            char* f1 = line + (isIcon ? 5 : 4);
            char* f2 = nextField(f1, '|');
            char* f3 = f2 ? nextField(f2, '|') : 0;
            char* f4 = f3 ? nextField(f3, '|') : 0;
            char* f5 = f4 ? nextField(f4, '|') : 0;
            if (f2 && f3 && f4 && f5) {
                doneImgs++;
                if (totalImgs > 0 && (!isIcon || (doneImgs & 3) == 1 || doneImgs == totalImgs)) {
                    char msg[32]; s_copy(msg, "Assets ", sizeof(msg));
                    char n1[6], n2[6]; u32_to_str((uint32_t)doneImgs, n1); u32_to_str((uint32_t)totalImgs, n2);
                    s_cat(msg, n1, sizeof(msg)); s_cat(msg, "/", sizeof(msg)); s_cat(msg, n2, sizeof(msg));
                    showLoadingProgress(50 + (doneImgs * 45) / totalImgs, msg, g_loadingSub);
                }
                DrawImg* im = &g_imgs[g_imgCount];
                im->x = (int16_t)parseInt(f1); im->y = (int16_t)parseInt(f2);
                im->w = (int16_t)parseInt(f3); im->h = (int16_t)parseInt(f4);
                im->isIcon = (uint8_t)isIcon;
                im->ord = g_ordCount++;
                char idxStr[6]; u32_to_str((uint32_t)g_imgCount, idxStr);
                s_copy(im->file, "pimg_", sizeof(im->file));
                s_cat(im->file, idxStr, sizeof(im->file));
                s_cat(im->file, ".jpg", sizeof(im->file));
                im->ok = (kryon_netDownloadFile(f5, im->file) > 0) ? 1 : 0;
                g_imgCount++;
            }
        } else if ((s_starts(line, "AUDIO|") || s_starts(line, "VIDEO|")) && g_mediaCount < MAX_MEDIAS) {
            int isVid = s_starts(line, "VIDEO|") ? 1 : 0;
            char* f1 = line + 6;
            char* f2 = nextField(f1, '|');
            char* f3 = f2 ? nextField(f2, '|') : 0;
            char* f4 = f3 ? nextField(f3, '|') : 0;
            char* f5 = f4 ? nextField(f4, '|') : 0;
            char* f6 = f5 ? nextField(f5, '|') : 0;
            if (f2 && f3 && f4 && f5) {
                HitMedia* m = &g_medias[g_mediaCount++];
                m->x = (int16_t)parseInt(f1); m->y = (int16_t)parseInt(f2);
                m->w = (int16_t)parseInt(f3); m->h = (int16_t)parseInt(f4);
                m->mid = (uint16_t)parseInt(f5);
                m->isVideo = (uint8_t)isVid;
                s_copy(m->title, f6 ? f6 : (isVid ? "Web Video" : "Web Audio"), sizeof(m->title));
            }
        } else if (s_starts(line, "LINK|") && g_linkCount < MAX_LINKS) {
            char* f1 = line + 5;
            char* f2 = nextField(f1, '|');
            char* f3 = f2 ? nextField(f2, '|') : 0;
            char* f4 = f3 ? nextField(f3, '|') : 0;
            char* f5 = f4 ? nextField(f4, '|') : 0;
            if (f2 && f3 && f4 && f5) {
                HitLink* l = &g_links[g_linkCount++];
                l->x = (int16_t)parseInt(f1); l->y = (int16_t)parseInt(f2);
                l->w = (int16_t)parseInt(f3); l->h = (int16_t)parseInt(f4);
                s_copy(l->url, f5, URL_LEN);
            }
        } else if (s_starts(line, "INPUT|") && g_inputCount < MAX_INPUTS) {
            char* f1 = line + 6;
            char* f2 = nextField(f1, '|');
            char* f3 = f2 ? nextField(f2, '|') : 0;
            char* f4 = f3 ? nextField(f3, '|') : 0;
            char* f5 = f4 ? nextField(f4, '|') : 0;
            char* f6 = f5 ? nextField(f5, '|') : 0;
            char* f7 = f6 ? nextField(f6, '|') : 0;
            if (f2 && f3 && f4 && f5 && f6) {
                HitInput* inp = &g_inputs[g_inputCount++];
                inp->x = (int16_t)parseInt(f1); inp->y = (int16_t)parseInt(f2);
                inp->w = (int16_t)parseInt(f3); inp->h = (int16_t)parseInt(f4);
                inp->kid = (uint16_t)parseInt(f5);
                inp->autoSub = (uint8_t)parseInt(f6);
                s_copy(inp->ph, f7 ? f7 : "Enter text...", sizeof(inp->ph));
            }
        } else if (s_starts(line, "ACT|") && g_actCount < MAX_ACTS) {
            char* f1 = line + 4;
            char* f2 = nextField(f1, '|');
            char* f3 = f2 ? nextField(f2, '|') : 0;
            char* f4 = f3 ? nextField(f3, '|') : 0;
            char* f5 = f4 ? nextField(f4, '|') : 0;
            if (f2 && f3 && f4 && f5) {
                HitAct* a = &g_acts[g_actCount++];
                a->x = (int16_t)parseInt(f1); a->y = (int16_t)parseInt(f2);
                a->w = (int16_t)parseInt(f3); a->h = (int16_t)parseInt(f4);
                a->kid = (uint16_t)parseInt(f5);
            }
        }
    }
}

static void pushHistory(const char* url);
static int strEq(const char* a, const char* b) {
    int i = 0; while (a[i] || b[i]) { if (a[i] != b[i]) return 0; i++; } return 1;
}

static uint16_t rdU16(const uint8_t* p) { return (uint16_t)(p[0] | ((uint16_t)p[1] << 8)); }
static int16_t  rdI16(const uint8_t* p) { return (int16_t)rdU16(p); }
static uint32_t rdU32(const uint8_t* p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static int32_t parseKbinBuffer(int32_t len) {
    const uint8_t* b = (const uint8_t*)g_netBuf;
    if (len < 14 || b[0] != 'K' || b[1] != 'B' || b[2] != 'N' || b[3] != '1') return 0;

    g_boxCount = 0; g_textCount = 0; g_imgCount = 0; g_iconCount = 0; g_iconRunCount = 0; g_hlineCount = 0;
    g_linkCount = 0; g_inputCount = 0; g_actCount = 0; g_mediaCount = 0; g_ordCount = 0;
    g_scrollY = 0; g_totalH = 240; g_pageBg = C_BG;

    int32_t pos = 4;
    g_totalH = rdU16(b + pos); pos += 2;
    if (g_totalH < 240) g_totalH = 240;
    g_pageBg = rdU16(b + pos); pos += 2;

    uint8_t tLen = b[pos++];
    int32_t cpT = (tLen < (int32_t)sizeof(g_pageTitle) - 1) ? tLen : (int32_t)sizeof(g_pageTitle) - 1;
    for (int32_t i = 0; i < cpT && pos + i < len; i++) g_pageTitle[i] = (char)b[pos + i];
    g_pageTitle[cpT] = '\0';
    pos += tLen;
    if (pos >= len) return 0;

    uint8_t uLen = b[pos++];
    int32_t cpU = (uLen < URL_LEN - 1) ? uLen : URL_LEN - 1;
    for (int32_t i = 0; i < cpU && pos + i < len; i++) g_curUrl[i] = (char)b[pos + i];
    g_curUrl[cpU] = '\0';
    pos += uLen;
    if (pos + 2 > len) return 0;

    uint16_t opCount = rdU16(b + pos); pos += 2;
    showLoadingProgress(55, "Loading Page...", g_loadingSub);

    for (uint16_t idx = 0; idx < opCount && pos < len; idx++) {
        uint8_t typ = b[pos++];
        if (typ == 0x01) { // BOX
            if (pos + 14 > len) break;
            if (g_boxCount < MAX_BOXES) {
                DrawBox* bx = &g_boxes[g_boxCount++];
                bx->x = rdI16(b + pos); bx->y = rdI16(b + pos + 2);
                bx->w = rdI16(b + pos + 4); bx->h = rdI16(b + pos + 6);
                bx->bg = rdU16(b + pos + 8); bx->bd = rdU16(b + pos + 10);
                bx->r = b[pos + 12]; bx->fill = b[pos + 13];
                if (!bx->fill) bx->bg = g_pageBg;
                bx->ord = g_ordCount++;
            }
            pos += 14;
        } else if (typ == 0x02) { // HLINE
            if (pos + 8 > len) break;
            if (g_hlineCount < MAX_HLINES) {
                DrawHLine* hl = &g_hlines[g_hlineCount++];
                hl->x = rdI16(b + pos); hl->y = rdI16(b + pos + 2);
                hl->w = rdI16(b + pos + 4); hl->col = rdU16(b + pos + 6);
                hl->ord = g_ordCount++;
            }
            pos += 8;
        } else if (typ == 0x03) { // TXT
            if (pos + 10 > len) break;
            int16_t tx = rdI16(b + pos), ty = rdI16(b + pos + 2);
            uint16_t fg = rdU16(b + pos + 4), bg = rdU16(b + pos + 6);
            uint8_t fs = b[pos + 8], sl = b[pos + 9];
            pos += 10;
            if (pos + sl > len) break;
            if (g_textCount < MAX_TEXTS) {
                DrawTxt* t = &g_texts[g_textCount++];
                t->x = tx; t->y = ty; t->fg = fg; t->bg = bg;
                t->fs = (fs == 2) ? 2 : 1;
                t->ord = g_ordCount++;
                int32_t cpy = (sl < 71) ? sl : 71;
                for (int32_t i = 0; i < cpy; i++) t->txt[i] = (char)b[pos + i];
                t->txt[cpy] = '\0';
            }
            pos += sl;
        } else if (typ == 0x04) { // IMG / ICON
            if (pos + 17 > len) break;
            int16_t ix = rdI16(b + pos), iy = rdI16(b + pos + 2);
            int16_t iw = rdI16(b + pos + 4), ih = rdI16(b + pos + 6);
            uint8_t isIc = b[pos + 8];
            uint32_t h32 = rdU32(b + pos + 9);
            uint32_t jLen = rdU32(b + pos + 13);
            pos += 17;
            if (pos + (int32_t)jLen > len) break;
            if (g_imgCount < MAX_IMGS && jLen > 0) {
                DrawImg* im = &g_imgs[g_imgCount];
                im->x = ix; im->y = iy; im->w = iw; im->h = ih;
                im->isIcon = isIc; im->ord = g_ordCount++;
                char idxStr[6]; u32_to_str((uint32_t)g_imgCount, idxStr);
                s_copy(im->file, "pimg_", sizeof(im->file));
                s_cat(im->file, idxStr, sizeof(im->file));
                s_cat(im->file, ".jpg", sizeof(im->file));
                if (g_imgHashes[g_imgCount] == h32 && h32 != 0 && kryon_fsExists(im->file)) {
                    im->ok = 1;
                } else {
                    im->ok = (kryon_fsWriteBinary(im->file, b + pos, jLen) > 0) ? 1 : 0;
                    g_imgHashes[g_imgCount] = im->ok ? h32 : 0;
                }
                g_imgCount++;
            }
            pos += (int32_t)jLen;
        } else if (typ == 0x05) { // LINK
            if (pos + 10 > len) break;
            int16_t lx = rdI16(b + pos), ly = rdI16(b + pos + 2);
            int16_t lw = rdI16(b + pos + 4), lh = rdI16(b + pos + 6);
            uint16_t sl = rdU16(b + pos + 8); pos += 10;
            if (pos + sl > len) break;
            if (g_linkCount < MAX_LINKS) {
                HitLink* l = &g_links[g_linkCount++];
                l->x = lx; l->y = ly; l->w = lw; l->h = lh;
                int32_t cpy = (sl < URL_LEN - 1) ? sl : URL_LEN - 1;
                for (int32_t i = 0; i < cpy; i++) l->url[i] = (char)b[pos + i];
                l->url[cpy] = '\0';
            }
            pos += sl;
        } else if (typ == 0x06) { // INPUT
            if (pos + 12 > len) break;
            int16_t px = rdI16(b + pos), py = rdI16(b + pos + 2);
            int16_t pw = rdI16(b + pos + 4), ph = rdI16(b + pos + 6);
            uint16_t kid = rdU16(b + pos + 8);
            uint8_t autoSub = b[pos + 10], sl = b[pos + 11]; pos += 12;
            if (pos + sl > len) break;
            if (g_inputCount < MAX_INPUTS) {
                HitInput* inp = &g_inputs[g_inputCount++];
                inp->x = px; inp->y = py; inp->w = pw; inp->h = ph;
                inp->kid = kid; inp->autoSub = autoSub;
                int32_t cpy = (sl < 39) ? sl : 39;
                for (int32_t i = 0; i < cpy; i++) inp->ph[i] = (char)b[pos + i];
                inp->ph[cpy] = '\0';
            }
            pos += sl;
        } else if (typ == 0x07) { // ACT
            if (pos + 10 > len) break;
            if (g_actCount < MAX_ACTS) {
                HitAct* a = &g_acts[g_actCount++];
                a->x = rdI16(b + pos); a->y = rdI16(b + pos + 2);
                a->w = rdI16(b + pos + 4); a->h = rdI16(b + pos + 6);
                a->kid = rdU16(b + pos + 8);
            }
            pos += 10;
        } else if (typ == 0x08) { // AUDIO / VIDEO
            if (pos + 12 > len) break;
            int16_t mx = rdI16(b + pos), my = rdI16(b + pos + 2);
            int16_t mw = rdI16(b + pos + 4), mh = rdI16(b + pos + 6);
            uint16_t mid = rdU16(b + pos + 8);
            uint8_t isV = b[pos + 10], sl = b[pos + 11]; pos += 12;
            if (pos + sl > len) break;
            if (g_mediaCount < MAX_MEDIAS) {
                HitMedia* m = &g_medias[g_mediaCount++];
                m->x = mx; m->y = my; m->w = mw; m->h = mh;
                m->mid = mid; m->isVideo = isV;
                int32_t cpy = (sl < 43) ? sl : 43;
                for (int32_t i = 0; i < cpy; i++) m->title[i] = (char)b[pos + i];
                m->title[cpy] = '\0';
            }
            pos += sl;
        } else if (typ == 0x09) { // ICON_RLE
            if (pos + 10 > len) break;
            int16_t ix = rdI16(b + pos), iy = rdI16(b + pos + 2);
            int16_t iw = rdI16(b + pos + 4), ih = rdI16(b + pos + 6);
            uint16_t rc = rdU16(b + pos + 8);
            pos += 10;
            if (pos + (int32_t)rc * 5 > len) break;
            if (g_iconCount < MAX_ICONS && g_iconRunCount + rc <= MAX_ICON_RUNS) {
                DrawIcon* ic = &g_icons[g_iconCount++];
                ic->x = ix; ic->y = iy; ic->w = iw; ic->h = ih;
                ic->ord = g_ordCount++;
                ic->startRun = (uint16_t)g_iconRunCount;
                ic->runCount = rc;
                for (uint16_t k = 0; k < rc; k++) {
                    IconRun* rn = &g_iconRuns[g_iconRunCount++];
                    rn->dx = b[pos]; rn->dy = b[pos + 1]; rn->len = b[pos + 2];
                    rn->col = rdU16(b + pos + 3);
                    pos += 5;
                }
            } else {
                pos += (int32_t)rc * 5;
            }
        } else {
            break;
        }
    }
    return 1;
}

static void sendProxyAction(const char* pathAndQuery, const char* label) {
    if (!kryon_netIsConnected()) return;
    char reqUrl[768]; s_copy(reqUrl, g_proxyUrl, sizeof(reqUrl));
    s_cat(reqUrl, pathAndQuery, sizeof(reqUrl));
    s_cat(reqUrl, "&fmt=bin", sizeof(reqUrl));
    appendDeviceParams(reqUrl, sizeof(reqUrl));

    char prevUrl[URL_LEN]; s_copy(prevUrl, g_curUrl, URL_LEN);
    int32_t savedScroll = g_scrollY;

    s_copy(g_loadingSub, g_curUrl, sizeof(g_loadingSub));
    showLoadingProgress(25, label, g_loadingSub);
    if (kryon_netDownloadFile(reqUrl, "page.kbin") > 0) {
        int32_t flen = kryon_fsReadBinary("page.kbin", (uint8_t*)g_netBuf, sizeof(g_netBuf) - 1);
        if (flen > 0) {
            g_netBuf[flen] = '\0';
            int ok = 0;
            if (flen >= 4 && g_netBuf[0] == 'K' && g_netBuf[1] == 'B' && g_netBuf[2] == 'N' && g_netBuf[3] == '1') {
                ok = parseKbinBuffer(flen);
            } else if (s_starts(g_netBuf, "KDRAW/")) {
                parseKdrawStream();
                ok = 1;
            }
            if (ok) {
                if (strEq(prevUrl, g_curUrl)) {
                    int32_t maxScr = g_totalH - (SH - 33);
                    if (maxScr < 0) maxScr = 0;
                    g_scrollY = (savedScroll > maxScr) ? maxScr : savedScroll;
                } else {
                    pushHistory(g_curUrl);
                }
                showLoadingProgress(100, "Rendering...", g_loadingSub);
            }
        }
    }
    g_scr = SCR_PAGE; g_dirty = 1;
}

static void jsonCatEscaped(char* dst, const char* src, int maxLen) {
    int p = s_len(dst);
    for (int i = 0; src && src[i] && p < maxLen - 4; i++) {
        char c = src[i];
        if (c == '"' || c == '\\') { dst[p++] = '\\'; dst[p++] = c; }
        else if ((uint8_t)c >= 0x20 && (uint8_t)c <= 0x7E) dst[p++] = c;
    }
    dst[p] = '\0';
}

static void saveHistoryJson(void) {
    char buf[4096];
    s_copy(buf, "[", sizeof(buf));
    for (int32_t i = 0; i < g_savedHistCount; i++) {
        if (i > 0) s_cat(buf, ",", sizeof(buf));
        s_cat(buf, "{\"t\":\"", sizeof(buf));
        jsonCatEscaped(buf, g_savedHist[i].title, sizeof(buf));
        s_cat(buf, "\",\"u\":\"", sizeof(buf));
        jsonCatEscaped(buf, g_savedHist[i].url, sizeof(buf));
        s_cat(buf, "\"}", sizeof(buf));
    }
    s_cat(buf, "]", sizeof(buf));
    kryon_fsWriteText("history.json", buf);
}

static int parseJsonStringField(const char* src, int pos, char* out, int maxOut) {
    int oi = 0;
    while (src[pos] && src[pos] != '"') {
        if (src[pos] == '\\' && src[pos + 1]) pos++;
        if (oi < maxOut - 1) out[oi++] = src[pos];
        pos++;
    }
    out[oi] = '\0';
    return (src[pos] == '"') ? (pos + 1) : pos;
}

static void loadHistoryJson(void) {
    g_savedHistCount = 0;
    if (!kryon_fsExists("history.json")) return;
    char buf[4096]; buf[0] = '\0';
    if (kryon_fsReadText("history.json", buf, sizeof(buf)) <= 2) return;
    int pos = 0;
    while (buf[pos] && g_savedHistCount < MAX_SAVED_HIST) {
        if (buf[pos] == '{') {
            char t[44]; t[0] = '\0';
            char u[URL_LEN]; u[0] = '\0';
            pos++;
            while (buf[pos] && buf[pos] != '}') {
                if (buf[pos] == '"' && buf[pos + 1] == 't' && buf[pos + 2] == '"' && buf[pos + 3] == ':' && buf[pos + 4] == '"') {
                    pos = parseJsonStringField(buf, pos + 5, t, sizeof(t));
                } else if (buf[pos] == '"' && buf[pos + 1] == 'u' && buf[pos + 2] == '"' && buf[pos + 3] == ':' && buf[pos + 4] == '"') {
                    pos = parseJsonStringField(buf, pos + 5, u, sizeof(u));
                } else {
                    pos++;
                }
            }
            if (u[0]) {
                s_copy(g_savedHist[g_savedHistCount].title, t[0] ? t : u, sizeof(g_savedHist[0].title));
                s_copy(g_savedHist[g_savedHistCount].url, u, URL_LEN);
                g_savedHistCount++;
            }
        }
        if (buf[pos]) pos++;
    }
}

static void addSavedHistory(const char* title, const char* url) {
    if (!url || !url[0] || !s_starts(url, "http")) return;
    int32_t found = -1;
    for (int32_t i = 0; i < g_savedHistCount; i++) {
        if (strEq(g_savedHist[i].url, url)) { found = i; break; }
    }
    if (found >= 0) {
        for (int32_t i = found; i > 0; i--) g_savedHist[i] = g_savedHist[i - 1];
    } else {
        int32_t lim = (g_savedHistCount < MAX_SAVED_HIST) ? g_savedHistCount : (MAX_SAVED_HIST - 1);
        for (int32_t i = lim; i > 0; i--) g_savedHist[i] = g_savedHist[i - 1];
        if (g_savedHistCount < MAX_SAVED_HIST) g_savedHistCount++;
    }
    s_copy(g_savedHist[0].title, (title && title[0]) ? title : url, sizeof(g_savedHist[0].title));
    s_copy(g_savedHist[0].url, url, URL_LEN);
    saveHistoryJson();
}

static void deleteSavedHistoryAt(int32_t idx) {
    if (idx < 0 || idx >= g_savedHistCount) return;
    for (int32_t i = idx; i < g_savedHistCount - 1; i++) g_savedHist[i] = g_savedHist[i + 1];
    g_savedHistCount--;
    if (g_histScroll > 0 && g_histScroll >= g_savedHistCount) g_histScroll = (g_savedHistCount > 0) ? (g_savedHistCount - 1) : 0;
    saveHistoryJson();
}

static void clearSavedHistory(void) {
    g_savedHistCount = 0;
    g_histScroll = 0;
    kryon_fsDelete("history.json");
}

static void pushHistory(const char* url) {
    if (!url || !url[0]) return;
    if (g_histIdx >= 0 && g_histIdx < g_histLen) {
        int same = 1;
        for (int i = 0; url[i] || g_history[g_histIdx][i]; i++) {
            if (url[i] != g_history[g_histIdx][i]) { same = 0; break; }
        }
        if (same) return;
    }
    if (g_histIdx + 1 < MAX_HIST) {
        g_histIdx++;
        s_copy(g_history[g_histIdx], url, URL_LEN);
        g_histLen = g_histIdx + 1;
    }
}

static void navigateTo(const char* inputOrUrl, int addHist) {
    if (!inputOrUrl || !inputOrUrl[0]) return;
    if (!kryon_netIsConnected()) {
        g_boxCount = 0; g_imgCount = 0; g_textCount = 1; g_totalH = 240; g_pageBg = C_BG;
        g_texts[0].x = 20; g_texts[0].y = 40; g_texts[0].fg = C_RED; g_texts[0].bg = C_BG; g_texts[0].fs = 2;
        s_copy(g_texts[0].txt, "WiFi Not Connected", 72);
        s_copy(g_pageTitle, "Offline", sizeof(g_pageTitle));
        g_scr = SCR_PAGE; g_dirty = 1; return;
    }

    char enc[384]; urlEncode(inputOrUrl, enc, sizeof(enc));
    char reqUrl[768]; s_copy(reqUrl, g_proxyUrl, sizeof(reqUrl));
    int isUrl = (s_starts(inputOrUrl, "http://") || s_starts(inputOrUrl, "https://"));
    if (!isUrl) {
        int hasDot = 0, hasSpace = 0;
        for (int i = 0; inputOrUrl[i]; i++) {
            if (inputOrUrl[i] == '.') hasDot = 1;
            if (inputOrUrl[i] == ' ') hasSpace = 1;
        }
        if (hasDot && !hasSpace) isUrl = 1;
    }
    if (isUrl) {
        s_cat(reqUrl, "/render?fmt=bin&url=", sizeof(reqUrl));
        s_cat(reqUrl, enc, sizeof(reqUrl));
    } else {
        char ffUrl[440]; s_copy(ffUrl, "https://frogfind.com/?q=", sizeof(ffUrl));
        s_cat(ffUrl, enc, sizeof(ffUrl));
        char encFf[512]; urlEncode(ffUrl, encFf, sizeof(encFf));
        s_cat(reqUrl, "/render?fmt=bin&url=", sizeof(reqUrl));
        s_cat(reqUrl, encFf, sizeof(reqUrl));
    }
    appendDeviceParams(reqUrl, sizeof(reqUrl));

    s_copy(g_loadingSub, inputOrUrl, sizeof(g_loadingSub));
    showLoadingProgress(25, "Connecting...", g_loadingSub);
    int32_t ok = 0;
    int32_t dl = kryon_netDownloadFile(reqUrl, "page.kbin");
    if (dl <= 0) {
        showLoadingProgress(45, "Waking Server...", "Retrying request...");
        kryon_delay(250);
        dl = kryon_netDownloadFile(reqUrl, "page.kbin");
    }
    if (dl > 0) {
        showLoadingProgress(75, "Parsing Page...", g_loadingSub);
        int32_t flen = kryon_fsReadBinary("page.kbin", (uint8_t*)g_netBuf, sizeof(g_netBuf) - 1);
        if (flen > 0) {
            g_netBuf[flen] = '\0';
            if (flen >= 4 && g_netBuf[0] == 'K' && g_netBuf[1] == 'B' && g_netBuf[2] == 'N' && g_netBuf[3] == '1') {
                ok = parseKbinBuffer(flen);
            } else if (s_starts(g_netBuf, "KDRAW/")) {
                parseKdrawStream();
                ok = 1;
            }
        }
    }
    if (!ok) {
        g_boxCount = 0; g_imgCount = 0; g_hlineCount = 0; g_textCount = 2; g_totalH = 240; g_pageBg = C_BG;
        g_texts[0].x = 16; g_texts[0].y = 24; g_texts[0].fg = C_RED; g_texts[0].bg = C_BG; g_texts[0].fs = 2;
        s_copy(g_texts[0].txt, "Proxy Error", 72);
        g_texts[1].x = 16; g_texts[1].y = 54; g_texts[1].fg = C_WHITE; g_texts[1].bg = C_BG; g_texts[1].fs = 1;
        s_copy(g_texts[1].txt, "Tap Px to check Node.js Proxy URL.", 72);
        s_copy(g_pageTitle, "Proxy Error", sizeof(g_pageTitle));
    } else {
        showLoadingProgress(100, "Rendering...", g_loadingSub);
        const char* finalU = g_curUrl[0] ? g_curUrl : inputOrUrl;
        if (addHist) pushHistory(finalU);
        addSavedHistory(g_pageTitle, finalU);
    }
    g_scr = SCR_PAGE; g_dirty = 1;
}

static const char* BM_NAMES[4] = { "FrogFind", "Wikipedia", "Hacker News", "NPR Text" };
static const char* BM_URLS[4]  = {
    "https://frogfind.com/",
    "https://en.m.wikipedia.org/",
    "https://news.ycombinator.com/",
    "https://text.npr.org/"
};
static const uint16_t BM_COLS[4] = { C_GREEN, C_BLUE, C_AMBER, C_CYAN };

static void openHomePage(void) {
    if (g_homeMode == 1) {
        char homeUrl[224]; s_copy(homeUrl, g_proxyUrl, sizeof(homeUrl));
        s_cat(homeUrl, "/home", sizeof(homeUrl));
        navigateTo(homeUrl, 1);
    } else {
        g_scr = SCR_HOME;
        g_dirty = 1;
    }
}

static int endsWithNoCase(const char* s, const char* ext) {
    int ls = s_len(s), le = s_len(ext);
    if (ls < le) return 0;
    for (int i = 0; i < le; i++) {
        char a = s[ls - le + i], b = ext[i];
        if (a >= 'A' && a <= 'Z') a += 32;
        if (b >= 'A' && b <= 'Z') b += 32;
        if (a != b) return 0;
    }
    return 1;
}

static int32_t clearBrowserCache(void) {
    int32_t removed = 0;
    showLoadingProgress(10, "Clearing Cache...", "Removing cached images...");
    for (int i = 0; i < MAX_IMGS; i++) {
        char idxStr[6], fn[16];
        u32_to_str((uint32_t)i, idxStr);
        s_copy(fn, "pimg_", sizeof(fn)); s_cat(fn, idxStr, sizeof(fn)); s_cat(fn, ".jpg", sizeof(fn));
        if (kryon_fsExists(fn) && kryon_fsDelete(fn) > 0) removed++;
        g_imgHashes[i] = 0;
        g_imgs[i].ok = 0;
    }
    showLoadingProgress(45, "Clearing Cache...", "Removing media temp files...");
    for (int i = 0; i < 8; i++) {
        char idxStr[4], fn[16];
        u32_to_str((uint32_t)i, idxStr);
        s_copy(fn, "pv", sizeof(fn)); s_cat(fn, idxStr, sizeof(fn)); s_cat(fn, ".jpg", sizeof(fn));
        if (kryon_fsExists(fn) && kryon_fsDelete(fn) > 0) removed++;
    }
    if (kryon_fsExists("page.kbin") && kryon_fsDelete("page.kbin") > 0) removed++;
    if (kryon_fsExists("vpack.bin") && kryon_fsDelete("vpack.bin") > 0) removed++;
    if (kryon_fsExists("pvframe.jpg") && kryon_fsDelete("pvframe.jpg") > 0) removed++;
    if (kryon_fsExists("pmedia.bin") && kryon_fsDelete("pmedia.bin") > 0) removed++;
    if (kryon_fsExists("pmedia.wav") && kryon_fsDelete("pmedia.wav") > 0) removed++;
    if (kryon_fsExists("pmedia.mp3") && kryon_fsDelete("pmedia.mp3") > 0) removed++;

    showLoadingProgress(75, "Clearing Cache...", "Scanning folder...");
    char dirBuf[1024]; dirBuf[0] = '\0';
    if (kryon_fsListDir(".", dirBuf, sizeof(dirBuf)) > 0) {
        int p = 0;
        while (dirBuf[p]) {
            char name[64]; int ni = 0;
            while (dirBuf[p] && dirBuf[p] != '\n' && dirBuf[p] != '\r' && dirBuf[p] != ',') {
                if (ni < 62) name[ni++] = dirBuf[p];
                p++;
            }
            name[ni] = '\0';
            while (dirBuf[p] == '\n' || dirBuf[p] == '\r' || dirBuf[p] == ',') p++;
            if (ni > 0 && (endsWithNoCase(name, ".jpg") || endsWithNoCase(name, ".jpeg") ||
                           endsWithNoCase(name, ".kbin") || endsWithNoCase(name, ".mp3") ||
                           endsWithNoCase(name, ".wav"))) {
                if (kryon_fsDelete(name) > 0) removed++;
            }
        }
    }
    showLoadingProgress(100, "Clearing Cache...", "Done!");
    kryon_delay(180);
    return removed;
}

static void renderHomeScreen(void) {
    beginFrame(C_BG); drawTopChrome();

    // Hero Header Card
    kryon_fillRoundRect(10, 38, SW - 20, 44, 8, C_PANEL);
    kryon_drawRoundRect(10, 38, SW - 20, 44, 8, C_BORDER);
    kryon_fillRoundRect(10, 38, 5, 44, 3, C_CYAN);
    kryon_setTextColor(C_WHITE, C_PANEL); kryon_drawString("KryonBrowser", 22, 44, 2);
    int32_t wifiOk = kryon_netIsConnected();
    kryon_setTextColor(wifiOk ? C_GREEN : C_RED, C_PANEL);
    kryon_drawString(wifiOk ? "WiFi Ready" : "WiFi Offline", 22, 66, 1);

    kryon_fillRoundRect(SW - 134, 46, 54, 28, 6, C_CARD);
    kryon_drawRoundRect(SW - 134, 46, 54, 28, 6, C_AMBER);
    kryon_setTextColor(C_AMBER, C_CARD); kryon_drawString("History", SW - 128, 56, 1);

    kryon_fillRoundRect(SW - 74, 46, 56, 28, 6, C_CARD);
    kryon_drawRoundRect(SW - 74, 46, 56, 28, 6, C_BLUE);
    kryon_setTextColor(C_CYAN, C_CARD); kryon_drawString("Settings", SW - 70, 56, 1);

    // Search / URL Bar
    kryon_fillRoundRect(10, 88, SW - 20, 34, 8, C_DKGREEN);
    kryon_drawRoundRect(10, 88, SW - 20, 34, 8, C_GREEN);
    kryon_setTextColor(C_WHITE, C_DKGREEN); kryon_drawString("Search Web or Enter URL...", 28, 97, 2);

    // Bookmarks Grid (adapts to SW)
    int32_t colW = (SW - 28) / 2;
    kryon_setTextColor(C_MUTED, C_BG); kryon_drawString("FEATURED SITES", 12, 130, 1);
    for (int i = 0; i < 4; i++) {
        int32_t bx = (i & 1) ? (18 + colW) : 10, by = 144 + (i >> 1) * 44;
        kryon_fillRoundRect(bx, by, colW, 38, 6, C_CARD);
        kryon_drawRoundRect(bx, by, colW, 38, 6, C_BORDER);
        kryon_fillRoundRect(bx, by, 5, 38, 3, BM_COLS[i]);
        kryon_setTextColor(C_WHITE, C_CARD); kryon_drawString(BM_NAMES[i], bx + 14, by + 11, 2);
    }
    endFrame();
}

static void renderHistoryScreen(void) {
    beginFrame(C_BG); drawTopChrome();
    kryon_setTextColor(C_CYAN, C_BG); kryon_drawString("History", 12, 40, 2);

    kryon_fillRoundRect(SW - 144, 38, 52, 24, 5, C_CARD);
    kryon_drawRoundRect(SW - 144, 38, 52, 24, 5, C_BORDER);
    kryon_setTextColor(C_WHITE, C_CARD); kryon_drawString("Back", SW - 130, 46, 1);

    kryon_fillRoundRect(SW - 86, 38, 76, 24, 5, C_RED);
    kryon_setTextColor(C_WHITE, C_RED); kryon_drawString("Clear All", SW - 75, 46, 1);

    if (g_savedHistCount == 0) {
        kryon_fillRoundRect(14, 84, SW - 28, 56, 8, C_PANEL);
        kryon_drawRoundRect(14, 84, SW - 28, 56, 8, C_BORDER);
        kryon_setTextColor(C_MUTED, C_PANEL); kryon_drawString("No browsing history saved yet.", 36, 108, 1);
    } else {
        int32_t maxRows = (SH - 72) / 40;
        if (maxRows < 1) maxRows = 1;
        int32_t maxHScr = g_savedHistCount - maxRows;
        if (maxHScr < 0) maxHScr = 0;
        if (g_histScroll > maxHScr) g_histScroll = maxHScr;
        if (g_histScroll < 0) g_histScroll = 0;
        int32_t hasSb = (g_savedHistCount > maxRows);
        int32_t cardW = hasSb ? (SW - 28) : (SW - 20);
        int32_t delX  = hasSb ? (SW - 46) : (SW - 38);
        for (int32_t r = 0; r < maxRows && (g_histScroll + r) < g_savedHistCount; r++) {
            int32_t idx = g_histScroll + r;
            int32_t ry = 68 + r * 40;
            kryon_fillRoundRect(10, ry, cardW, 36, 6, C_PANEL);
            kryon_drawRoundRect(10, ry, cardW, 36, 6, C_BORDER);

            char tBuf[34]; s_copy(tBuf, g_savedHist[idx].title, sizeof(tBuf));
            char uBuf[38]; s_copy(uBuf, g_savedHist[idx].url, sizeof(uBuf));
            kryon_setTextColor(C_WHITE, C_PANEL); kryon_drawString(tBuf, 18, ry + 6, 1);
            kryon_setTextColor(C_CYAN, C_PANEL); kryon_drawString(uBuf, 18, ry + 20, 1);

            kryon_fillRoundRect(delX, ry + 6, 24, 24, 4, C_RED);
            kryon_setTextColor(C_WHITE, C_RED); kryon_drawString("X", delX + 8, ry + 10, 2);
        }
        if (hasSb) {
            int32_t sbX = SW - 12, sbY = 68, sbH = SH - 76;
            kryon_fillRoundRect(sbX, sbY, 8, sbH, 4, C_PANEL);
            kryon_drawRoundRect(sbX, sbY, 8, sbH, 4, C_BORDER);
            int32_t thumbH = (sbH * maxRows) / g_savedHistCount;
            if (thumbH < 18) thumbH = 18;
            int32_t thumbY = sbY + ((sbH - thumbH) * g_histScroll) / maxHScr;
            kryon_fillRoundRect(sbX + 1, thumbY + 1, 6, thumbH - 2, 3, C_CYAN);
        }
    }
    endFrame();
}

static void renderProxyScreen(void) {
    beginFrame(C_BG); drawTopChrome();
    kryon_setTextColor(C_CYAN, C_BG); kryon_drawString("Browser Settings", 12, 40, 2);

    int32_t hw2 = (SW - 26) / 2;
    kryon_fillRoundRect(10, 72, hw2, 32, 6, C_DKGREEN);
    kryon_drawRoundRect(10, 72, hw2, 32, 6, C_GREEN);
    kryon_setTextColor(C_WHITE, C_DKGREEN); kryon_drawString("Test Connection", 22, 84, 1);

    kryon_fillRoundRect(16 + hw2, 72, hw2, 32, 6, C_AMBER);
    kryon_setTextColor(C_BG, C_AMBER); kryon_drawString("Clear Cache", 34 + hw2, 84, 1);

    // Home Page Mode: Browser Default vs Server Default
    kryon_setTextColor(C_MUTED, C_BG); kryon_drawString("HOMEPAGE", 12, 114, 1);
    uint16_t bDefCol = (g_homeMode == 0) ? C_CYAN : C_CARD;
    uint16_t sDefCol = (g_homeMode == 1) ? C_CYAN : C_CARD;
    kryon_fillRoundRect(10, 128, hw2, 30, 6, (g_homeMode == 0) ? C_DKGREEN : C_CARD);
    kryon_drawRoundRect(10, 128, hw2, 30, 6, bDefCol);
    kryon_setTextColor(C_WHITE, (g_homeMode == 0) ? C_DKGREEN : C_CARD);
    kryon_drawString("Browser Default", 22, 139, 1);

    kryon_fillRoundRect(16 + hw2, 128, hw2, 30, 6, (g_homeMode == 1) ? C_DKGREEN : C_CARD);
    kryon_drawRoundRect(16 + hw2, 128, hw2, 30, 6, sDefCol);
    kryon_setTextColor(C_WHITE, (g_homeMode == 1) ? C_DKGREEN : C_CARD);
    kryon_drawString("Server Default", 28 + hw2, 139, 1);

    kryon_fillRoundRect(10, 166, SW - 20, 26, 5, C_PANEL);
    kryon_drawRoundRect(10, 166, SW - 20, 26, 5, C_BORDER);
    kryon_setTextColor(g_proxyStatCol, C_PANEL); kryon_drawString(g_proxyStatus, 16, 175, 1);

    kryon_fillRoundRect(10, SH - 38, SW - 20, 30, 6, C_CARD);
    kryon_drawRoundRect(10, SH - 38, SW - 20, 30, 6, C_CYAN);
    kryon_setTextColor(C_WHITE, C_CARD); kryon_drawString("BACK TO BROWSER", (SW - 144) / 2, SH - 30, 2);
    endFrame();
}

static void renderPageScreen(int32_t fastScroll) {
    (void)fastScroll;
    beginFrame(g_pageBg);

    int32_t bi = 0, ii = 0, ici = 0, hi = 0, ti = 0;
    while (bi < g_boxCount || ii < g_imgCount || ici < g_iconCount || hi < g_hlineCount || ti < g_textCount) {
        uint32_t bo  = (bi < g_boxCount)   ? g_boxes[bi].ord  : 0xFFFFFFFFu;
        uint32_t io  = (ii < g_imgCount)   ? g_imgs[ii].ord   : 0xFFFFFFFFu;
        uint32_t ico = (ici < g_iconCount) ? g_icons[ici].ord : 0xFFFFFFFFu;
        uint32_t ho  = (hi < g_hlineCount) ? g_hlines[hi].ord : 0xFFFFFFFFu;
        uint32_t to  = (ti < g_textCount)  ? g_texts[ti].ord  : 0xFFFFFFFFu;

        if (bo <= io && bo <= ico && bo <= ho && bo <= to) {
            DrawBox* b = &g_boxes[bi++];
            int32_t sy = 33 + b->y - g_scrollY;
            if (sy + b->h >= 32 && sy <= SH) {
                if (b->r > 1 && b->w > 4 && b->h > 4) {
                    if (b->fill) kryon_fillRoundRect(b->x, sy, b->w, b->h, b->r, b->bg);
                    if (!b->fill || b->bd != b->bg) kryon_drawRoundRect(b->x, sy, b->w, b->h, b->r, b->bd);
                } else {
                    if (b->fill) kryon_fillRect(b->x, sy, b->w, b->h, b->bg);
                    if (!b->fill || b->bd != b->bg) kryon_drawRect(b->x, sy, b->w, b->h, b->bd);
                }
            }
        } else if (io <= ico && io <= ho && io <= to) {
            DrawImg* im = &g_imgs[ii++];
            if (im->ok) {
                int32_t sy = 33 + im->y - g_scrollY;
                if (sy + im->h >= 32 && sy <= SH) {
                    kryon_drawJPG(im->file, im->x, sy, 1);
                }
            }
        } else if (ico <= ho && ico <= to) {
            DrawIcon* ic = &g_icons[ici++];
            int32_t sy = 33 + ic->y - g_scrollY;
            if (sy + ic->h >= 32 && sy <= SH) {
                for (uint16_t k = 0; k < ic->runCount; k++) {
                    IconRun* rn = &g_iconRuns[ic->startRun + k];
                    int32_t ry = sy + rn->dy;
                    if (ry >= 33 && ry < SH) {
                        kryon_drawFastHLine(ic->x + rn->dx, ry, rn->len, rn->col);
                    }
                }
            }
        } else if (ho <= to) {
            DrawHLine* hl = &g_hlines[hi++];
            int32_t sy = 33 + hl->y - g_scrollY;
            if (sy >= 33 && sy <= SH && hl->w > 0) {
                kryon_drawFastHLine(hl->x, sy, hl->w, hl->col);
            }
        } else {
            DrawTxt* t = &g_texts[ti++];
            int32_t sy = 33 + t->y - g_scrollY;
            if (sy + 16 >= 32 && sy <= SH && t->x < SW - 6) {
                int32_t cpx = (t->fs == 2) ? 10 : 6;
                int32_t maxC = (SW - 6 - t->x) / cpx;
                if (maxC > 0) {
                    char buf[72]; s_copy(buf, t->txt, sizeof(buf));
                    if (maxC < (int32_t)sizeof(buf)) buf[maxC] = '\0';
                    kryon_setTextColor(t->fg, t->bg);
                    kryon_drawString(buf, t->x, sy, t->fs);
                }
            }
        }
    }

    for (int32_t i = 0; i < g_mediaCount; i++) {
        HitMedia* m = &g_medias[i];
        int32_t sy = 33 + m->y - g_scrollY;
        if (sy + m->h < 32 || sy > SH) continue;
        int32_t cw = (m->w < 160) ? 160 : ((m->w > 308) ? 308 : m->w);
        int32_t ch = (m->h < 40) ? 40 : m->h;
        kryon_fillRoundRect(m->x, sy, cw, ch, 6, C_PANEL);
        kryon_drawRoundRect(m->x, sy, cw, ch, 6, C_CYAN);
        kryon_fillRoundRect(m->x + 6, sy + 8, 46, 22, 4, m->isVideo ? C_BLUE : C_DKGREEN);
        kryon_setTextColor(C_WHITE, m->isVideo ? C_BLUE : C_DKGREEN);
        kryon_drawString(m->isVideo ? "VIDEO" : "AUDIO", m->x + 12, sy + 15, 1);
        kryon_setTextColor(C_WHITE, C_PANEL);
        char tDisp[32]; s_copy(tDisp, m->title, sizeof(tDisp));
        kryon_drawString(tDisp, m->x + 58, sy + 8, 1);
        kryon_setTextColor(C_CYAN, C_PANEL);
        kryon_drawString("Tap to Open Lite Player", m->x + 58, sy + 22, 1);
    }

    if (g_totalH > 207) {
        int32_t vpH = SH - 33;
        int32_t barH = (vpH * vpH) / g_totalH;
        if (barH < 14) barH = 14;
        int32_t maxScr = g_totalH - vpH;
        int32_t barY = 33 + (g_scrollY * (vpH - barH)) / (maxScr > 0 ? maxScr : 1);
        kryon_fillRect(SW - 3, 33, 3, vpH, C_PANEL);
        kryon_fillRect(SW - 3, barY, 3, barH, C_CYAN);
    }

    drawTopChrome();
    endFrame();
}

static int32_t fetchVideoFrame(int32_t tSec) {
    char idStr[8], tStr[8];
    u32_to_str(g_mId, idStr);
    u32_to_str((uint32_t)(tSec < 0 ? 0 : tSec), tStr);
    char url[256]; s_copy(url, g_proxyUrl, sizeof(url));
    s_cat(url, "/media/vpack?id=", sizeof(url)); s_cat(url, idStr, sizeof(url));
    s_cat(url, "&t=", sizeof(url)); s_cat(url, tStr, sizeof(url));
    s_cat(url, "&n=8", sizeof(url));

    g_vPackCount = 0; g_vPackIdx = 0;
    if (kryon_netDownloadFile(url, "vpack.bin") > 0) {
        int32_t flen = kryon_fsReadBinary("vpack.bin", (uint8_t*)g_netBuf, sizeof(g_netBuf));
        const uint8_t* b = (const uint8_t*)g_netBuf;
        if (flen > 5 && b[0] == 'V' && b[1] == 'P' && b[2] == 'K' && b[3] == '1') {
            uint8_t cnt = b[4];
            if (cnt > 8) cnt = 8;
            int32_t pos = 5;
            for (uint8_t i = 0; i < cnt && pos + 4 <= flen; i++) {
                uint32_t jlen = rdU32(b + pos); pos += 4;
                if (jlen == 0 || pos + (int32_t)jlen > flen) break;
                char fn[16], idxS[4];
                u32_to_str((uint32_t)i, idxS);
                s_copy(fn, "pv", sizeof(fn)); s_cat(fn, idxS, sizeof(fn)); s_cat(fn, ".jpg", sizeof(fn));
                if (kryon_fsWriteBinary(fn, b + pos, jlen) > 0) g_vPackCount++;
                pos += (int32_t)jlen;
            }
            if (g_vPackCount > 0) return 1;
        }
    }
    /* Fallback to single frame /media/vframe if vpack fails */
    char vfUrl[256]; s_copy(vfUrl, g_proxyUrl, sizeof(vfUrl));
    s_cat(vfUrl, "/media/vframe?id=", sizeof(vfUrl)); s_cat(vfUrl, idStr, sizeof(vfUrl));
    s_cat(vfUrl, "&t=", sizeof(vfUrl)); s_cat(vfUrl, tStr, sizeof(vfUrl));
    if (kryon_netDownloadFile(vfUrl, "pv0.jpg") > 0) {
        g_vPackCount = 1;
        return 1;
    }
    return 0;
}

static uint8_t g_mIsWav = 0;

static void replayMediaAudio(void) {
    kryon_speakerSetVolume(g_mVol);
    if (g_mIsWav) kryon_speakerPlayWav("pmedia.wav");
    else kryon_speakerPlayMp3("pmedia.mp3");
}

static int32_t downloadAndPlayAudio(const char* aUrl) {
    if (kryon_fsExists("pmedia.bin")) kryon_fsDelete("pmedia.bin");
    if (kryon_fsExists("pmedia.wav")) kryon_fsDelete("pmedia.wav");
    if (kryon_fsExists("pmedia.mp3")) kryon_fsDelete("pmedia.mp3");
    if (kryon_netDownloadFile(aUrl, "pmedia.bin") <= 0) return 0;
    uint8_t hdr[4] = {0, 0, 0, 0};
    if (kryon_fsReadBinary("pmedia.bin", hdr, 4) < 4) return 0;
    g_mIsWav = (hdr[0] == 'R' && hdr[1] == 'I' && hdr[2] == 'F' && hdr[3] == 'F') ? 1 : 0;
    const char* dst = g_mIsWav ? "pmedia.wav" : "pmedia.mp3";
    if (kryon_fsRenameFile("pmedia.bin", dst) <= 0) return 0;
    replayMediaAudio();
    return 1;
}

static void openMediaPlayer(HitMedia* m) {
    kryon_speakerStop();
    if (kryon_fsExists("pvframe.jpg")) kryon_fsDelete("pvframe.jpg");
    g_mId = m->mid;
    g_mIsVideo = m->isVideo;
    g_mTimeSec = 0;
    g_mPlaying = 0;
    g_mPaused = 0;
    g_mHasFrame = 0;
    g_mHasAudio = 0;
    s_copy(g_mTitle, m->title, sizeof(g_mTitle));
    s_copy(g_mStat, "Loading...", sizeof(g_mStat));

    showLoadingProgress(30, g_mIsVideo ? "Loading Video..." : "Loading Audio...", g_mTitle);
    char idStr[8]; u32_to_str(g_mId, idStr);
    char aUrl[256]; s_copy(aUrl, g_proxyUrl, sizeof(aUrl));
    s_cat(aUrl, "/media/audio?id=", sizeof(aUrl)); s_cat(aUrl, idStr, sizeof(aUrl));

    if (g_mIsVideo) {
        g_mHasFrame = (uint8_t)fetchVideoFrame(0);
        showLoadingProgress(75, "Loading Audio Track...", g_mTitle);
        g_mHasAudio = (uint8_t)downloadAndPlayAudio(aUrl);
        g_mPlaying = (g_mHasFrame || g_mHasAudio) ? 1 : 0;
        s_copy(g_mStat, g_mPlaying ? "Playing" : "Stream Error", sizeof(g_mStat));
    } else {
        g_mHasAudio = (uint8_t)downloadAndPlayAudio(aUrl);
        if (g_mHasAudio) {
            g_mPlaying = 1;
            s_copy(g_mStat, g_mIsWav ? "Playing Audio (WAV)" : "Playing MP3", sizeof(g_mStat));
        } else {
            s_copy(g_mStat, "Audio Download Failed", sizeof(g_mStat));
        }
    }
    g_mLastTick = kryon_millis();
    g_scr = SCR_MEDIA;
    g_dirty = 1;
}

static void renderMediaScreen(void) {
    beginFrame(C_BG);
    drawTopChrome();

    if (g_mIsVideo) {
        kryon_fillRoundRect(36, 36, 248, 142, 6, C_PANEL);
        kryon_drawRoundRect(36, 36, 248, 142, 6, C_CYAN);
        if (g_mHasFrame && g_vPackCount > 0) {
            char fn[16], idxS[4];
            int32_t fi = (g_vPackIdx < g_vPackCount) ? g_vPackIdx : 0;
            u32_to_str((uint32_t)fi, idxS);
            s_copy(fn, "pv", sizeof(fn)); s_cat(fn, idxS, sizeof(fn)); s_cat(fn, ".jpg", sizeof(fn));
            int32_t jw = 240, jh = 136;
            if (!kryon_getImageInfo(fn, &jw, &jh) || jw <= 0 || jh <= 0) { jw = 240; jh = 136; }
            int32_t vx = 36 + (248 - jw) / 2;
            int32_t vy = 36 + (142 - jh) / 2;
            if (vx < 38) vx = 38;
            if (vy < 38) vy = 38;
            kryon_drawJPG(fn, vx, vy, 1);
            /* Re-stroke frame border so JPEG never bleeds over the frame */
            kryon_drawRoundRect(36, 36, 248, 142, 6, C_CYAN);
        } else {
            kryon_setTextColor(C_MUTED, C_PANEL);
            kryon_drawString("No Video Frame", 104, 100, 2);
        }
        // Time badge
        char tStr[12]; u32_to_str((uint32_t)g_mTimeSec, tStr); s_cat(tStr, "s", sizeof(tStr));
        kryon_fillRoundRect(236, 40, 44, 18, 4, C_BG);
        kryon_setTextColor(C_CYAN, C_BG); kryon_drawString(tStr, 244, 45, 1);

        // Video Controls: [-5s] [Play/Pause] [+5s] [Back]
        kryon_fillRoundRect(10, 186, 68, 36, 6, C_CARD);
        kryon_setTextColor(C_WHITE, C_CARD); kryon_drawString("<< 5s", 24, 200, 1);

        kryon_fillRoundRect(84, 186, 86, 36, 6, g_mPlaying && !g_mPaused ? C_AMBER : C_DKGREEN);
        kryon_setTextColor(C_WHITE, g_mPlaying && !g_mPaused ? C_AMBER : C_DKGREEN);
        kryon_drawString(g_mPlaying && !g_mPaused ? "PAUSE" : "PLAY", 108, 196, 2);

        kryon_fillRoundRect(176, 186, 68, 36, 6, C_CARD);
        kryon_setTextColor(C_WHITE, C_CARD); kryon_drawString("5s >>", 190, 200, 1);

        kryon_fillRoundRect(250, 186, 60, 36, 6, C_RED);
        kryon_setTextColor(C_WHITE, C_RED); kryon_drawString("BACK", 264, 196, 2);
    } else {
        kryon_fillRoundRect(14, 42, SW - 28, 76, 8, C_PANEL);
        kryon_drawRoundRect(14, 42, SW - 28, 76, 8, C_CYAN);
        kryon_setTextColor(C_CYAN, C_PANEL); kryon_drawString("LITE AUDIO PLAYER", 24, 52, 1);
        kryon_setTextColor(C_WHITE, C_PANEL);
        char tDisp[28]; s_copy(tDisp, g_mTitle, sizeof(tDisp));
        kryon_drawString(tDisp, 24, 68, 2);
        kryon_setTextColor(g_mPlaying && !g_mPaused ? C_GREEN : C_AMBER, C_PANEL);
        kryon_drawString(g_mStat, 24, 96, 1);

        char vStr[16]; s_copy(vStr, "Vol: ", sizeof(vStr));
        char vn[6]; u32_to_str((uint32_t)g_mVol, vn); s_cat(vStr, vn, sizeof(vStr)); s_cat(vStr, "%", sizeof(vStr));
        kryon_setTextColor(C_MUTED, C_PANEL); kryon_drawString(vStr, SW - 84, 96, 1);

        kryon_fillRoundRect(14, 128, 92, 40, 6, g_mPlaying && !g_mPaused ? C_AMBER : C_DKGREEN);
        kryon_setTextColor(C_WHITE, g_mPlaying && !g_mPaused ? C_AMBER : C_DKGREEN);
        kryon_drawString(g_mPlaying && !g_mPaused ? "PAUSE" : "PLAY", 34, 140, 2);

        kryon_fillRoundRect(114, 128, 66, 40, 6, C_CARD);
        kryon_setTextColor(C_WHITE, C_CARD); kryon_drawString("STOP", 128, 140, 2);

        kryon_fillRoundRect(188, 128, 54, 40, 6, C_CARD);
        kryon_setTextColor(C_WHITE, C_CARD); kryon_drawString("VOL-", 200, 144, 1);

        kryon_fillRoundRect(250, 128, 56, 40, 6, C_CARD);
        kryon_setTextColor(C_WHITE, C_CARD); kryon_drawString("VOL+", 263, 144, 1);

        kryon_fillRoundRect(14, SH - 46, SW - 28, 34, 6, C_RED);
        kryon_setTextColor(C_WHITE, C_RED); kryon_drawString("BACK TO WEBPAGE", 82, SH - 37, 2);
    }
    endFrame();
}

int main(void) {
    SW = kryon_screenWidth();
    SH = kryon_screenHeight();
    if (SW <= 0) SW = 320;
    if (SH <= 0) SH = 240;

    g_useSprite = kryon_createSprite(SW, SH);
    loadProxyConfig();
    loadHomeConfig();
    initUserAgent();
    loadHistoryJson();
    renderHomeScreen();
    if (g_homeMode == 1 && kryon_netIsConnected()) openHomePage();

    int32_t hasTb = kryon_deviceHasTrackball();
    if (hasTb) kryon_trackballReset();

    int32_t wasTouched = 0, dragStartY = 0, dragStartX = 0, lastY = 0, dragging = 0, velY = 0;

    while (!kryon_shouldExit()) {
        int32_t rendered = 0;
        if (g_dirty) {
            if (g_scr == SCR_HOME) renderHomeScreen();
            else if (g_scr == SCR_PROXY) renderProxyScreen();
            else if (g_scr == SCR_MEDIA) renderMediaScreen();
            else if (g_scr == SCR_HISTORY) renderHistoryScreen();
            else renderPageScreen(dragging || (velY != 0));
            g_dirty = 0;
            rendered = 1;
        }

        if (g_scr == SCR_MEDIA && g_mPlaying && !g_mPaused) {
            if (g_mIsVideo) {
                uint32_t now = kryon_millis();
                if (now - g_mLastTick >= 180) {
                    g_mLastTick = now;
                    g_vPackIdx++;
                    if (g_vPackIdx >= g_vPackCount) {
                        g_mTimeSec += 2;
                        if (fetchVideoFrame(g_mTimeSec)) g_mHasFrame = 1;
                        g_mLastTick = kryon_millis();
                    }
                    g_dirty = 1;
                }
            } else if (g_mHasAudio && !kryon_speakerIsPlaying()) {
                g_mPlaying = 0;
                s_copy(g_mStat, "Playback Complete", sizeof(g_mStat));
                g_dirty = 1;
            }
        }

        int32_t tx = 0, ty = 0;
        int32_t touched = kryon_getTouch(&tx, &ty);

        if (touched && !wasTouched) {
            dragStartX = tx; dragStartY = ty; lastY = ty; dragging = 0; velY = 0;
        } else if (touched && wasTouched) {
            if (g_scr == SCR_PAGE && !g_menuOpen && dragStartY > 34) {
                int32_t dy = ty - lastY, diff = ty - dragStartY;
                if (diff > 6 || diff < -6) dragging = 1;
                if (dragging && (dy >= 6 || dy <= -6)) {
                    g_scrollY -= dy;
                    velY = -dy;
                    int32_t maxScr = g_totalH - (SH - 33);
                    if (maxScr < 0) maxScr = 0;
                    if (g_scrollY < 0) { g_scrollY = 0; velY = 0; }
                    if (g_scrollY > maxScr) { g_scrollY = maxScr; velY = 0; }
                    lastY = ty;
                    g_dirty = 1;
                }
            } else if (g_scr == SCR_HISTORY && !g_menuOpen && dragStartY >= 68 && g_savedHistCount > 0) {
                int32_t maxRows = (SH - 72) / 40;
                if (maxRows < 1) maxRows = 1;
                int32_t maxHScr = g_savedHistCount - maxRows;
                if (maxHScr > 0) {
                    if (dragStartX >= SW - 20) {
                        dragging = 1;
                        int32_t sbY = 68, sbH = SH - 76;
                        int32_t relY = ty - sbY;
                        if (relY < 0) relY = 0;
                        if (relY > sbH) relY = sbH;
                        g_histScroll = (relY * maxHScr + sbH / 2) / sbH;
                        if (g_histScroll > maxHScr) g_histScroll = maxHScr;
                        g_dirty = 1;
                    } else {
                        int32_t diff = ty - dragStartY;
                        if (diff > 10 || diff < -10) dragging = 1;
                        if (dragging) {
                            int32_t step = (lastY - ty) / 28;
                            if (step != 0) {
                                g_histScroll += step;
                                if (g_histScroll < 0) g_histScroll = 0;
                                if (g_histScroll > maxHScr) g_histScroll = maxHScr;
                                lastY = ty;
                                g_dirty = 1;
                            }
                        }
                    }
                }
            }
        } else if (!touched && wasTouched) {
            if (dragging) {
                dragging = 0;
                g_dirty = 1;
            } else if (g_menuOpen) {
                int32_t mx = SW - 134, my = 34, mw = 122;
                g_menuOpen = 0;
                if (hit(dragStartX, dragStartY, mx + 6, my + 6, mw - 12, 26)) {
                    g_scr = SCR_PROXY; g_dirty = 1;
                } else if (hit(dragStartX, dragStartY, mx + 6, my + 38, mw - 12, 26)) {
                    g_histScroll = 0; g_scr = SCR_HISTORY; g_dirty = 1;
                } else if (hit(dragStartX, dragStartY, mx + 6, my + 70, mw - 12, 26)) {
                    openHomePage();
                } else {
                    g_dirty = 1;
                }
            } else if (dragStartY <= 32) {
                if (hit(dragStartX, dragStartY, SW - 64, 4, 26, 24)) { g_menuOpen = !g_menuOpen; g_dirty = 1; }
                else if (hit(dragStartX, dragStartY, SW - 94, 4, 26, 24)) { openHomePage(); }
                else if (hit(dragStartX, dragStartY, 4, 4, 24, 24) && g_histIdx > 0) {
                    g_histIdx--; navigateTo(g_history[g_histIdx], 0);
                } else if (hit(dragStartX, dragStartY, 30, 4, 24, 24) && g_histIdx + 1 < g_histLen) {
                    g_histIdx++; navigateTo(g_history[g_histIdx], 0);
                } else if (hit(dragStartX, dragStartY, 58, 4, SW - 156, 24)) {
                    char inp[URL_LEN]; inp[0] = '\0';
                    if (kryon_prompt(g_curUrl, "Enter URL or Search:", URL_LEN - 1, inp, sizeof(inp)) > 0 && inp[0]) navigateTo(inp, 1);
                    else g_dirty = 1;
                }
            } else if (g_scr == SCR_HOME) {
                if (hit(dragStartX, dragStartY, SW - 134, 46, 54, 28)) { g_histScroll = 0; g_scr = SCR_HISTORY; g_dirty = 1; }
                else if (hit(dragStartX, dragStartY, SW - 74, 46, 56, 28)) { g_scr = SCR_PROXY; g_dirty = 1; }
                else if (hit(dragStartX, dragStartY, 10, 88, SW - 20, 34)) {
                    char inp[URL_LEN]; inp[0] = '\0';
                    if (kryon_prompt("", "Enter URL or Search:", URL_LEN - 1, inp, sizeof(inp)) > 0 && inp[0]) navigateTo(inp, 1);
                    else g_dirty = 1;
                } else {
                    int32_t colW = (SW - 28) / 2;
                    for (int i = 0; i < 4; i++) {
                        int32_t bx = (i & 1) ? (18 + colW) : 10, by = 144 + (i >> 1) * 44;
                        if (hit(dragStartX, dragStartY, bx, by, colW, 38)) { navigateTo(BM_URLS[i], 1); break; }
                    }
                }
            } else if (g_scr == SCR_HISTORY) {
                if (hit(dragStartX, dragStartY, SW - 144, 38, 52, 24)) {
                    g_scr = (g_boxCount > 0 || g_textCount > 0) ? SCR_PAGE : SCR_HOME; g_dirty = 1;
                } else if (hit(dragStartX, dragStartY, SW - 86, 38, 76, 24)) {
                    clearSavedHistory(); g_dirty = 1;
                } else {
                    int32_t maxRows = (SH - 72) / 40;
                    if (maxRows < 1) maxRows = 1;
                    int32_t maxHScr = g_savedHistCount - maxRows;
                    if (maxHScr < 0) maxHScr = 0;
                    int32_t hasSb = (g_savedHistCount > maxRows);
                    if (hasSb && dragStartX >= SW - 20 && dragStartY >= 68) {
                        int32_t sbY = 68, sbH = SH - 76;
                        int32_t relY = dragStartY - sbY;
                        if (relY < 0) relY = 0;
                        if (relY > sbH) relY = sbH;
                        g_histScroll = (relY * maxHScr + sbH / 2) / sbH;
                        if (g_histScroll > maxHScr) g_histScroll = maxHScr;
                        g_dirty = 1;
                    } else {
                        int32_t delX  = hasSb ? (SW - 46) : (SW - 38);
                        int32_t cardW = hasSb ? (SW - 28) : (SW - 20);
                        for (int32_t r = 0; r < maxRows && (g_histScroll + r) < g_savedHistCount; r++) {
                            int32_t idx = g_histScroll + r;
                            int32_t ry = 68 + r * 40;
                            if (hit(dragStartX, dragStartY, delX, ry + 6, 24, 24)) {
                                deleteSavedHistoryAt(idx); g_dirty = 1; break;
                            } else if (hit(dragStartX, dragStartY, 10, ry, cardW - 30, 36)) {
                                char urlCopy[URL_LEN]; s_copy(urlCopy, g_savedHist[idx].url, URL_LEN);
                                navigateTo(urlCopy, 1); break;
                            }
                        }
                    }
                }
            } else if (g_scr == SCR_PROXY) {
                int32_t hw2 = (SW - 26) / 2;
                if (hit(dragStartX, dragStartY, 10, 72, hw2, 32)) {
                    if (!kryon_netIsConnected()) {
                        s_copy(g_proxyStatus, "Error: WiFi not connected", sizeof(g_proxyStatus));
                        g_proxyStatCol = C_RED;
                    } else {
                        showLoadingProgress(30, "Testing Connection...", "Pinging cloud proxy...");
                        char pingUrl[224]; s_copy(pingUrl, g_proxyUrl, sizeof(pingUrl));
                        s_cat(pingUrl, "/ping", sizeof(pingUrl));
                        char resp[64]; resp[0] = '\0';
                        int32_t st = kryon_netGet(pingUrl, resp, sizeof(resp));
                        if (st <= 0 || !s_starts(resp, "OK|")) {
                            showLoadingProgress(65, "Waking Server...", "Retrying connection...");
                            kryon_delay(250);
                            resp[0] = '\0';
                            st = kryon_netGet(pingUrl, resp, sizeof(resp));
                        }
                        if (st > 0 && s_starts(resp, "OK|")) {
                            s_copy(g_proxyStatus, "Connected: ", sizeof(g_proxyStatus));
                            s_cat(g_proxyStatus, resp, sizeof(g_proxyStatus));
                            g_proxyStatCol = C_GREEN;
                        } else {
                            char eStr[12];
                            if (st < 0) { s_copy(eStr, "-", sizeof(eStr)); char t[10]; u32_to_str((uint32_t)(-st), t); s_cat(eStr, t, sizeof(eStr)); }
                            else u32_to_str((uint32_t)st, eStr);
                            s_copy(g_proxyStatus, "Connection Failed (", sizeof(g_proxyStatus));
                            s_cat(g_proxyStatus, eStr, sizeof(g_proxyStatus));
                            s_cat(g_proxyStatus, ")", sizeof(g_proxyStatus));
                            g_proxyStatCol = C_RED;
                        }
                    }
                    g_dirty = 1;
                } else if (hit(dragStartX, dragStartY, 16 + hw2, 72, hw2, 32)) {
                    int32_t cnt = clearBrowserCache();
                    char cStr[8]; u32_to_str((uint32_t)cnt, cStr);
                    s_copy(g_proxyStatus, "Cleared ", sizeof(g_proxyStatus));
                    s_cat(g_proxyStatus, cStr, sizeof(g_proxyStatus));
                    s_cat(g_proxyStatus, " cached files!", sizeof(g_proxyStatus));
                    g_proxyStatCol = C_GREEN;
                    g_dirty = 1;
                } else if (hit(dragStartX, dragStartY, 10, 128, hw2, 30)) {
                    g_homeMode = 0; saveHomeConfig();
                    s_copy(g_proxyStatus, "Home: Browser Default", sizeof(g_proxyStatus));
                    g_proxyStatCol = C_CYAN; g_dirty = 1;
                } else if (hit(dragStartX, dragStartY, 16 + hw2, 128, hw2, 30)) {
                    g_homeMode = 1; saveHomeConfig();
                    s_copy(g_proxyStatus, "Home: Server Default (/home)", sizeof(g_proxyStatus));
                    g_proxyStatCol = C_CYAN;
                    openHomePage();
                } else if (hit(dragStartX, dragStartY, 10, SH - 38, SW - 20, 30)) {
                    g_scr = (g_boxCount > 0 || g_textCount > 0) ? SCR_PAGE : SCR_HOME; g_dirty = 1;
                }
            } else if (g_scr == SCR_MEDIA) {
                if (g_mIsVideo) {
                    if (hit(dragStartX, dragStartY, 10, 186, 68, 36)) {
                        g_mTimeSec = (g_mTimeSec >= 5) ? (g_mTimeSec - 5) : 0;
                        if (fetchVideoFrame(g_mTimeSec)) g_mHasFrame = 1;
                        g_dirty = 1;
                    } else if (hit(dragStartX, dragStartY, 84, 186, 86, 36)) {
                        if (!g_mPlaying) { g_mPlaying = 1; g_mPaused = 0; if (g_mHasAudio) kryon_speakerResume(); }
                        else { g_mPaused = !g_mPaused; if (g_mHasAudio) { if (g_mPaused) kryon_speakerPause(); else kryon_speakerResume(); } }
                        g_mLastTick = kryon_millis();
                        g_dirty = 1;
                    } else if (hit(dragStartX, dragStartY, 176, 186, 68, 36)) {
                        g_mTimeSec += 5;
                        if (fetchVideoFrame(g_mTimeSec)) g_mHasFrame = 1;
                        g_dirty = 1;
                    } else if (hit(dragStartX, dragStartY, 250, 186, 60, 36)) {
                        kryon_speakerStop(); g_mPlaying = 0; g_scr = SCR_PAGE; g_dirty = 1;
                    }
                } else {
                    if (hit(dragStartX, dragStartY, 14, 128, 92, 40)) {
                        if (!g_mPlaying && g_mHasAudio) {
                            replayMediaAudio(); g_mPlaying = 1; g_mPaused = 0; s_copy(g_mStat, "Playing Audio", sizeof(g_mStat));
                        } else if (g_mPlaying) {
                            g_mPaused = !g_mPaused;
                            if (g_mPaused) { kryon_speakerPause(); s_copy(g_mStat, "Paused", sizeof(g_mStat)); }
                            else { kryon_speakerResume(); s_copy(g_mStat, "Playing MP3", sizeof(g_mStat)); }
                        }
                        g_dirty = 1;
                    } else if (hit(dragStartX, dragStartY, 114, 128, 66, 40)) {
                        kryon_speakerStop(); g_mPlaying = 0; g_mPaused = 0; s_copy(g_mStat, "Stopped", sizeof(g_mStat)); g_dirty = 1;
                    } else if (hit(dragStartX, dragStartY, 188, 128, 54, 40)) {
                        g_mVol = (g_mVol >= 15) ? (g_mVol - 15) : 0; kryon_speakerSetVolume(g_mVol); g_dirty = 1;
                    } else if (hit(dragStartX, dragStartY, 250, 128, 56, 40)) {
                        g_mVol = (g_mVol <= 85) ? (g_mVol + 15) : 100; kryon_speakerSetVolume(g_mVol); g_dirty = 1;
                    } else if (hit(dragStartX, dragStartY, 14, SH - 46, SW - 28, 34)) {
                        kryon_speakerStop(); g_mPlaying = 0; g_scr = SCR_PAGE; g_dirty = 1;
                    }
                }
            } else if (g_scr == SCR_PAGE) {
                int32_t docX = dragStartX;
                int32_t docY = (dragStartY - 33) + g_scrollY;
                int handled = 0;

                for (int i = 0; i < g_mediaCount; i++) {
                    HitMedia* m = &g_medias[i];
                    int32_t cw = (m->w < 160) ? 160 : ((m->w > 308) ? 308 : m->w);
                    int32_t ch = (m->h < 40) ? 40 : m->h;
                    if (docX >= m->x && docX <= m->x + cw && docY >= m->y && docY <= m->y + ch) {
                        openMediaPlayer(m);
                        handled = 1; break;
                    }
                }

                for (int i = 0; i < g_inputCount; i++) {
                    HitInput* inp = &g_inputs[i];
                    if (docX >= inp->x && docX <= inp->x + inp->w &&
                        docY >= inp->y && docY <= inp->y + inp->h) {
                        char q[128]; q[0] = '\0';
                        if (kryon_prompt("", inp->ph, 120, q, sizeof(q)) > 0) {
                            char encQ[256]; urlEncode(q, encQ, sizeof(encQ));
                            char idStr[8]; u32_to_str(inp->kid, idStr);
                            char actPath[320]; s_copy(actPath, "/type?kid=", sizeof(actPath));
                            s_cat(actPath, idStr, sizeof(actPath));
                            s_cat(actPath, "&submit=", sizeof(actPath));
                            s_cat(actPath, inp->autoSub ? "1" : "0", sizeof(actPath));
                            s_cat(actPath, "&val=", sizeof(actPath));
                            s_cat(actPath, encQ, sizeof(actPath));
                            sendProxyAction(actPath, inp->autoSub ? "Submitting..." : "Updating Field...");
                        } else g_dirty = 1;
                        handled = 1; break;
                    }
                }

                if (!handled) {
                    for (int i = 0; i < g_actCount; i++) {
                        HitAct* a = &g_acts[i];
                        if (docX >= a->x && docX <= a->x + a->w &&
                            docY >= a->y && docY <= a->y + a->h) {
                            char idStr[8]; u32_to_str(a->kid, idStr);
                            char actPath[64]; s_copy(actPath, "/click?kid=", sizeof(actPath));
                            s_cat(actPath, idStr, sizeof(actPath));
                            sendProxyAction(actPath, "Running Action...");
                            handled = 1; break;
                        }
                    }
                }

                if (!handled) {
                    for (int i = 0; i < g_linkCount; i++) {
                        HitLink* l = &g_links[i];
                        if (docX >= l->x && docX <= l->x + l->w &&
                            docY >= l->y && docY <= l->y + l->h) {
                            navigateTo(l->url, 1);
                            break;
                        }
                    }
                }
            }
        }
        wasTouched = touched;

        if (!touched && !dragging && velY != 0 && g_scr == SCR_PAGE) {
            g_scrollY += velY;
            int32_t maxScr = g_totalH - (SH - 33);
            if (maxScr < 0) maxScr = 0;
            if (g_scrollY <= 0) { g_scrollY = 0; velY = 0; }
            else if (g_scrollY >= maxScr) { g_scrollY = maxScr; velY = 0; }
            else {
                velY = (velY * 62) / 100;
                if (velY > -3 && velY < 3) velY = 0;
            }
            g_dirty = 1;
        }

        if (hasTb && (g_scr == SCR_PAGE || g_scr == SCR_HISTORY)) {
            int32_t tdx = 0, tdy = 0;
            kryon_trackballGetDelta(&tdx, &tdy);
            if (tdy != 0) {
                if (g_scr == SCR_HISTORY) {
                    int32_t maxRows = (SH - 72) / 40;
                    int32_t maxHS = g_savedHistCount - maxRows;
                    if (maxHS < 0) maxHS = 0;
                    g_histScroll += (tdy > 0) ? 1 : -1;
                    if (g_histScroll < 0) g_histScroll = 0;
                    if (g_histScroll > maxHS) g_histScroll = maxHS;
                    g_dirty = 1;
                } else {
                    g_scrollY += tdy * 24;
                    int32_t maxScr = g_totalH - (SH - 33);
                    if (maxScr < 0) maxScr = 0;
                    if (g_scrollY < 0) g_scrollY = 0;
                    if (g_scrollY > maxScr) g_scrollY = maxScr;
                    g_dirty = 1;
                }
            }
        }
        if (kryon_kbHasKey()) {
            int32_t k = kryon_kbGetKey();
            if (k == 27 || k == 'q' || k == 'Q') break;
            if (g_scr == SCR_PAGE) {
                int32_t maxScr = g_totalH - (SH - 33);
                if (maxScr < 0) maxScr = 0;
                if (k == 0xB5 || k == 'w') { g_scrollY -= 40; if (g_scrollY < 0) g_scrollY = 0; g_dirty = 1; }
                if (k == 0xB6 || k == 's') { g_scrollY += 40; if (g_scrollY > maxScr) g_scrollY = maxScr; g_dirty = 1; }
            }
        }
        if (!rendered) kryon_delay((dragging || velY != 0) ? 10 : 20);
    }

    if (g_useSprite) kryon_deleteSprite();
    return 0;
}
