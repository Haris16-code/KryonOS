#include "../../../sdk/kryon_wasm.h"

#define TFT_BLACK   0x0000
#define TFT_WHITE   0xFFFF
#define TFT_CYAN    0x07FF
#define TFT_GREEN   0x07E0
#define TFT_YELLOW  0xFFE0
#define TFT_RED     0xF800
#define TFT_DARKBG  0x10A2

int main(void) {
    int32_t sw = kryon_screenWidth();
    int32_t sh = kryon_screenHeight();
    if (sw <= 0) sw = 320;
    if (sh <= 0) sh = 240;

    int32_t useSpr = kryon_createSprite(sw, sh);
    if (useSpr) {
        kryon_bindSprite(1);
    }

    char boardName[48] = {0};
    kryon_deviceGetName(boardName, sizeof(boardName));

    int32_t boxX = sw / 2;
    int32_t boxY = sh / 2;
    int32_t vx = 3;
    int32_t vy = 2;
    int32_t tx = 0, ty = 0;

    kryon_speakerPlayBeep("click");

    while (!kryon_shouldExit()) {
        // Touch moves the ball directly
        if (kryon_getTouch(&tx, &ty)) {
            boxX = tx;
            boxY = ty;
        } else {
            boxX += vx;
            boxY += vy;
            if (boxX < 14 || boxX > sw - 14) vx = -vx;
            if (boxY < 50 || boxY > sh - 14) vy = -vy;
        }

        // Keyboard 'q' or ESC exits
        if (kryon_kbHasKey()) {
            int32_t k = kryon_kbGetKey();
            if (k == 'q' || k == 'Q' || k == 27) break;
        }

        kryon_fillScreen(TFT_DARKBG);

        // Header
        kryon_fillRect(0, 0, sw, 36, TFT_BLACK);
        kryon_setTextColor(TFT_CYAN, TFT_BLACK);
        kryon_drawString("KryonOS WAMR Demo", 10, 8, 2);

        // Exit badge (top-right)
        kryon_fillRoundRect(sw - 38, 4, 34, 26, 4, TFT_RED);
        kryon_setTextColor(TFT_WHITE, TFT_RED);
        kryon_drawString("X", sw - 25, 9, 2);

        // Board & status info
        kryon_setTextColor(TFT_WHITE, TFT_DARKBG);
        kryon_drawString(boardName[0] ? boardName : "ESP32-S3", 10, 44, 2);
        kryon_setTextColor(TFT_YELLOW, TFT_DARKBG);
        kryon_drawString("Tap screen to move!", 10, sh - 24, 2);

        // Bouncing / touch-controlled circle
        kryon_fillCircle(boxX, boxY, 12, TFT_GREEN);
        kryon_drawCircle(boxX, boxY, 13, TFT_WHITE);

        if (useSpr) {
            kryon_pushSprite(0, 0);
        }
        kryon_delay(16);
    }

    if (useSpr) {
        kryon_bindSprite(0);
        kryon_deleteSprite();
    }
    return 0;
}
