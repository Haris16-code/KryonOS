// For tools/board_test.py: switches Bluetooth and a PWM output on and creates a texture, and ends without cleaning up. The
// system has to do that. When it starts again it says what it has found: is it on, is it on, and how many textures were there
// before. If something is still on it only switches it off.
//
// clang --target=wasm32-wasip1 --sysroot="$WASI_SDK/share/wasi-sysroot" -O2 -nostdlib -Wl,--no-entry -Wl,--export=main
//       -Wl,--allow-undefined -Wl,-z,stack-size=16384 -Wl,--strip-all -I../../../sdk main.c -o main.wasm
#include "../../../sdk/kryon_wasm.h"

#define PIN 21 // the one that com.kryonos.apitest uses as well. The system refuses it on a board that needs it itself

static void say(const char* what, int bluetooth, int pwm, int textures) {
    static char line[64];
    static const char start[] = "[LeftoverTest] ";
    int length = 0;
    for (const char* c = start; *c; c++) line[length++] = *c;
    for (; *what; what++) line[length++] = *what;
    line[length++] = ' ';
    line[length++] = bluetooth ? '1' : '0';
    line[length++] = ' ';
    line[length++] = pwm ? '1' : '0';
    line[length++] = ' ';
    line[length++] = (char)('0' + (textures > 9 ? 9 : textures));
    line[length] = '\0';
    kryon_print(line);
}

int main(void) {
    kryon_fillScreen(0);
    kryon_setTextColor(0xFFFF, 0);
    kryon_drawString("THIS IS A TEST", 10, 60, 4); // for whoever looks at the board meanwhile
    const int bluetooth = kryon_bleGetState(), pwm = kryon_pwmGetChannel(PIN) >= 0;
    static const uint16_t pixels[4 * 4];
    const int texture = kryon_createTexture3D(4, 4, pixels); // the first free place, so everything before it is taken
    say("found", bluetooth, pwm, texture < 0 ? 9 : texture);
    if (bluetooth || pwm) {
        if (bluetooth) kryon_bleDisable();
        if (pwm) kryon_pwmDetach(PIN);
        return 0;
    }
    const int enabled = kryon_bleEnable(), running = kryon_pwmSetup(PIN, 5000, 8, -1) >= 0;
    if (running) kryon_pwmWrite(PIN, 128);
    say("on", enabled, running, 1);
    return 0;
}
