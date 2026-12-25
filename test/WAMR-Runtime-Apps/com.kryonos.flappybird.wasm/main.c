#include "../../../sdk/kryon_wasm.h"

// ============================================================================
// KryonOS Flappy Bird - WAMR (.wasm) Full Arcade Clone + Settings
// ============================================================================

#define SAVE_FILE "flappy_wasm_save.txt"

#define COL_BLACK       0x0000
#define COL_WHITE       0xFFFF
#define COL_GRAY        0x7BEF
#define COL_DARK_GRAY   0x2104
#define COL_CARD_BG     0x18C3
#define COL_CARD_BORDER 0x39E7

#define COL_SKY_DAY     0x4DDF
#define COL_SKY_SUNSET  0xFA60
#define COL_SKY_NIGHT   0x08A9
#define COL_CLOUD_WHITE 0xFFFF
#define COL_CLOUD_SHAD  0xCE59

#define COL_HILL_FAR    0x34A7
#define COL_HILL_NEAR   0x2424
#define COL_GROUND_TOP  0x4EE3
#define COL_GROUND_BODY 0xCE52
#define COL_GROUND_DARK 0x948E

#define COL_PIPE_BODY   0x4DE4
#define COL_PIPE_DARK   0x1402
#define COL_PIPE_LIGHT  0x87EC
#define COL_PIPE_BORDER 0x0280

#define COL_GOLD        0xFE60
#define COL_RED         0xF800
#define COL_ORANGE      0xFD20
#define COL_CYAN        0x07FF
#define COL_PURPLE      0x915C
#define COL_GREEN_BTN   0x2664
#define COL_BLUE_BTN    0x1B3F
#define COL_BRONZE      0xCD08
#define COL_SILVER      0xD6BA
#define COL_PLATINUM    0x87DF

enum GameState {
    STATE_MENU = 0,
    STATE_MODES = 1,
    STATE_SKINS = 2,
    STATE_STATS = 3,
    STATE_SETTINGS = 4,
    STATE_READY = 5,
    STATE_PLAYING = 6,
    STATE_PAUSED = 7,
    STATE_GAMEOVER = 8,
    STATE_ABOUT = 9
};

typedef struct {
    float x;
    int32_t gapY;
    int32_t gapH;
    int32_t scored;
    int32_t hasCoin;
    int32_t coinCollected;
} Pipe;

static int32_t sw = 320, sh = 240, groundY = 206;
static int32_t state = STATE_MENU;
static int32_t needsRedraw = 1;

// Persistent Save & Settings
static int32_t bestScore = 0;
static int32_t totalGames = 0;
static int32_t totalCoins = 0;
static int32_t skinIdx = 0;     // 0=Gold, 1=Cyan, 2=Crimson, 3=Emerald
static int32_t modeIdx = 0;     // 0=Classic, 1=Turbo, 2=LowGrav
static int32_t sfxEnabled = 1;  // 0/1
static int32_t sfxVolume = 75;  // 25, 50, 75, 100
static int32_t skyMode = 0;     // 0=Auto, 1=Day, 2=Sunset, 3=Night
static int32_t showFps = 1;     // 0/1

static const uint16_t SKIN_BODY[4] = { 0xFE60, 0x07FF, 0xF800, 0x2664 };
static const uint16_t SKIN_WING[4] = { 0xFFFF, 0xCE7F, 0xFD20, 0x87EC };
static const char* SKIN_NAMES[4] = { "Classic Gold", "Cyan Jay", "Crimson Ace", "Emerald Bird" };
static const char* MODE_NAMES[3] = { "Classic", "Turbo", "Low Gravity" };
static const char* SKY_NAMES[4]  = { "Auto", "Day", "Sunset", "Night" };

static float birdX = 72.0f, birdY = 110.0f, birdVy = 0.0f;
static int32_t score = 0, runCoins = 0;
static float groundOffset = 0.0f, cloudOffset = 0.0f;
static int32_t wasTouched = 0;
static uint32_t flapAnimMs = 0;

#define MAX_PIPES 4
static Pipe pipes[MAX_PIPES];
static const int32_t PIPE_W = 36;
static const int32_t PIPE_SPACING = 118;

static void int_to_str(int32_t v, char* buf) {
    if (v == 0) { buf[0] = '0'; buf[1] = '\0'; return; }
    int pos = 0;
    if (v < 0) { buf[pos++] = '-'; v = -v; }
    char tmp[12];
    int n = 0;
    while (v > 0 && n < 11) {
        tmp[n++] = (char)('0' + (v % 10));
        v /= 10;
    }
    while (n > 0) buf[pos++] = tmp[--n];
    buf[pos] = '\0';
}

static void append_str(char* dst, const char* src) {
    int i = 0;
    while (dst[i]) i++;
    int j = 0;
    while (src[j]) dst[i++] = src[j++];
    dst[i] = '\0';
}

static void load_save(void) {
    char buf[96] = {0};
    if (!kryon_fsExists(SAVE_FILE)) return;
    if (kryon_fsReadText(SAVE_FILE, buf, sizeof(buf)) <= 0) return;

    int32_t vals[9] = {0, 0, 0, 0, 0, 1, 75, 0, 1};
    int idx = 0, cur = 0, hasNum = 0;
    for (int i = 0; buf[i] != '\0' && idx < 9; i++) {
        if (buf[i] >= '0' && buf[i] <= '9') {
            cur = cur * 10 + (buf[i] - '0');
            hasNum = 1;
        } else if (buf[i] == ',' || buf[i] == '\n') {
            if (hasNum) vals[idx++] = cur;
            cur = 0; hasNum = 0;
        }
    }
    if (hasNum && idx < 9) vals[idx++] = cur;

    bestScore  = vals[0];
    totalGames = vals[1];
    totalCoins = vals[2];
    skinIdx    = vals[3] % 4;
    modeIdx    = vals[4] % 3;
    sfxEnabled = vals[5] ? 1 : 0;
    sfxVolume  = (vals[6] >= 25 && vals[6] <= 100) ? vals[6] : 75;
    skyMode    = vals[7] % 4;
    showFps    = vals[8] ? 1 : 0;
}

static void write_save(void) {
    char buf[96] = {0};
    char num[16];
    int32_t vals[9] = { bestScore, totalGames, totalCoins, skinIdx, modeIdx, sfxEnabled, sfxVolume, skyMode, showFps };
    for (int i = 0; i < 9; i++) {
        int_to_str(vals[i], num);
        append_str(buf, num);
        if (i < 8) append_str(buf, ",");
    }
    kryon_fsWriteText(SAVE_FILE, buf);
}

static void play_tone_fx(uint32_t freq, uint32_t dur) {
    if (sfxEnabled) kryon_speakerPlayTone(freq, dur, sfxVolume);
}

static void play_click_fx(void) {
    if (sfxEnabled) kryon_speakerPlayBeep("click");
}

static void set_state(int32_t next) {
    state = next;
    needsRedraw = 1;
}

static int32_t hit_rect(int32_t tx, int32_t ty, int32_t x, int32_t y, int32_t w, int32_t h) {
    return (tx >= x && tx <= x + w && ty >= y && ty <= y + h);
}

static void draw_btn(int32_t x, int32_t y, int32_t w, int32_t h, const char* lbl, uint16_t bg, uint16_t border, uint16_t txtCol, int32_t font) {
    kryon_fillRoundRect(x, y, w, h, 6, bg);
    kryon_drawRoundRect(x, y, w, h, 6, border);
    kryon_setTextColor(txtCol, bg);
    kryon_drawString(lbl, x + 10, y + (h > 26 ? 7 : 5), font);
}

static void reset_game(void) {
    birdX = (float)(sw * 0.24f);
    birdY = (float)(groundY * 0.45f);
    birdVy = 0.0f;
    score = 0;
    runCoins = 0;

    int32_t baseGap = (modeIdx == 1) ? 68 : (modeIdx == 2 ? 84 : 78);
    for (int i = 0; i < MAX_PIPES; i++) {
        pipes[i].x = (float)(sw + 40 + i * PIPE_SPACING);
        pipes[i].gapH = baseGap;
        int32_t minY = 36 + baseGap / 2;
        int32_t maxY = groundY - 24 - baseGap / 2;
        pipes[i].gapY = (int32_t)kryon_mathRandomRange((float)minY, (float)maxY);
        pipes[i].scored = 0;
        pipes[i].hasCoin = (i % 2 == 0) ? 1 : 0;
        pipes[i].coinCollected = 0;
    }
}

static void do_flap(void) {
    birdVy = (modeIdx == 2) ? -3.4f : -4.2f;
    flapAnimMs = kryon_millis();
    play_tone_fx(680, 35);
}

static uint16_t get_sky_color(void) {
    if (skyMode == 1) return COL_SKY_DAY;
    if (skyMode == 2) return COL_SKY_SUNSET;
    if (skyMode == 3) return COL_SKY_NIGHT;
    if (score >= 25) return COL_SKY_NIGHT;
    if (score >= 10) return COL_SKY_SUNSET;
    return COL_SKY_DAY;
}

static void draw_scenery(uint16_t skyCol) {
    kryon_fillScreen(skyCol);

    int32_t cOff = (int32_t)cloudOffset % (sw + 80);
    for (int i = 0; i < 3; i++) {
        int32_t cx = (i * 120 - cOff + sw + 80) % (sw + 80) - 40;
        int32_t cy = 32 + (i % 2) * 24;
        kryon_fillCircle(cx, cy + 3, 14, COL_CLOUD_SHAD);
        kryon_fillCircle(cx + 14, cy + 3, 18, COL_CLOUD_SHAD);
        kryon_fillCircle(cx, cy, 14, COL_CLOUD_WHITE);
        kryon_fillCircle(cx + 14, cy, 18, COL_CLOUD_WHITE);
        kryon_fillCircle(cx + 28, cy + 2, 12, COL_CLOUD_WHITE);
    }

    for (int i = 0; i < 5; i++) {
        int32_t hx = i * 85 - ((int32_t)(cloudOffset * 1.5f) % 85);
        kryon_fillCircle(hx + 30, groundY, 42, COL_HILL_FAR);
    }

    kryon_fillRect(0, groundY, sw, 6, COL_GROUND_TOP);
    kryon_fillRect(0, groundY + 6, sw, sh - groundY - 6, COL_GROUND_BODY);
    int32_t gOff = (int32_t)groundOffset % 24;
    for (int gx = -gOff; gx < sw + 24; gx += 24) {
        kryon_fillRect(gx, groundY + 6, 10, 4, COL_GROUND_DARK);
    }
}

static void draw_pipe(const Pipe* p) {
    int32_t px = (int32_t)p->x;
    if (px + PIPE_W < 0 || px > sw) return;

    int32_t topH = p->gapY - p->gapH / 2;
    int32_t botY = p->gapY + p->gapH / 2;
    int32_t botH = groundY - botY;

    if (topH > 0) {
        kryon_fillRect(px, 0, PIPE_W, topH, COL_PIPE_BODY);
        kryon_fillRect(px + 3, 0, 5, topH, COL_PIPE_LIGHT);
        kryon_fillRect(px + PIPE_W - 6, 0, 5, topH, COL_PIPE_DARK);
        kryon_drawRect(px, 0, PIPE_W, topH, COL_PIPE_BORDER);
        kryon_fillRect(px - 3, topH - 14, PIPE_W + 6, 14, COL_PIPE_BODY);
        kryon_drawRect(px - 3, topH - 14, PIPE_W + 6, 14, COL_PIPE_BORDER);
    }
    if (botH > 0) {
        kryon_fillRect(px, botY, PIPE_W, botH, COL_PIPE_BODY);
        kryon_fillRect(px + 3, botY, 5, botH, COL_PIPE_LIGHT);
        kryon_fillRect(px + PIPE_W - 6, botY, 5, botH, COL_PIPE_DARK);
        kryon_drawRect(px, botY, PIPE_W, botH, COL_PIPE_BORDER);
        kryon_fillRect(px - 3, botY, PIPE_W + 6, 14, COL_PIPE_BODY);
        kryon_drawRect(px - 3, botY, PIPE_W + 6, 14, COL_PIPE_BORDER);
    }
    if (p->hasCoin && !p->coinCollected) {
        int32_t cx = px + PIPE_W / 2;
        kryon_fillCircle(cx, p->gapY, 7, COL_GOLD);
        kryon_drawCircle(cx, p->gapY, 7, COL_ORANGE);
    }
}

static void draw_bird(int32_t x, int32_t y, int32_t sIdx) {
    uint16_t body = SKIN_BODY[sIdx];
    uint16_t wing = SKIN_WING[sIdx];
    kryon_fillCircle(x, y, 10, body);
    kryon_drawCircle(x, y, 10, COL_BLACK);
    int32_t wingDy = ((kryon_millis() - flapAnimMs) < 140) ? -3 : 2;
    kryon_fillRoundRect(x - 8, y + wingDy - 2, 10, 6, 3, wing);
    kryon_drawRoundRect(x - 8, y + wingDy - 2, 10, 6, 3, COL_BLACK);
    kryon_fillCircle(x + 4, y - 3, 4, COL_WHITE);
    kryon_fillCircle(x + 5, y - 3, 2, COL_BLACK);
    kryon_fillTriangle(x + 8, y, x + 15, y + 2, x + 8, y + 5, COL_ORANGE);
}

static void draw_exit_badge(void) {
    kryon_fillRoundRect(sw - 38, 4, 34, 24, 4, COL_RED);
    kryon_setTextColor(COL_WHITE, COL_RED);
    kryon_drawString("X", sw - 25, 8, 2);
}

int main(void) {
    sw = kryon_screenWidth();
    sh = kryon_screenHeight();
    if (sw <= 0) sw = 320;
    if (sh <= 0) sh = 240;
    groundY = (int32_t)(sh * 0.86f);

    int32_t useSpr = kryon_createSprite(sw, sh);
    if (useSpr) kryon_bindSprite(1);

    load_save();
    reset_game();

    uint32_t prevMs = kryon_millis();
    uint32_t fpsFrames = 0, fpsLastMs = prevMs, curFps = 0;

    while (!kryon_shouldExit()) {
        uint32_t now = kryon_millis();
        float dt = (float)(now - prevMs) / 16.6667f;
        if (dt > 2.5f) dt = 2.5f;
        if (dt < 0.05f) dt = 0.05f;
        prevMs = now;

        int32_t tx = 0, ty = 0;
        int32_t touched = kryon_getTouch(&tx, &ty);
        int32_t tapDown = (touched && !wasTouched);
        wasTouched = touched;

        int32_t keyFlap = 0, keyPause = 0;
        if (kryon_kbHasKey()) {
            int32_t k = kryon_kbGetKey();
            if (k == 'q' || k == 'Q' || k == 27) {
                if (state == STATE_MENU) break;
                set_state(STATE_MENU);
            }
            if (k == ' ' || k == 'w' || k == 'W' || k == '\r' || k == '\n') keyFlap = 1;
            if (k == 'p' || k == 'P') keyPause = 1;
        }
        int32_t action = tapDown || keyFlap;

        int32_t bW = 130, bH = 28;
        int32_t col1X = sw / 2 - bW - 8;
        int32_t col2X = sw / 2 + 8;

        if (state == STATE_MENU) {
            cloudOffset += 0.35f * dt;
            groundOffset += 1.5f * dt;
            draw_scenery(get_sky_color());

            kryon_fillRoundRect(sw / 2 - 110, 10, 220, 32, 6, COL_CARD_BG);
            kryon_drawRoundRect(sw / 2 - 110, 10, 220, 32, 6, COL_GOLD);
            kryon_setTextColor(COL_GOLD, COL_CARD_BG);
            kryon_drawString("FLAPPY BIRD", sw / 2 - 74, 15, 4);

            draw_btn(col1X, 50,  bW, bH, "PLAY",     COL_GREEN_BTN, COL_WHITE,       COL_WHITE, 2);
            draw_btn(col1X, 84,  bW, bH, "MODES",    COL_BLUE_BTN,  COL_CYAN,        COL_WHITE, 2);
            draw_btn(col1X, 118, bW, bH, "SKINS",    COL_PURPLE,    COL_GOLD,        COL_WHITE, 2);
            draw_btn(col2X, 50,  bW, bH, "STATS",    COL_CARD_BG,   COL_CARD_BORDER, COL_WHITE, 2);
            draw_btn(col2X, 84,  bW, bH, "SETTINGS", COL_CARD_BG,   COL_GRAY,        COL_WHITE, 2);
            draw_btn(col2X, 118, bW, bH, "ABOUT",    COL_CARD_BG,   COL_CYAN,        COL_WHITE, 2);

            float bob = kryon_mathSin((float)now * 0.005f) * 6.0f;
            draw_bird(sw / 2, 174 + (int32_t)bob, skinIdx);

            if (tapDown) {
                if (hit_rect(tx, ty, col1X, 50, bW, bH))       { play_click_fx(); reset_game(); set_state(STATE_READY); }
                else if (hit_rect(tx, ty, col1X, 84, bW, bH))  { play_click_fx(); set_state(STATE_MODES); }
                else if (hit_rect(tx, ty, col1X, 118, bW, bH)) { play_click_fx(); set_state(STATE_SKINS); }
                else if (hit_rect(tx, ty, col2X, 50, bW, bH))  { play_click_fx(); set_state(STATE_STATS); }
                else if (hit_rect(tx, ty, col2X, 84, bW, bH))  { play_click_fx(); set_state(STATE_SETTINGS); }
                else if (hit_rect(tx, ty, col2X, 118, bW, bH)) { play_click_fx(); set_state(STATE_ABOUT); }
            } else if (keyFlap) {
                reset_game();
                set_state(STATE_READY);
            }
        } else if (state == STATE_MODES) {
            if (needsRedraw) {
                draw_scenery(COL_SKY_DAY);
                kryon_fillRoundRect(20, 18, sw - 40, sh - 56, 8, COL_CARD_BG);
                kryon_drawRoundRect(20, 18, sw - 40, sh - 56, 8, COL_CYAN);
                kryon_setTextColor(COL_CYAN, COL_CARD_BG);
                kryon_drawString("GAME MODES", sw / 2 - 54, 26, 2);

                for (int i = 0; i < 3; i++) {
                    int32_t y = 54 + i * 34;
                    uint16_t bg = (modeIdx == i) ? COL_BLUE_BTN : COL_DARK_GRAY;
                    draw_btn(40, y, sw - 80, 28, MODE_NAMES[i], bg, (modeIdx == i) ? COL_GOLD : COL_GRAY, COL_WHITE, 2);
                }
                draw_btn(sw / 2 - 50, sh - 34, 100, 26, "BACK", COL_RED, COL_WHITE, COL_WHITE, 2);
                needsRedraw = 0;
            }
            if (tapDown) {
                for (int i = 0; i < 3; i++) {
                    if (hit_rect(tx, ty, 40, 54 + i * 34, sw - 80, 28)) {
                        modeIdx = i; write_save(); play_click_fx(); needsRedraw = 1;
                    }
                }
                if (hit_rect(tx, ty, sw / 2 - 50, sh - 34, 100, 26)) { play_click_fx(); set_state(STATE_MENU); }
            }
        } else if (state == STATE_SKINS) {
            if (needsRedraw) {
                draw_scenery(COL_SKY_DAY);
                kryon_fillRoundRect(20, 18, sw - 40, sh - 56, 8, COL_CARD_BG);
                kryon_drawRoundRect(20, 18, sw - 40, sh - 56, 8, COL_GOLD);
                kryon_setTextColor(COL_GOLD, COL_CARD_BG);
                kryon_drawString("BIRD SKINS", sw / 2 - 50, 26, 2);

                for (int i = 0; i < 4; i++) {
                    int32_t y = 50 + i * 30;
                    uint16_t bg = (skinIdx == i) ? COL_PURPLE : COL_DARK_GRAY;
                    draw_btn(36, y, sw - 120, 25, SKIN_NAMES[i], bg, (skinIdx == i) ? COL_GOLD : COL_GRAY, COL_WHITE, 2);
                    draw_bird(sw - 54, y + 12, i);
                }
                draw_btn(sw / 2 - 50, sh - 34, 100, 26, "BACK", COL_RED, COL_WHITE, COL_WHITE, 2);
                needsRedraw = 0;
            }
            if (tapDown) {
                for (int i = 0; i < 4; i++) {
                    if (hit_rect(tx, ty, 36, 50 + i * 30, sw - 72, 25)) {
                        skinIdx = i; write_save(); play_click_fx(); needsRedraw = 1;
                    }
                }
                if (hit_rect(tx, ty, sw / 2 - 50, sh - 34, 100, 26)) { play_click_fx(); set_state(STATE_MENU); }
            }
        } else if (state == STATE_STATS) {
            if (needsRedraw) {
                draw_scenery(COL_SKY_DAY);
                kryon_fillRoundRect(24, 22, sw - 48, sh - 62, 8, COL_CARD_BG);
                kryon_drawRoundRect(24, 22, sw - 48, sh - 62, 8, COL_CARD_BORDER);
                kryon_setTextColor(COL_GOLD, COL_CARD_BG);
                kryon_drawString("STATS & MEDALS", sw / 2 - 68, 30, 2);

                char lbl[36], num[12];
                kryon_setTextColor(COL_WHITE, COL_CARD_BG);
                lbl[0] = '\0'; append_str(lbl, "Best Score:   "); int_to_str(bestScore, num); append_str(lbl, num);
                kryon_drawString(lbl, 44, 62, 2);
                lbl[0] = '\0'; append_str(lbl, "Games Played: "); int_to_str(totalGames, num); append_str(lbl, num);
                kryon_drawString(lbl, 44, 88, 2);
                lbl[0] = '\0'; append_str(lbl, "Total Coins:  "); int_to_str(totalCoins, num); append_str(lbl, num);
                kryon_drawString(lbl, 44, 114, 2);

                uint16_t med = COL_DARK_GRAY;
                if (bestScore >= 40) med = COL_PLATINUM;
                else if (bestScore >= 25) med = COL_GOLD;
                else if (bestScore >= 12) med = COL_SILVER;
                else if (bestScore >= 5) med = COL_BRONZE;
                kryon_fillCircle(sw - 64, 96, 20, med);
                kryon_drawCircle(sw - 64, 96, 20, COL_WHITE);

                draw_btn(sw / 2 - 50, sh - 34, 100, 26, "BACK", COL_RED, COL_WHITE, COL_WHITE, 2);
                needsRedraw = 0;
            }
            if (tapDown && hit_rect(tx, ty, sw / 2 - 50, sh - 34, 100, 26)) { play_click_fx(); set_state(STATE_MENU); }
        } else if (state == STATE_SETTINGS) {
            if (needsRedraw) {
                draw_scenery(COL_SKY_DAY);
                kryon_fillRoundRect(16, 12, sw - 32, sh - 50, 8, COL_CARD_BG);
                kryon_drawRoundRect(16, 12, sw - 32, sh - 50, 8, COL_GRAY);
                kryon_setTextColor(COL_CYAN, COL_CARD_BG);
                kryon_drawString("SETTINGS", sw / 2 - 40, 18, 2);

                char buf[32] = "Sound FX: ";
                append_str(buf, sfxEnabled ? "ON" : "OFF");
                draw_btn(28, 42, sw - 56, 25, buf, sfxEnabled ? COL_GREEN_BTN : COL_DARK_GRAY, COL_WHITE, COL_WHITE, 2);

                char vnum[8]; int_to_str(sfxVolume, vnum);
                buf[0] = '\0'; append_str(buf, "Volume: "); append_str(buf, vnum); append_str(buf, "%");
                draw_btn(28, 72, sw - 56, 25, buf, COL_BLUE_BTN, COL_CYAN, COL_WHITE, 2);

                buf[0] = '\0'; append_str(buf, "Sky Theme: "); append_str(buf, SKY_NAMES[skyMode]);
                draw_btn(28, 102, sw - 56, 25, buf, COL_DARK_GRAY, COL_GOLD, COL_WHITE, 2);

                buf[0] = '\0'; append_str(buf, "FPS Overlay: "); append_str(buf, showFps ? "ON" : "OFF");
                draw_btn(28, 132, sw - 56, 25, buf, showFps ? COL_GREEN_BTN : COL_DARK_GRAY, COL_WHITE, COL_WHITE, 2);

                draw_btn(28, 164, 126, 24, "RESET SAVE", COL_RED, COL_WHITE, COL_WHITE, 2);
                draw_btn(sw - 140, 164, 112, 24, "BACK", COL_CARD_BORDER, COL_WHITE, COL_WHITE, 2);
                needsRedraw = 0;
            }
            if (tapDown) {
                if (hit_rect(tx, ty, 28, 42, sw - 56, 25)) {
                    sfxEnabled = !sfxEnabled; write_save(); play_click_fx(); needsRedraw = 1;
                } else if (hit_rect(tx, ty, 28, 72, sw - 56, 25)) {
                    sfxVolume += 25; if (sfxVolume > 100) sfxVolume = 25;
                    write_save(); play_click_fx(); needsRedraw = 1;
                } else if (hit_rect(tx, ty, 28, 102, sw - 56, 25)) {
                    skyMode = (skyMode + 1) % 4; write_save(); play_click_fx(); needsRedraw = 1;
                } else if (hit_rect(tx, ty, 28, 132, sw - 56, 25)) {
                    showFps = !showFps; write_save(); play_click_fx(); needsRedraw = 1;
                } else if (hit_rect(tx, ty, 28, 164, 126, 24)) {
                    bestScore = 0; totalGames = 0; totalCoins = 0;
                    write_save(); play_tone_fx(260, 80); needsRedraw = 1;
                } else if (hit_rect(tx, ty, sw - 140, 164, 112, 24)) {
                    play_click_fx(); set_state(STATE_MENU);
                }
            }
        } else if (state == STATE_ABOUT) {
            if (needsRedraw) {
                draw_scenery(COL_SKY_DAY);
                kryon_fillRoundRect(24, 24, sw - 48, sh - 66, 8, COL_CARD_BG);
                kryon_drawRoundRect(24, 24, sw - 48, sh - 66, 8, COL_CYAN);
                kryon_setTextColor(COL_GOLD, COL_CARD_BG);
                kryon_drawString("FLAPPY BIRD WAMR", sw / 2 - 74, 34, 2);
                kryon_setTextColor(COL_WHITE, COL_CARD_BG);
                kryon_drawString("Runtime: WAMR Fast Interp", 40, 68, 2);
                kryon_drawString("Target:  ESP32-S3 (Xtensa)", 40, 92, 2);
                kryon_drawString("Controls: Tap / Space / W", 40, 116, 2);
                kryon_drawString("Pause:    P   Exit: X / Q", 40, 140, 2);
                draw_btn(sw / 2 - 50, sh - 34, 100, 26, "BACK", COL_RED, COL_WHITE, COL_WHITE, 2);
                needsRedraw = 0;
            }
            if (tapDown && hit_rect(tx, ty, sw / 2 - 50, sh - 34, 100, 26)) { play_click_fx(); set_state(STATE_MENU); }
        } else if (state == STATE_READY) {
            cloudOffset += 0.35f * dt;
            groundOffset += 1.8f * dt;
            draw_scenery(get_sky_color());
            float bob = kryon_mathSin((float)now * 0.006f) * 6.0f;
            draw_bird((int32_t)birdX, (int32_t)(birdY + bob), skinIdx);

            kryon_fillRoundRect(sw / 2 - 90, 50, 180, 42, 8, COL_CARD_BG);
            kryon_drawRoundRect(sw / 2 - 90, 50, 180, 42, 8, COL_WHITE);
            kryon_setTextColor(COL_CYAN, COL_CARD_BG);
            kryon_drawString("GET READY!", sw / 2 - 48, 56, 2);
            kryon_setTextColor(COL_WHITE, COL_CARD_BG);
            kryon_drawString("Tap or Space to Flap", sw / 2 - 72, 74, 1);

            if (action) {
                set_state(STATE_PLAYING);
                do_flap();
            }
        } else if (state == STATE_PLAYING) {
            if (keyPause || (tapDown && hit_rect(tx, ty, sw - 74, 4, 30, 24))) {
                play_click_fx();
                set_state(STATE_PAUSED);
            } else {
                float speed = (modeIdx == 1) ? 3.2f : 2.3f;
                float grav  = (modeIdx == 2) ? 0.16f : 0.24f;
                cloudOffset += 0.35f * dt;
                groundOffset += speed * dt;

                if (action) do_flap();

                birdVy += grav * dt;
                if (birdVy > 6.5f) birdVy = 6.5f;
                birdY += birdVy * dt;
                if (birdY < 10.0f) { birdY = 10.0f; birdVy = 0.0f; }

                int32_t dead = (birdY + 10.0f >= groundY);

                float maxX = 0.0f;
                for (int i = 0; i < MAX_PIPES; i++) {
                    if (pipes[i].x > maxX) maxX = pipes[i].x;
                }
                for (int i = 0; i < MAX_PIPES; i++) {
                    pipes[i].x -= speed * dt;
                    if (pipes[i].x + PIPE_W < 0) {
                        pipes[i].x = maxX + PIPE_SPACING;
                        maxX = pipes[i].x;
                        int32_t minY = 36 + pipes[i].gapH / 2;
                        int32_t maxY = groundY - 24 - pipes[i].gapH / 2;
                        pipes[i].gapY = (int32_t)kryon_mathRandomRange((float)minY, (float)maxY);
                        pipes[i].scored = 0;
                        pipes[i].hasCoin = (score % 2 == 0) ? 1 : 0;
                        pipes[i].coinCollected = 0;
                    }
                    if (!pipes[i].scored && pipes[i].x + PIPE_W * 0.5f < birdX) {
                        pipes[i].scored = 1;
                        score++;
                        play_tone_fx(1046, 40);
                    }
                    if (pipes[i].hasCoin && !pipes[i].coinCollected) {
                        float dx = (pipes[i].x + PIPE_W * 0.5f) - birdX;
                        float dy = (float)pipes[i].gapY - birdY;
                        if (dx * dx + dy * dy < 18.0f * 18.0f) {
                            pipes[i].coinCollected = 1;
                            runCoins++;
                            totalCoins++;
                            play_tone_fx(1318, 45);
                        }
                    }
                    if (birdX + 8.0f > pipes[i].x && birdX - 8.0f < pipes[i].x + PIPE_W) {
                        int32_t topEdge = pipes[i].gapY - pipes[i].gapH / 2;
                        int32_t botEdge = pipes[i].gapY + pipes[i].gapH / 2;
                        if (birdY - 8.0f < topEdge || birdY + 8.0f > botEdge) dead = 1;
                    }
                }

                if (dead) {
                    totalGames++;
                    if (score > bestScore) bestScore = score;
                    write_save();
                    play_tone_fx(180, 180);
                    set_state(STATE_GAMEOVER);
                }

                uint16_t skyCol = get_sky_color();
                draw_scenery(skyCol);
                for (int i = 0; i < MAX_PIPES; i++) draw_pipe(&pipes[i]);
                draw_bird((int32_t)birdX, (int32_t)birdY, skinIdx);

                char sBuf[16];
                int_to_str(score, sBuf);
                kryon_setTextColor(COL_WHITE, skyCol);
                kryon_drawString(sBuf, sw / 2 - 6, 8, 4);

                // Pause button
                kryon_fillRoundRect(sw - 74, 4, 30, 24, 4, COL_CARD_BG);
                kryon_setTextColor(COL_WHITE, COL_CARD_BG);
                kryon_drawString("||", sw - 64, 8, 2);
            }
        } else if (state == STATE_PAUSED) {
            if (needsRedraw) {
                kryon_fillRoundRect(sw / 2 - 80, 60, 160, 96, 8, COL_CARD_BG);
                kryon_drawRoundRect(sw / 2 - 80, 60, 160, 96, 8, COL_CYAN);
                kryon_setTextColor(COL_CYAN, COL_CARD_BG);
                kryon_drawString("PAUSED", sw / 2 - 30, 70, 2);
                draw_btn(sw / 2 - 60, 96, 120, 24, "RESUME", COL_GREEN_BTN, COL_WHITE, COL_WHITE, 2);
                draw_btn(sw / 2 - 60, 124, 120, 24, "MENU",   COL_BLUE_BTN,  COL_WHITE, COL_WHITE, 2);
                needsRedraw = 0;
            }
            if (keyPause || keyFlap || (tapDown && hit_rect(tx, ty, sw / 2 - 60, 96, 120, 24))) {
                play_click_fx(); set_state(STATE_PLAYING);
            } else if (tapDown && hit_rect(tx, ty, sw / 2 - 60, 124, 120, 24)) {
                play_click_fx(); set_state(STATE_MENU);
            }
        } else if (state == STATE_GAMEOVER) {
            if (needsRedraw) {
                uint16_t skyCol = get_sky_color();
                draw_scenery(skyCol);
                for (int i = 0; i < MAX_PIPES; i++) draw_pipe(&pipes[i]);
                draw_bird((int32_t)birdX, (int32_t)birdY, skinIdx);

                int32_t cw = 216, ch = 128;
                int32_t cx = (sw - cw) / 2, cy = 32;
                kryon_fillRoundRect(cx, cy, cw, ch, 8, COL_CARD_BG);
                kryon_drawRoundRect(cx, cy, cw, ch, 8, COL_CARD_BORDER);

                kryon_setTextColor(COL_RED, COL_CARD_BG);
                kryon_drawString("GAME OVER", cx + 58, cy + 8, 2);

                uint16_t medalCol = COL_DARK_GRAY;
                if (score >= 40) medalCol = COL_PLATINUM;
                else if (score >= 25) medalCol = COL_GOLD;
                else if (score >= 12) medalCol = COL_SILVER;
                else if (score >= 5) medalCol = COL_BRONZE;
                kryon_fillCircle(cx + 38, cy + 54, 18, medalCol);
                kryon_drawCircle(cx + 38, cy + 54, 18, COL_WHITE);

                char buf[16];
                kryon_setTextColor(COL_GRAY, COL_CARD_BG);
                kryon_drawString("SCORE", cx + 90, cy + 32, 1);
                int_to_str(score, buf);
                kryon_setTextColor(COL_WHITE, COL_CARD_BG);
                kryon_drawString(buf, cx + 90, cy + 44, 2);

                kryon_setTextColor(COL_GRAY, COL_CARD_BG);
                kryon_drawString("BEST", cx + 150, cy + 32, 1);
                int_to_str(bestScore, buf);
                kryon_setTextColor(COL_GOLD, COL_CARD_BG);
                kryon_drawString(buf, cx + 150, cy + 44, 2);

                draw_btn(cx + 12, cy + 88, 90, 28, "AGAIN", COL_GREEN_BTN, COL_WHITE, COL_WHITE, 2);
                draw_btn(cx + 114, cy + 88, 90, 28, "MENU", COL_BLUE_BTN, COL_WHITE, COL_WHITE, 2);
                needsRedraw = 0;
            }
            if (tapDown) {
                int32_t cx = (sw - 216) / 2, cy = 32;
                if (hit_rect(tx, ty, cx + 12, cy + 88, 90, 28)) {
                    play_click_fx(); reset_game(); set_state(STATE_READY);
                } else if (hit_rect(tx, ty, cx + 114, cy + 88, 90, 28)) {
                    play_click_fx(); set_state(STATE_MENU);
                }
            } else if (keyFlap) {
                reset_game(); set_state(STATE_READY);
            }
        }

        // FPS Counter
        fpsFrames++;
        if (now - fpsLastMs >= 250) {
            curFps = (fpsFrames * 1000u) / (now - fpsLastMs);
            fpsFrames = 0;
            fpsLastMs = now;
        }
        if (showFps && (state == STATE_PLAYING || state == STATE_READY || state == STATE_MENU)) {
            char fpsStr[16] = "FPS: ";
            int_to_str((int32_t)curFps, fpsStr + 5);
            kryon_setTextColor(COL_GREEN_BTN, COL_BLACK);
            kryon_drawString(fpsStr, 6, 6, 1);
        }

        draw_exit_badge();

        // High-performance push: continuous on animated states, on-demand on static menus
        if (useSpr && (state == STATE_MENU || state == STATE_READY || state == STATE_PLAYING || needsRedraw == 0)) {
            kryon_pushSprite(0, 0);
        }
        kryon_delay((state == STATE_PLAYING || state == STATE_READY || state == STATE_MENU) ? 0 : 16);
    }

    if (useSpr) {
        kryon_bindSprite(0);
        kryon_deleteSprite();
    }
    return 0;
}
