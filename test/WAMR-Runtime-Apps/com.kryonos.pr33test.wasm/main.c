#include "../../../sdk/kryon_wasm.h"

#define C_BG      0x0821
#define C_PANEL   0x10C3
#define C_CARD    0x18E4
#define C_BORDER  0x3186
#define C_TEXT    0xFFFF
#define C_MUTED   0x94B2
#define C_CYAN    0x07FF
#define C_GREEN   0x07E0
#define C_DKGREEN 0x0320
#define C_AMBER   0xFD20
#define C_BLUE    0x1B3F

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
static int hit(int32_t tx, int32_t ty, int32_t x, int32_t y, int32_t w, int32_t h) {
    return (tx >= x && tx <= x + w && ty >= y && ty <= y + h);
}

int main(void) {
    const int32_t sw = kryon_screenWidth();
    const int32_t sh = kryon_screenHeight();
    const int hasSprite = kryon_createSprite(sw, sh);
    if (hasSprite) kryon_bindSprite(1);

    char osVer[24] = "";
    kryon_getOSVersion(osVer, sizeof(osVer));

    char status[64] = "Tap a test button or press 1-4";
    uint32_t randMs = 0;
    int32_t micLvl = 0;
    int rgbOn = 0;
    int prevTouch = 0;

    const int32_t m = 8;
    const int32_t btnW = (sw - m * 2 - 6) / 2;
    const int32_t btnH = 34;
    const int32_t row1Y = sh - btnH * 2 - 12;
    const int32_t row2Y = sh - btnH - 6;

    while (!kryon_shouldExit()) {
        int action = 0;
        int32_t tx = 0, ty = 0;
        const int touched = kryon_getTouch(&tx, &ty);
        if (touched && !prevTouch) {
            if (hit(tx, ty, m, row1Y, btnW, btnH)) action = 1;
            else if (hit(tx, ty, m + btnW + 6, row1Y, btnW, btnH)) action = 2;
            else if (hit(tx, ty, m, row2Y, btnW, btnH)) action = 3;
            else if (hit(tx, ty, m + btnW + 6, row2Y, btnW, btnH)) action = 4;
        }
        prevTouch = touched;

        if (kryon_kbHasKey()) {
            const int32_t k = kryon_kbGetKey();
            if (k >= '1' && k <= '4') action = k - '0';
        }

        if (action == 1) {
            // Test 1: Tone pitch after beep/sound
            kryon_speakerPlayBeep("click");
            kryon_delay(120);
            kryon_speakerPlayTone(880, 400, 100);
            int p = 0; appendStr(status, &p, sizeof(status), "Played click + 880Hz tone");
        } else if (action == 2) {
            // Test 2: Notification sound
            kryon_notify("PR #33 WAMR", "Notification sound check", "", 2000, 1);
            int p = 0; appendStr(status, &p, sizeof(status), "Sent notification with sound");
        } else if (action == 3) {
            // Test 3: FastRandom benchmark (10k calls)
            uint32_t t0 = kryon_millis();
            volatile float acc = 0.0f;
            for (int i = 0; i < 10000; i++) acc += kryon_mathRandomRange(0.0f, 100.0f);
            (void)acc;
            randMs = kryon_millis() - t0;
            int p = 0;
            appendStr(status, &p, sizeof(status), "10k randomRange: ");
            appendUInt(status, &p, sizeof(status), randMs);
            appendStr(status, &p, sizeof(status), " ms");
        } else if (action == 4) {
            // Test 4: Mic level + RGB LED (tests cleanup on exit too)
            micLvl = kryon_micGetLevel();
            rgbOn = !rgbOn;
            if (kryon_deviceHasRGB()) kryon_deviceSetRGB(rgbOn ? 0 : 0, rgbOn ? 200 : 0, rgbOn ? 255 : 0);
            int p = 0;
            appendStr(status, &p, sizeof(status), "Mic=");
            appendUInt(status, &p, sizeof(status), (uint32_t)micLvl);
            appendStr(status, &p, sizeof(status), "% RGB=");
            appendStr(status, &p, sizeof(status), rgbOn ? "ON" : "OFF");
        }

        // Render
        kryon_fillScreen(C_BG);
        kryon_fillRect(0, 0, sw, 26, C_PANEL);
        kryon_drawFastHLine(0, 26, sw, C_CYAN);
        kryon_setTextColor(C_CYAN, C_PANEL);
        kryon_drawString("PR #33 Verify (WAMR)", m, 5, 2);

        char hdr[24];
        int p = 0; appendStr(hdr, &p, sizeof(hdr), "v"); appendStr(hdr, &p, sizeof(hdr), osVer);
        kryon_setTextColor(C_MUTED, C_PANEL);
        kryon_drawString(hdr, sw - 46, 9, 1);

        // Info card
        int32_t sdTotMb = kryon_fsIsSDMounted() ? (kryon_fsGetTotalSpace("/sd") / (1024 * 1024)) : 0;
        int32_t sdFreeMb = kryon_fsIsSDMounted() ? (kryon_fsGetFreeSpace("/sd") / (1024 * 1024)) : 0;

        kryon_fillRoundRect(m, 32, sw - m * 2, row1Y - 38, 6, C_PANEL);
        kryon_drawRoundRect(m, 32, sw - m * 2, row1Y - 38, 6, C_BORDER);

        char line1[48];
        p = 0;
        appendStr(line1, &p, sizeof(line1), "SD: ");
        if (kryon_fsIsSDMounted()) {
            appendUInt(line1, &p, sizeof(line1), (uint32_t)sdFreeMb);
            appendStr(line1, &p, sizeof(line1), " / ");
            appendUInt(line1, &p, sizeof(line1), (uint32_t)sdTotMb);
            appendStr(line1, &p, sizeof(line1), " MB (cap 2047MB)");
        } else {
            appendStr(line1, &p, sizeof(line1), "Not mounted");
        }
        kryon_setTextColor(C_TEXT, C_PANEL);
        kryon_drawString(line1, m + 10, 42, 1);

        char line2[48];
        p = 0;
        appendStr(line2, &p, sizeof(line2), "Mic: ");
        appendUInt(line2, &p, sizeof(line2), (uint32_t)micLvl);
        appendStr(line2, &p, sizeof(line2), "%  |  RGB: ");
        appendStr(line2, &p, sizeof(line2), rgbOn ? "ON" : "OFF");
        appendStr(line2, &p, sizeof(line2), "  |  Rand: ");
        appendUInt(line2, &p, sizeof(line2), randMs);
        appendStr(line2, &p, sizeof(line2), "ms");
        kryon_setTextColor(C_AMBER, C_PANEL);
        kryon_drawString(line2, m + 10, 58, 1);

        kryon_setTextColor(C_GREEN, C_PANEL);
        kryon_drawString(status, m + 10, 76, 1);

        // 4 Action Buttons
        kryon_fillRoundRect(m, row1Y, btnW, btnH, 6, C_BLUE);
        kryon_setTextColor(C_TEXT, C_BLUE);
        kryon_drawString("1: 880Hz Tone", m + 12, row1Y + 11, 1);

        kryon_fillRoundRect(m + btnW + 6, row1Y, btnW, btnH, 6, C_CARD);
        kryon_drawRoundRect(m + btnW + 6, row1Y, btnW, btnH, 6, C_CYAN);
        kryon_setTextColor(C_CYAN, C_CARD);
        kryon_drawString("2: Notify Sound", m + btnW + 18, row1Y + 11, 1);

        kryon_fillRoundRect(m, row2Y, btnW, btnH, 6, C_CARD);
        kryon_drawRoundRect(m, row2Y, btnW, btnH, 6, C_AMBER);
        kryon_setTextColor(C_AMBER, C_CARD);
        kryon_drawString("3: FastRandom", m + 12, row2Y + 11, 1);

        kryon_fillRoundRect(m + btnW + 6, row2Y, btnW, btnH, 6, C_DKGREEN);
        kryon_drawRoundRect(m + btnW + 6, row2Y, btnW, btnH, 6, C_GREEN);
        kryon_setTextColor(C_TEXT, C_DKGREEN);
        kryon_drawString("4: Mic + RGB", m + btnW + 18, row2Y + 11, 1);

        if (hasSprite) kryon_pushSprite(0, 0);
        kryon_delay(30);
    }

    if (hasSprite) kryon_deleteSprite();
    return 0;
}
