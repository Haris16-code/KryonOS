#include "../../../sdk/kryon_wasm.h"

// Kryon RGB Light Controller (WAMR .wasm)
// Features:
//  - R / G / B / Brightness touch-drag sliders
//  - 8 instant color swatches + live #RRGGBB preview
//  - 5 real-time effects: Static, Rainbow, Breathe, Strobe, Police
//  - 3 effect speeds (Slow / Med / Fast) + Master Power toggle
//  - Persisted settings in rgb_cfg.txt

#define C_BG      0x0821
#define C_HEADER  0x10A2
#define C_PANEL   0x10C3
#define C_CARD    0x18E4
#define C_BORDER  0x3186
#define C_TEXT    0xFFFF
#define C_MUTED   0x94B2
#define C_CYAN    0x07FF
#define C_GREEN   0x07E0
#define C_DKGREEN 0x0320
#define C_RED     0xF800
#define C_DKRED   0x8800
#define C_BLUE    0x1B3F

enum {
    FX_STATIC = 0,
    FX_RAINBOW = 1,
    FX_BREATHE = 2,
    FX_STROBE = 3,
    FX_POLICE = 4,
    FX_COUNT = 5
};

static const char* FX_NAMES[FX_COUNT] = { "Static", "Rainbow", "Breathe", "Strobe", "Police" };
static const char* SPD_NAMES[3] = { "Slow", "Med", "Fast" };

typedef struct {
    uint8_t r, g, b;
    const char* name;
} Preset;

static const Preset PRESETS[8] = {
    {   0,   0,   0, "Off" },
    { 255, 160,  40, "Warm" },
    { 255, 255, 255, "White" },
    { 255,   0,   0, "Red" },
    {   0, 255,   0, "Green" },
    {   0,  80, 255, "Blue" },
    {   0, 255, 255, "Cyan" },
    { 200,   0, 255, "Purple" }
};

static void appendStr(char* dst, int* pos, int maxLen, const char* s) {
    while (s && *s && *pos < maxLen - 1) dst[(*pos)++] = *s++;
    dst[*pos] = '\0';
}
static void appendUInt(char* dst, int* pos, int maxLen, uint32_t v) {
    char tmp[12]; int n = 0;
    if (v == 0) tmp[n++] = '0';
    while (v > 0 && n < 12) { tmp[n++] = (char)('0' + (v % 10)); v /= 10; }
    while (n > 0 && *pos < maxLen - 1) dst[(*pos)++] = tmp[--n];
    dst[*pos] = '\0';
}
static void appendHexByte(char* dst, int* pos, int maxLen, uint8_t v) {
    const char* hex = "0123456789ABCDEF";
    if (*pos < maxLen - 1) dst[(*pos)++] = hex[(v >> 4) & 0x0F];
    if (*pos < maxLen - 1) dst[(*pos)++] = hex[v & 0x0F];
    dst[*pos] = '\0';
}
static int hit(int32_t tx, int32_t ty, int32_t x, int32_t y, int32_t w, int32_t h) {
    return (tx >= x && tx <= x + w && ty >= y && ty <= y + h);
}

static void hsvToRgb(float hDeg, uint8_t* r, uint8_t* g, uint8_t* b) {
    while (hDeg >= 360.0f) hDeg -= 360.0f;
    while (hDeg < 0.0f) hDeg += 360.0f;
    float s = hDeg / 60.0f;
    int sector = (int)s;
    float f = s - (float)sector;
    uint8_t up = (uint8_t)(f * 255.0f);
    uint8_t dn = (uint8_t)((1.0f - f) * 255.0f);
    switch (sector) {
        case 0: *r = 255; *g = up;  *b = 0;   break;
        case 1: *r = dn;  *g = 255; *b = 0;   break;
        case 2: *r = 0;   *g = 255; *b = up;  break;
        case 3: *r = 0;   *g = dn;  *b = 255; break;
        case 4: *r = up;  *g = 0;   *b = 255; break;
        default:*r = 255; *g = 0;   *b = dn;  break;
    }
}

typedef struct {
    uint8_t r, g, b;
    uint8_t bright; // 0..100
    uint8_t fx;     // 0..FX_COUNT-1
    uint8_t speed;  // 0..2
    uint8_t power;  // 0/1
} RgbConfig;

static RgbConfig g_cfg = { 0, 220, 255, 80, FX_STATIC, 1, 1 };

static void loadCfg(void) {
    char buf[40];
    buf[0] = '\0';
    if (!kryon_fsExists("rgb_cfg.txt") || kryon_fsReadText("rgb_cfg.txt", buf, sizeof(buf)) <= 0) return;
    int vals[7] = { 0 };
    int idx = 0, cur = 0, hasDig = 0;
    for (int i = 0; buf[i] && idx < 7; i++) {
        if (buf[i] >= '0' && buf[i] <= '9') {
            cur = cur * 10 + (buf[i] - '0');
            hasDig = 1;
        } else if (buf[i] == ',' && hasDig) {
            vals[idx++] = cur; cur = 0; hasDig = 0;
        }
    }
    if (hasDig && idx < 7) vals[idx++] = cur;
    if (idx == 7) {
        g_cfg.r      = (uint8_t)(vals[0] > 255 ? 255 : vals[0]);
        g_cfg.g      = (uint8_t)(vals[1] > 255 ? 255 : vals[1]);
        g_cfg.b      = (uint8_t)(vals[2] > 255 ? 255 : vals[2]);
        g_cfg.bright = (uint8_t)(vals[3] > 100 ? 100 : vals[3]);
        g_cfg.fx     = (uint8_t)(vals[4] >= FX_COUNT ? 0 : vals[4]);
        g_cfg.speed  = (uint8_t)(vals[5] > 2 ? 1 : vals[5]);
        g_cfg.power  = (uint8_t)(vals[6] ? 1 : 0);
    }
}

static void saveCfg(void) {
    char buf[40];
    int p = 0;
    appendUInt(buf, &p, sizeof(buf), g_cfg.r);      appendStr(buf, &p, sizeof(buf), ",");
    appendUInt(buf, &p, sizeof(buf), g_cfg.g);      appendStr(buf, &p, sizeof(buf), ",");
    appendUInt(buf, &p, sizeof(buf), g_cfg.b);      appendStr(buf, &p, sizeof(buf), ",");
    appendUInt(buf, &p, sizeof(buf), g_cfg.bright); appendStr(buf, &p, sizeof(buf), ",");
    appendUInt(buf, &p, sizeof(buf), g_cfg.fx);     appendStr(buf, &p, sizeof(buf), ",");
    appendUInt(buf, &p, sizeof(buf), g_cfg.speed);  appendStr(buf, &p, sizeof(buf), ",");
    appendUInt(buf, &p, sizeof(buf), g_cfg.power);
    kryon_fsWriteText("rgb_cfg.txt", buf);
}

int main(void) {
    const int32_t sw = kryon_screenWidth();
    const int32_t sh = kryon_screenHeight();
    const int hasSprite = kryon_createSprite(sw, sh);
    if (hasSprite) kryon_bindSprite(1);

    const int hasRgb = kryon_deviceHasRGB();
    loadCfg();

    const int32_t m = 8;
    const int32_t hdrH = 26;
    const int32_t prevY = hdrH + 4;
    const int32_t prevH = 38;
    const int32_t sldX = m + 38;
    const int32_t sldW = sw - sldX - m - 34;
    const int32_t sldStartY = prevY + prevH + 6;
    const int32_t sldStepY = 22;
    const int32_t swatchY = sldStartY + sldStepY * 4 + 4;
    const int32_t ctrlY = sh - 34;

    int prevTouch = 0;
    int activeSlider = -1; // 0=R, 1=G, 2=B, 3=Bright
    int cfgDirty = 0;
    uint32_t lastLedMs = 0;
    uint8_t lastOutR = 255, lastOutG = 255, lastOutB = 255;
    int ledSynced = 0;

    while (!kryon_shouldExit()) {
        const uint32_t now = kryon_millis();

        // 1. Touch handling (supports drag on sliders)
        int32_t tx = 0, ty = 0;
        const int touched = kryon_getTouch(&tx, &ty);
        if (touched) {
            if (!prevTouch) {
                activeSlider = -1;
                // Power button in header
                if (hit(tx, ty, sw - 64, 3, 56, 20)) {
                    g_cfg.power = !g_cfg.power;
                    cfgDirty = 1;
                }
                // Check 4 sliders
                for (int s = 0; s < 4; s++) {
                    int32_t sy = sldStartY + s * sldStepY;
                    if (ty >= sy - 3 && ty <= sy + 19 && tx >= sldX - 8 && tx <= sldX + sldW + 8) {
                        activeSlider = s;
                        break;
                    }
                }
                // Presets row (8 swatches)
                if (activeSlider < 0 && ty >= swatchY && ty <= swatchY + 24) {
                    int32_t swW = (sw - m * 2 - 7 * 4) / 8;
                    for (int i = 0; i < 8; i++) {
                        int32_t sx = m + i * (swW + 4);
                        if (hit(tx, ty, sx, swatchY, swW, 24)) {
                            g_cfg.r = PRESETS[i].r;
                            g_cfg.g = PRESETS[i].g;
                            g_cfg.b = PRESETS[i].b;
                            g_cfg.power = (i == 0) ? 0 : 1;
                            if (i > 0 && g_cfg.fx == FX_POLICE) g_cfg.fx = FX_STATIC;
                            cfgDirty = 1;
                            break;
                        }
                    }
                }
                // Bottom bar: [Effect] [Speed]
                if (activeSlider < 0 && ty >= ctrlY && ty <= sh - 4) {
                    int32_t bw = (sw - m * 2 - 8) / 2;
                    if (tx < m + bw) {
                        g_cfg.fx = (g_cfg.fx + 1) % FX_COUNT;
                        if (!g_cfg.power) g_cfg.power = 1;
                        cfgDirty = 1;
                    } else {
                        g_cfg.speed = (g_cfg.speed + 1) % 3;
                        cfgDirty = 1;
                    }
                }
            }
            if (activeSlider >= 0) {
                int32_t rel = tx - sldX;
                if (rel < 0) rel = 0;
                if (rel > sldW) rel = sldW;
                if (activeSlider < 3) {
                    uint8_t v = (uint8_t)((rel * 255) / (sldW > 0 ? sldW : 1));
                    if (activeSlider == 0) g_cfg.r = v;
                    else if (activeSlider == 1) g_cfg.g = v;
                    else g_cfg.b = v;
                    g_cfg.power = 1;
                } else {
                    g_cfg.bright = (uint8_t)((rel * 100) / (sldW > 0 ? sldW : 1));
                }
                cfgDirty = 1;
            }
        } else {
            if (prevTouch && cfgDirty) {
                saveCfg();
                cfgDirty = 0;
            }
            activeSlider = -1;
        }
        prevTouch = touched;

        // 2. Keyboard shortcuts
        if (kryon_kbHasKey()) {
            const int32_t k = kryon_kbGetKey();
            if (k == ' ' || k == '\n' || k == '\r') { g_cfg.power = !g_cfg.power; saveCfg(); }
            else if (k == 'e' || k == 'E') { g_cfg.fx = (g_cfg.fx + 1) % FX_COUNT; g_cfg.power = 1; saveCfg(); }
            else if (k == 's' || k == 'S') { g_cfg.speed = (g_cfg.speed + 1) % 3; saveCfg(); }
            else if (k >= '1' && k <= '8') {
                int i = k - '1';
                g_cfg.r = PRESETS[i].r; g_cfg.g = PRESETS[i].g; g_cfg.b = PRESETS[i].b;
                g_cfg.power = (i == 0) ? 0 : 1;
                saveCfg();
            }
        }

        // 3. Compute active RGB output from effect + brightness
        uint8_t outR = 0, outG = 0, outB = 0;
        if (g_cfg.power) {
            float spdMul = (g_cfg.speed == 0) ? 0.5f : (g_cfg.speed == 1 ? 1.2f : 2.6f);
            float tSec = (float)now * 0.001f * spdMul;
            if (g_cfg.fx == FX_STATIC) {
                outR = g_cfg.r; outG = g_cfg.g; outB = g_cfg.b;
            } else if (g_cfg.fx == FX_RAINBOW) {
                hsvToRgb(tSec * 90.0f, &outR, &outG, &outB);
            } else if (g_cfg.fx == FX_BREATHE) {
                float s = (kryon_mathSin(tSec * 3.14159f) + 1.0f) * 0.5f;
                float k = 0.06f + 0.94f * (s * s);
                outR = (uint8_t)((float)g_cfg.r * k);
                outG = (uint8_t)((float)g_cfg.g * k);
                outB = (uint8_t)((float)g_cfg.b * k);
            } else if (g_cfg.fx == FX_STROBE) {
                uint32_t period = (g_cfg.speed == 0) ? 500u : (g_cfg.speed == 1 ? 240u : 110u);
                if ((now % period) < (period / 3u)) {
                    outR = g_cfg.r; outG = g_cfg.g; outB = g_cfg.b;
                }
            } else if (g_cfg.fx == FX_POLICE) {
                uint32_t period = (g_cfg.speed == 0) ? 600u : (g_cfg.speed == 1 ? 300u : 160u);
                if ((now % period) < (period / 2u)) { outR = 255; outG = 0; outB = 0; }
                else                                 { outR = 0;   outG = 0; outB = 255; }
            }
            outR = (uint8_t)(((uint32_t)outR * g_cfg.bright) / 100u);
            outG = (uint8_t)(((uint32_t)outG * g_cfg.bright) / 100u);
            outB = (uint8_t)(((uint32_t)outB * g_cfg.bright) / 100u);
        }

        if (hasRgb && (!ledSynced || outR != lastOutR || outG != lastOutG || outB != lastOutB) && (now - lastLedMs >= 20)) {
            kryon_deviceSetRGB(outR, outG, outB);
            lastOutR = outR; lastOutG = outG; lastOutB = outB;
            lastLedMs = now;
            ledSynced = 1;
        }

        // 4. Render UI
        kryon_fillScreen(C_BG);
        uint32_t activeCol565 = kryon_color565(outR, outG, outB);
        uint32_t accent565 = g_cfg.power ? activeCol565 : C_BORDER;
        if (accent565 == 0) accent565 = C_CYAN;

        // Header
        kryon_fillRect(0, 0, sw, hdrH, C_HEADER);
        kryon_drawFastHLine(0, hdrH, sw, accent565);
        kryon_fillCircle(12, 13, 5, g_cfg.power ? activeCol565 : C_BORDER);
        kryon_setTextColor(C_TEXT, C_HEADER);
        kryon_drawString("RGB Light", 24, 5, 2);

        uint32_t pwrBg = g_cfg.power ? C_DKGREEN : C_DKRED;
        kryon_fillRoundRect(sw - 64, 3, 56, 20, 5, pwrBg);
        kryon_drawRoundRect(sw - 64, 3, 56, 20, 5, g_cfg.power ? C_GREEN : C_RED);
        kryon_setTextColor(C_TEXT, pwrBg);
        kryon_drawString(g_cfg.power ? "ON" : "OFF", sw - 44, 9, 1);

        // Preview Card
        kryon_fillRoundRect(m, prevY, sw - m * 2, prevH, 6, C_PANEL);
        kryon_drawRoundRect(m, prevY, sw - m * 2, prevH, 6, C_BORDER);
        kryon_fillCircle(m + 20, prevY + prevH / 2, 13, activeCol565);
        kryon_drawCircle(m + 20, prevY + prevH / 2, 13, C_TEXT);

        char hexBuf[16];
        int p = 0;
        appendStr(hexBuf, &p, sizeof(hexBuf), "#");
        appendHexByte(hexBuf, &p, sizeof(hexBuf), outR);
        appendHexByte(hexBuf, &p, sizeof(hexBuf), outG);
        appendHexByte(hexBuf, &p, sizeof(hexBuf), outB);
        kryon_setTextColor(C_TEXT, C_PANEL);
        kryon_drawString(hexBuf, m + 42, prevY + 7, 2);

        if (!hasRgb) {
            kryon_setTextColor(C_RED, C_PANEL);
            kryon_drawString("No RGB LED on board (preview)", m + 42, prevY + 25, 1);
        } else {
            char rgbTxt[36];
            p = 0;
            appendStr(rgbTxt, &p, sizeof(rgbTxt), "R:"); appendUInt(rgbTxt, &p, sizeof(rgbTxt), outR);
            appendStr(rgbTxt, &p, sizeof(rgbTxt), " G:"); appendUInt(rgbTxt, &p, sizeof(rgbTxt), outG);
            appendStr(rgbTxt, &p, sizeof(rgbTxt), " B:"); appendUInt(rgbTxt, &p, sizeof(rgbTxt), outB);
            appendStr(rgbTxt, &p, sizeof(rgbTxt), "  "); appendUInt(rgbTxt, &p, sizeof(rgbTxt), g_cfg.bright);
            appendStr(rgbTxt, &p, sizeof(rgbTxt), "%");
            kryon_setTextColor(C_MUTED, C_PANEL);
            kryon_drawString(rgbTxt, m + 42, prevY + 25, 1);
        }

        // 4 Sliders: R, G, B, Brightness
        const char* sLbls[4] = { "R", "G", "B", "BRI" };
        const uint32_t sCols[4] = { C_RED, C_GREEN, C_BLUE, C_CYAN };
        const int sVals[4] = { g_cfg.r, g_cfg.g, g_cfg.b, g_cfg.bright };
        const int sMax[4]  = { 255, 255, 255, 100 };

        for (int s = 0; s < 4; s++) {
            int32_t sy = sldStartY + s * sldStepY;
            kryon_setTextColor(sCols[s], C_BG);
            kryon_drawString(sLbls[s], m + 4, sy + 4, 1);

            kryon_fillRoundRect(sldX, sy + 3, sldW, 10, 4, C_PANEL);
            kryon_drawRoundRect(sldX, sy + 3, sldW, 10, 4, C_BORDER);

            int32_t fw = (sldW * sVals[s]) / sMax[s];
            if (fw > 0) kryon_fillRoundRect(sldX, sy + 3, fw, 10, 4, sCols[s]);
            int32_t kx = sldX + fw;
            kryon_fillCircle(kx, sy + 8, 6, C_TEXT);
            kryon_drawCircle(kx, sy + 8, 6, sCols[s]);

            char vbuf[8];
            p = 0;
            appendUInt(vbuf, &p, sizeof(vbuf), (uint32_t)sVals[s]);
            kryon_setTextColor(C_MUTED, C_BG);
            kryon_drawString(vbuf, sldX + sldW + 8, sy + 4, 1);
        }

        // 8 Color Presets
        {
            int32_t swW = (sw - m * 2 - 7 * 4) / 8;
            for (int i = 0; i < 8; i++) {
                int32_t sx = m + i * (swW + 4);
                uint32_t pc = kryon_color565(PRESETS[i].r, PRESETS[i].g, PRESETS[i].b);
                int sel = (g_cfg.r == PRESETS[i].r && g_cfg.g == PRESETS[i].g && g_cfg.b == PRESETS[i].b);
                kryon_fillRoundRect(sx, swatchY, swW, 24, 5, pc);
                kryon_drawRoundRect(sx, swatchY, swW, 24, 5, sel ? C_TEXT : C_BORDER);
                if (i == 0) {
                    kryon_setTextColor(C_MUTED, pc);
                    kryon_drawString("0", sx + swW / 2 - 3, swatchY + 8, 1);
                }
            }
        }

        // Bottom Controls: [Effect] [Speed]
        {
            int32_t bw = (sw - m * 2 - 8) / 2;
            char btxt[24];
            p = 0;
            appendStr(btxt, &p, sizeof(btxt), "FX: ");
            appendStr(btxt, &p, sizeof(btxt), FX_NAMES[g_cfg.fx]);
            kryon_fillRoundRect(m, ctrlY, bw, 28, 6, C_CARD);
            kryon_drawRoundRect(m, ctrlY, bw, 28, 6, C_CYAN);
            kryon_setTextColor(C_TEXT, C_CARD);
            kryon_drawString(btxt, m + 12, ctrlY + 10, 1);

            p = 0;
            appendStr(btxt, &p, sizeof(btxt), "Speed: ");
            appendStr(btxt, &p, sizeof(btxt), SPD_NAMES[g_cfg.speed]);
            kryon_fillRoundRect(m + bw + 8, ctrlY, bw, 28, 6, C_CARD);
            kryon_drawRoundRect(m + bw + 8, ctrlY, bw, 28, 6, C_BORDER);
            kryon_setTextColor(C_CYAN, C_CARD);
            kryon_drawString(btxt, m + bw + 20, ctrlY + 10, 1);
        }

        if (hasSprite) kryon_pushSprite(0, 0);
        kryon_delay(25);
    }

    if (hasRgb) kryon_deviceSetRGB(0, 0, 0);
    if (hasSprite) kryon_deleteSprite();
    return 0;
}
