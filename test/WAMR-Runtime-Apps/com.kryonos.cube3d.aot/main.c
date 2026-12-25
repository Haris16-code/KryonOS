#include "../../../sdk/kryon_wasm.h"

#define TFT_BLACK   0x0000
#define TFT_WHITE   0xFFFF
#define TFT_CYAN    0x07FF
#define TFT_GREEN   0x07E0
#define TFT_RED     0xF800
#define TFT_DARKBG  0x0841

static void format_fps(uint32_t fps, char* out) {
    out[0] = 'F'; out[1] = 'P'; out[2] = 'S'; out[3] = ':'; out[4] = ' ';
    int pos = 5;
    if (fps == 0) {
        out[pos++] = '0';
    } else {
        char tmp[12];
        int n = 0;
        while (fps > 0 && n < 10) {
            tmp[n++] = (char)('0' + (fps % 10));
            fps /= 10;
        }
        while (n > 0) out[pos++] = tmp[--n];
    }
    out[pos++] = ' ';
    out[pos++] = ' ';
    out[pos] = '\0';
}

static void build_cube_texture(uint16_t* tex) {
    for (int y = 0; y < 32; y++) {
        for (int x = 0; x < 32; x++) {
            int border = (x < 2 || x >= 30 || y < 2 || y >= 30);
            int diag = (x == y || x == 31 - y);
            int check = (((x >> 2) ^ (y >> 2)) & 1);
            if (border) tex[y * 32 + x] = 0x07FF;      // Cyan border
            else if (diag) tex[y * 32 + x] = 0xFFE0;   // Yellow cross
            else tex[y * 32 + x] = check ? 0x2128 : 0x18E5;
        }
    }
}

int main(void) {
    int32_t sw = kryon_screenWidth();
    int32_t sh = kryon_screenHeight();
    if (sw <= 0) sw = 320;
    if (sh <= 0) sh = 240;

    const int32_t hudH = 34;
    int32_t viewH = sh - hudH;

    kryon_fillScreen(TFT_BLACK);
    kryon_setTextColor(TFT_CYAN, TFT_BLACK);
    kryon_drawString("3D Cube (AOT)", 8, 8, 2);

    kryon_fillRoundRect(sw - 38, 4, 34, 26, 4, TFT_RED);
    kryon_setTextColor(TFT_WHITE, TFT_RED);
    kryon_drawString("X", sw - 25, 9, 2);

    if (!kryon_begin3D(sw, viewH)) {
        kryon_setTextColor(TFT_RED, TFT_BLACK);
        kryon_drawString("begin3D failed!", 20, 100, 2);
        kryon_delay(2000);
        return 1;
    }

    kryon_enableZBuffer3D(1);
    kryon_setCamera3D(0.0f, 0.0f, -4.2f, 0.0f, 0.0f, 0.0f, 60.0f);
    kryon_setLight3D(0.45f, 0.70f, -0.55f, 0.35f, 0.65f);
    kryon_setShadingMode3D(1);

    uint16_t texBuf[32 * 32];
    build_cube_texture(texBuf);
    int32_t texId = kryon_createTexture3D(32, 32, texBuf);

    float rx = 0.4f, ry = 0.0f, rz = 0.2f;
    float spinSpeed = 0.045f;
    int32_t tx = 0, ty = 0;

    uint32_t frames = 0;
    uint32_t lastFpsMs = kryon_millis();
    char fpsBuf[20];
    format_fps(0, fpsBuf);
    kryon_setTextColor(TFT_GREEN, TFT_BLACK);
    kryon_drawString(fpsBuf, sw / 2 - 10, 8, 2);

    while (!kryon_shouldExit()) {
        if (kryon_getTouch(&tx, &ty)) {
            spinSpeed = 0.11f;
        } else {
            spinSpeed = 0.045f;
        }

        if (kryon_kbHasKey()) {
            int32_t k = kryon_kbGetKey();
            if (k == 'q' || k == 'Q' || k == 27) break;
        }

        rx += spinSpeed * 0.7f;
        ry += spinSpeed;
        rz += spinSpeed * 0.35f;

        kryon_clear3D(TFT_DARKBG);
        kryon_drawSkyGradient3D(0x0011, 0x0842, 0x10A4);
        if (texId >= 0) {
            kryon_drawTexturedCube3D(0.0f, 0.0f, 0.0f, 1.9f, 1.9f, 1.9f, rx, ry, rz, texId, 0x3F);
        } else {
            kryon_drawCube3D(0.0f, 0.0f, 0.0f, 1.9f, rx, ry, rz, 0x07FF);
        }
        kryon_end3D(0, hudH);

        frames++;
        uint32_t now = kryon_millis();
        uint32_t dt = now - lastFpsMs;
        if (dt >= 250) {
            uint32_t fps = (frames * 1000u) / dt;
            format_fps(fps, fpsBuf);
            kryon_setTextColor(TFT_GREEN, TFT_BLACK);
            kryon_drawString(fpsBuf, sw / 2 - 10, 8, 2);
            frames = 0;
            lastFpsMs = now;
        }

        kryon_delay(0);
    }

    if (texId >= 0) kryon_freeTexture3D(texId);
    return 0;
}
