// For tools/board_test.py: the same as com.kryonos.notificationtest, but as a WebAssembly app.
//
// clang --target=wasm32-wasip1 --sysroot="$WASI_SDK/share/wasi-sysroot" -O2 -nostdlib -Wl,--no-entry -Wl,--export=main
//       -Wl,--allow-undefined -Wl,-z,stack-size=16384 -Wl,--strip-all -I../../../sdk main.c -o main.wasm
#include "../../../sdk/kryon_wasm.h"

#define TITLE 72 // rows above a sprite that does not fill the screen: the notification fits in there

enum Way { SHAPES, CHANGES, ONCE, ALWAYS, BELOW_ONCE, BELOW_ALWAYS, HALF, SMALL, MOVES, OVER, IN_3D, WAYS, WAITS = WAYS };

static const char* const NAMES[WAYS + 1] = {
    "Shapes and text", "Text that changes below it", "A sprite, pushed once", "A sprite, pushed all the time",
    "A sprite below a title, pushed once", "A sprite below a title, pushed all the time",
    "A sprite that covers half of it", "A small sprite over a picture", "A small sprite that moves",
    "Something drawn over a sprite", "A 3D picture, sent all the time", "An app that waits for two seconds"
};

static int32_t SW, SH;

static void say(const char* text, const char* more) {
    static char line[96];
    static const char start[] = "[NotificationTest] ";
    int length = 0;
    for (const char* c = start; *c; c++) line[length++] = *c;
    for (; *text; text++) line[length++] = *text;
    for (; *more; more++) line[length++] = *more;
    line[length] = '\0';
    kryon_print(line);
}

// No two squares beside each other are the same, so a picture that has moved is noticed too.
static void squares(int32_t height, int32_t shade) {
    for (int32_t y = 0; y < height; y += 8) {
        for (int32_t x = 0; x < SW; x += 16) {
            kryon_fillRect(x, y, 16, 8, kryon_color565((x * 5 + shade) & 255, (y * 7 + 40) & 255, ((x + y) * 3) & 255));
        }
    }
}

static void picture(int way, int32_t shade) {
    const uint32_t blue = kryon_color565(20, 40, 90);
    kryon_fillScreen(blue);
    squares(96, shade);
    kryon_setTextSize(1);
    kryon_setTextColor(0xFFFF, blue);
    kryon_drawString("THIS IS A TEST", 10, 120, 4); // for whoever looks at the board meanwhile
    kryon_drawString(NAMES[way], 10, 150, 2);
}

static int sprite(int way, int32_t top) {
    kryon_fillScreen(0);
    squares(TITLE, 0);
    if (!kryon_createSprite(SW, SH - top)) return 0;
    kryon_bindSprite(1);
    picture(way, 128);
    kryon_pushSprite(0, top);
    return 1;
}

static int smallSprite(int way) {
    picture(way, 0);
    if (!kryon_createSprite(40, 24)) return 0;
    kryon_bindSprite(1);
    kryon_fillScreen(kryon_color565(255, 200, 0));
    kryon_fillRect(8, 6, 24, 12, kryon_color565(200, 0, 0));
    kryon_bindSprite(0);
    kryon_pushSprite(60, 16);
    return 1;
}

static void send3D(void) {
    kryon_clear3D(kryon_color565(60, 0, 90));
    kryon_drawCube3D(0, 0, 0, 2.0f, 0.5f, 0.6f, 0, 0x07E0);
    kryon_end3D(0, 0);
}

// Draws the picture. 0 if there is no memory for it.
static int prepare(int way) {
    switch (way) {
        case ONCE: case ALWAYS: return sprite(way, 0);
        case BELOW_ONCE: case BELOW_ALWAYS: return sprite(way, TITLE);
        case HALF: return sprite(way, 26);
        case SMALL: case MOVES: return smallSprite(way);
        case OVER:
            if (!sprite(way, 0)) return 0;
            kryon_bindSprite(0);
            kryon_fillRect(30, 12, 60, 20, kryon_color565(255, 0, 0));
            return 1;
        case IN_3D:
            if (!kryon_begin3D(SW, SH)) return 0;
            kryon_setCamera3D(0, 1.0f, -4.0f, 0, 0, 0, 60.0f);
            send3D();
            return 1;
        default:
            picture(way, 0);
            return 1;
    }
}

// Some draw straight over the notification, which is there again a moment later. So they stop before the screen is read.
static int draws_over(int way) { return way == CHANGES || way == MOVES; }

// What the app draws in its main loop. It is told how often it was called since the notification came, and 0 when the
// picture has to be as it was before.
static void draw(int way, int32_t count) {
    char digit[2] = { (char)('0' + count % 10), '\0' };
    switch (way) {
        case CHANGES:
            kryon_setTextColor(0xFFFF, 0);
            kryon_drawString(digit, 40, 20, 2);
            break;
        case ALWAYS: kryon_pushSprite(0, 0); break;
        case BELOW_ALWAYS: kryon_pushSprite(0, TITLE); break;
        case HALF: kryon_pushSprite(0, 26); break;
        case MOVES:
            kryon_fillRect(100, 16, 60, 24, 0);
            kryon_pushSprite(100 + count % 20, 16);
            break;
        case IN_3D: send3D(); break;
        default: break;
    }
}

// The main loop once. Returns whether the screen is touched.
static int round_(int way, int32_t count) {
    int32_t x = 0, y = 0;
    if (count > 0 || !draws_over(way)) draw(way, count);
    const int touched = kryon_getTouch(&x, &y);
    kryon_delay(20);
    return touched;
}

static void waitForTap(int way) {
    while (round_(way, 0) && !kryon_shouldExit()) { }
    while (!round_(way, 0) && !kryon_shouldExit()) { }
    while (round_(way, 0) && !kryon_shouldExit()) { }
}

int main(void) {
    SW = kryon_screenWidth();
    SH = kryon_screenHeight();
    for (int way = 0; way < WAYS && !kryon_shouldExit(); way++) {
        if (!prepare(way)) {
            say("no memory for: ", NAMES[way]);
        } else {
            draw(way, 0);
            say("picture: ", NAMES[way]);
            waitForTap(way);

            // The first one goes by itself, the others are sent away after the tap
            const uint32_t shown_for = (way == 0) ? 5000 : 15000;
            const int32_t id = kryon_notify("Notification", "It is seen over everything", "info", shown_for, 0);
            uint32_t start = kryon_millis();
            for (int32_t count = 1; kryon_millis() - start < 700; count++) round_(way, count);
            draw(way, 0);
            while (kryon_millis() - start < 900) round_(way, 0);
            say("shown", "");
            waitForTap(way);

            // There is no call that tells whether it is still there. It takes 0.2 s to come and to go.
            uint32_t end = start + shown_for + 200;
            if (way > 0) {
                kryon_notifyDismiss(id);
                end = kryon_millis();
            }
            while ((int32_t)(kryon_millis() - end) < 500) round_(way, 0);
            say("over", "");
            waitForTap(way);
        }
        kryon_deleteSprite();
    }

    // It comes and goes while the app waits, not when the app has waited
    picture(WAITS, 0);
    say("picture: ", NAMES[WAITS]);
    waitForTap(WAITS);
    kryon_notify("Notification", "It is seen over everything", "info", 500, 0);
    kryon_delay(2000);
    say("waited", "");
    waitForTap(WAITS);
    say("done", "");
    return 0;
}
