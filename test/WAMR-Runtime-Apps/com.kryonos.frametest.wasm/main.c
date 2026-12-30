// For tools/board_test.py: whole frames as fast as they go, and then something that is drawn straight onto the display while
// the last frame may still be on its way there. It has to stay over the frame.
//
// clang --target=wasm32-wasip1 --sysroot="$WASI_SDK/share/wasi-sysroot" -O2 -nostdlib -Wl,--no-entry -Wl,--export=main
//       -Wl,--allow-undefined -Wl,-z,stack-size=16384 -Wl,--strip-all -I../../../sdk main.c -o main.wasm
#include "../../../sdk/kryon_wasm.h"

#define FRAMES 60
#define SQUARES 8 // one below the other over the whole height, as wide and high as tools/board_test.py expects them
#define SIDE 12

static void say(const char* text, uint32_t number) {
    static char line[64];
    static const char start[] = "[FrameTest] ";
    int length = 0;
    for (const char* c = start; *c; c++) line[length++] = *c;
    for (; *text; text++) line[length++] = *text;
    char digits[10];
    int count = 0;
    do digits[count++] = (char)('0' + number % 10); while (number /= 10);
    while (count) line[length++] = digits[--count];
    line[length] = '\0';
    kryon_print(line);
}

static void frame(int32_t count) {
    const uint32_t blue = kryon_color565(0, 30, 80 + count);
    kryon_fillScreen(blue);
    kryon_setTextColor(0xFFFF, blue);
    kryon_drawString("THIS IS A TEST", 10, 60, 4); // for whoever looks at the board meanwhile
    kryon_fillRect(10 + count * 2, 100, 20, 20, 0xFFE0);
    kryon_pushSprite(0, 0);
}

int main(void) {
    const int32_t w = kryon_screenWidth(), h = kryon_screenHeight();
    if (!kryon_createSprite(w, h)) {
        say("no memory for frames: ", 0);
        return 0;
    }
    kryon_bindSprite(1);
    const uint32_t start = kryon_millis();
    for (int32_t count = 0; count < FRAMES; count++) frame(count);
    const uint32_t end = kryon_millis();
    kryon_bindSprite(0);
    for (int32_t i = 0; i < SQUARES; i++) kryon_fillRect(w - 2 * SIDE, i * h / SQUARES, SIDE, SIDE, 0xF800);
    say("ms for 60 frames: ", end - start);

    int32_t x, y;
    while (!kryon_getTouch(&x, &y) && !kryon_shouldExit()) kryon_delay(20);
    return 0;
}
