#include <stdint.h>
#include <stddef.h>
#include "kryon_wasm.h"

/* Freestanding libc symbols so -nostdlib emits zero env.* imports */
void *memset(void *dst, int c, size_t n) {
    uint8_t *p = (uint8_t *)dst;
    while (n--) *p++ = (uint8_t)c;
    return dst;
}

void *memcpy(void *dst, const void *src, size_t n) {
    uint8_t *d = (uint8_t *)dst;
    const uint8_t *s = (const uint8_t *)src;
    while (n--) *d++ = *s++;
    return dst;
}

size_t strlen(const char *s) {
    size_t n = 0;
    while (s && s[n]) n++;
    return n;
}

#define PI_F        3.14159265f
#define TWO_PI_F    6.28318530f
#define WEDGE_COUNT 12
#define WEDGE_ANGLE (TWO_PI_F / 12.0f)

#define RGB565(r, g, b) ((((r) & 0xF8) << 8) | (((g) & 0xFC) << 3) | (((b) & 0xF8) >> 3))
#define COL_BLACK   0x0000
#define COL_WHITE   0xFFFF
#define COL_DARK    RGB565(18, 22, 32)
#define COL_PANEL   RGB565(32, 38, 54)
#define COL_CARD    RGB565(44, 52, 74)
#define COL_GRAY    RGB565(140, 150, 165)
#define COL_CYAN    RGB565(60, 215, 240)
#define COL_YELLOW  RGB565(250, 215, 45)
#define COL_ORANGE  RGB565(250, 125, 25)
#define COL_RED     RGB565(235, 45, 45)
#define COL_GREEN   RGB565(50, 215, 95)
#define COL_PURPLE  RGB565(175, 85, 245)

#define HUD_H        26
#define MAX_DISCS    34
#define DISC_SPACING 2.35f
#define DISC_THICK   0.22f
#define BALL_R       0.24f
#define BALL_ORBIT_Z 1.10f
#define SKIN_COUNT   4

typedef enum {
    SEG_GAP = 0,
    SEG_SAFE,
    SEG_HAZARD,
    SEG_FINISH
} SegType;

typedef enum {
    STATE_MENU = 0,
    STATE_STORE,
    STATE_SETTINGS,
    STATE_SOUND_SETTINGS,
    STATE_PLAYING,
    STATE_PAUSED,
    STATE_GAMEOVER,
    STATE_VICTORY
} GameState;

typedef struct {
    uint8_t seg[WEDGE_COUNT];
    uint8_t passed;
    uint8_t shattering;
    float   y;
    float   shatterT;
    float   spinSpeed;
    float   spinOffset;
} Disc;

typedef struct {
    uint16_t skyTop;
    uint16_t skyMid;
    uint16_t skyBot;
    uint16_t safeMain;
    uint16_t safeEdge;
    uint16_t hazardMain;
    uint16_t hazardEdge;
    uint16_t pillarMain;
} LevelTheme;

static const LevelTheme kThemes[5] = {
    { RGB565(18, 36, 72), RGB565(45, 90, 145), RGB565(145, 195, 225),
      RGB565(42, 195, 230), RGB565(210, 245, 255), RGB565(245, 45, 45), RGB565(255, 190, 80),
      RGB565(215, 224, 235) },
    { RGB565(35, 20, 68), RGB565(95, 48, 135), RGB565(215, 135, 175),
      RGB565(55, 220, 135), RGB565(205, 255, 225), RGB565(250, 85, 25), RGB565(255, 220, 90),
      RGB565(225, 218, 236) },
    { RGB565(16, 48, 46), RGB565(36, 115, 105), RGB565(155, 220, 195),
      RGB565(245, 180, 40), RGB565(255, 240, 180), RGB565(230, 30, 80), RGB565(255, 170, 200),
      RGB565(230, 226, 214) },
    { RGB565(58, 18, 38), RGB565(145, 45, 75), RGB565(245, 155, 120),
      RGB565(85, 150, 250), RGB565(210, 230, 255), RGB565(250, 210, 30), RGB565(255, 95, 30),
      RGB565(220, 225, 240) },
    { RGB565(14, 18, 30), RGB565(38, 48, 78), RGB565(90, 110, 150),
      RGB565(210, 75, 240), RGB565(250, 205, 255), RGB565(250, 40, 40), RGB565(255, 200, 90),
      RGB565(200, 208, 224) }
};

typedef struct {
    const char *name;
    const char *powerDesc;
    int32_t price;
    uint16_t mainCol;
    uint16_t stripeCol;
} BallSkin;

static const BallSkin kSkins[SKIN_COUNT] = {
    { "Classic Gold",  "Balanced Bounce",          0,   RGB565(250, 205, 40),  RGB565(255, 245, 180) },
    { "Neon Cyan",     "15% Slower Fall Control",  50,  RGB565(40, 235, 255),  RGB565(220, 255, 255) },
    { "Magma Core",    "Fireball at 2x Drop!",     120, RGB565(245, 70, 30),   RGB565(255, 215, 60)  },
    { "Royal Prism",   "+50% Score & +1 Coin",     250, RGB565(190, 75, 255),  RGB565(80, 245, 210)  }
};

/* Screen & 3D state */
static int32_t g_sw = 320, g_sh = 240, g_viewH = 214;
static GameState g_state = STATE_MENU;
static int32_t g_exitReq = 0;
static int32_t g_uiDirty = 1;
static int32_t g_uiFullDirty = 1;
static int32_t g_prevMenuIdx = -1, g_prevStoreIdx = -1, g_prevSetIdx = -1, g_prevOvIdx = -1;

/* Settings & Progression */
static int32_t g_level = 1;
static int32_t g_score = 0;
static int32_t g_bestScore = 0;
static int32_t g_coins = 0;
static int32_t g_gfxQuality = 2; /* 0=Low, 1=Med, 2=High */
static int32_t g_musicOn = 1;
static int32_t g_sfxOn = 1;
static int32_t g_volume = 80; /* 20..100 */
static int32_t g_showFps = 1;
static int32_t g_tbSensIdx = 1; /* 0=Low, 1=Med, 2=High, 3=Turbo */
static int32_t g_hasTb = 0;
static uint8_t g_skinOwned[SKIN_COUNT] = { 1, 0, 0, 0 };
static int32_t g_curSkin = 0;
static int32_t g_shields = 0;
static int32_t g_doubleCoins = 0;

static int32_t g_menuIdx = 0;
static int32_t g_storeIdx = 0;
static int32_t g_setIdx = 0;
static int32_t g_sndIdx = 0;
static int32_t g_prevSndIdx = -1;
static int32_t g_ovIdx = 0; /* 0 = Primary, 1 = Menu */
static int32_t g_tbAccumY = 0;
static int32_t g_tbAccumX = 0;
static uint32_t g_lastTbClickMs = 0;
static uint8_t  g_tbWasDown = 0;
static int32_t g_discCount = 16;
static int32_t g_levelCoinsEarned = 0;
static uint8_t g_menuMusicActive = 0;
static uint32_t g_menuMusicCheckMs = 0;
static uint32_t g_lastWavMs = 0;
static uint32_t g_coinSfxAtMs = 0;

#define SND_MENU_MUSIC   "assets/sounds/mixkit-game-level-music-689.wav"
#define SND_LVL_COMPLETE "assets/sounds/mixkit-game-level-completed-2059.wav"
#define SND_LOSE         "assets/sounds/mixkit-player-losing-or-failing-2042.wav"
#define SND_TREASURE     "assets/sounds/mixkit-video-game-treasure-2066.wav"
#define SND_COIN_WIN     "assets/sounds/mixkit-winning-a-coin-video-game-2069.wav"

/* 3D handles */
static int32_t g_wedgeMesh = -1;
static int32_t g_pillarMesh = -1;
static int32_t g_ballMesh = -1;
static int32_t g_texSafe = -1;
static int32_t g_texHazard = -1;
static int32_t g_texFinish = -1;
static int32_t g_texPillar = -1;
static int32_t g_texBall = -1;
static int32_t g_texFire = -1;

/* Gameplay state */
static Disc     g_discs[MAX_DISCS];
static float    g_towerAngle = 0.0f;
static float    g_ballY = 1.2f;
static float    g_ballVy = 0.0f;
static float    g_minBallY = 1.2f;
static float    g_camY = 1.2f;
static float    g_squashT = 0.0f;
static int32_t  g_combo = 0;
static uint8_t  g_isFireball = 0;
static uint8_t  g_shieldActive = 0;
static uint32_t g_shakeUntilMs = 0;
static uint32_t g_rng = 0x9E3779B9u;

/* HUD & FPS cache */
static int32_t  g_hudDirty = 1;
static int32_t  g_lastHudScore = -1, g_lastHudCoins = -1, g_lastHudLvl = -1, g_lastHudPct = -1, g_lastHudFps = -1;
static uint32_t g_fpsCount = 0, g_fpsTimerMs = 0;
static int32_t  g_fps = 0;

/* Touch state */
static int32_t  g_prevTouch = 0;
static int32_t  g_prevTx = 0, g_prevTy = 0;

/* Helpers */
static uint32_t hj_rand(void) {
    g_rng = g_rng * 1664525u + 1013904223u;
    return g_rng;
}

static int32_t hj_tb_clicked(void) {
    if (!g_hasTb) return 0;
    int32_t down = kryon_trackballIsPressed();
    int32_t clk  = kryon_trackballIsClicked();
    uint32_t now = kryon_millis();
    if (down) {
        if (!g_tbWasDown && (now - g_lastTbClickMs >= 240)) {
            g_tbWasDown = 1;
            g_lastTbClickMs = now;
            return 1;
        }
        g_tbWasDown = 1;
        return 0;
    }
    g_tbWasDown = 0;
    if (clk && (now - g_lastTbClickMs >= 240)) {
        g_lastTbClickMs = now;
        return 1;
    }
    return 0;
}

static int32_t hj_poll_tb_nav(int32_t *outClick) {
    *outClick = 0;
    if (!g_hasTb) return 0;
    int32_t dx = 0, dy = 0;
    kryon_trackballGetDelta(&dx, &dy);
    g_tbAccumY += dy;
    g_tbAccumX += dx;
    if (hj_tb_clicked()) *outClick = 1;
    if (g_tbAccumY >= 3) { g_tbAccumY = 0; return 1; }
    if (g_tbAccumY <= -3) { g_tbAccumY = 0; return -1; }
    return 0;
}

static void hj_sfx(uint32_t freq, uint32_t durMs, int32_t vol) {
    if (g_sfxOn && g_volume > 0) {
        int32_t scaled = (vol * g_volume) / 100;
        if (scaled < 5) scaled = 5;
        kryon_speakerPlayTone(freq, durMs, scaled);
    }
}

static void hj_play_wav(const char *path) {
    if (!g_sfxOn || g_volume <= 0) return;
    uint32_t now = kryon_millis();
    if (now - g_lastWavMs < 150) return;
    g_lastWavMs = now;
    if (kryon_speakerIsPlaying()) kryon_speakerStop();
    kryon_speakerSetVolume(g_volume);
    kryon_speakerPlayWav(path);
}

static void hj_ensure_menu_music(uint32_t nowMs) {
    if (!g_musicOn || g_volume <= 0) {
        if (g_menuMusicActive) {
            if (kryon_speakerIsPlaying()) kryon_speakerStop();
            g_menuMusicActive = 0;
        }
        return;
    }
    if (!g_menuMusicActive) {
        if (nowMs < g_menuMusicCheckMs) return;
        int32_t mVol = (g_volume * 80) / 100;
        if (mVol < 10) mVol = 10;
        kryon_speakerSetVolume(mVol);
        if (kryon_speakerPlayWav(SND_MENU_MUSIC)) {
            g_menuMusicActive = 1;
            g_menuMusicCheckMs = nowMs + 2000;
        } else {
            g_menuMusicCheckMs = nowMs + 3000;
        }
        return;
    }
    if (nowMs >= g_menuMusicCheckMs) {
        g_menuMusicCheckMs = nowMs + 1000;
        if (!kryon_speakerIsPlaying()) {
            int32_t mVol = (g_volume * 80) / 100;
            if (mVol < 10) mVol = 10;
            kryon_speakerSetVolume(mVol);
            if (kryon_speakerPlayWav(SND_MENU_MUSIC)) {
                g_menuMusicCheckMs = nowMs + 2000;
            } else {
                g_menuMusicActive = 0;
                g_menuMusicCheckMs = nowMs + 3000;
            }
        }
    }
}

static void hj_stop_menu_music(void) {
    if (g_menuMusicActive) {
        if (kryon_speakerIsPlaying()) kryon_speakerStop();
        g_menuMusicActive = 0;
    }
    g_menuMusicCheckMs = 0;
}

static int32_t hj_in_rect(int32_t px, int32_t py, int32_t x, int32_t y, int32_t w, int32_t h) {
    return (px >= x && px < x + w && py >= y && py < y + h);
}

static void hj_itoa(int32_t v, char *out) {
    char tmp[16];
    int32_t i = 0, p = 0;
    if (v < 0) { out[p++] = '-'; v = -v; }
    if (v == 0) tmp[i++] = '0';
    else {
        while (v > 0 && i < 15) {
            tmp[i++] = (char)('0' + (v % 10));
            v /= 10;
        }
    }
    while (i > 0) out[p++] = tmp[--i];
    out[p] = '\0';
}

static void hj_draw_label_int(const char *pfx, int32_t val, int32_t x, int32_t y, int32_t font) {
    char buf[40];
    int32_t i = 0;
    while (pfx[i] && i < 24) { buf[i] = pfx[i]; i++; }
    hj_itoa(val, buf + i);
    kryon_drawString(buf, x, y, font);
}

static int32_t hj_parse_int(const char *s) {
    int32_t v = 0, i = 0;
    while (s[i] >= '0' && s[i] <= '9') {
        v = v * 10 + (s[i] - '0');
        i++;
    }
    return v;
}

static void hj_load_all(void) {
    char buf[64];
    if (kryon_fsExists("best_score.txt") && kryon_fsReadText("best_score.txt", buf, sizeof(buf)) > 0) {
        g_bestScore = hj_parse_int(buf);
    }
    if (kryon_fsExists("level.txt") && kryon_fsReadText("level.txt", buf, sizeof(buf)) > 0) {
        int32_t lv = hj_parse_int(buf);
        if (lv >= 1 && lv <= 999) g_level = lv;
    }
    if (kryon_fsExists("coins.txt") && kryon_fsReadText("coins.txt", buf, sizeof(buf)) > 0) {
        g_coins = hj_parse_int(buf);
    }
    if (kryon_fsExists("settings.txt") && kryon_fsReadText("settings.txt", buf, sizeof(buf)) >= 5) {
        if (buf[0] >= '0' && buf[0] <= '2') g_gfxQuality = buf[0] - '0';
        g_musicOn = (buf[2] == '0') ? 0 : 1;
        g_showFps = (buf[4] == '0') ? 0 : 1;
        if (buf[5] == ',' && buf[6] >= '0' && buf[6] <= '3') g_tbSensIdx = buf[6] - '0';
        if (buf[7] == ',' && (buf[8] == '0' || buf[8] == '1')) g_sfxOn = buf[8] - '0';
        if (buf[9] == ',' && buf[10] >= '0' && buf[10] <= '5') g_volume = (buf[10] - '0') * 20;
    }
    if (kryon_fsExists("store.txt") && kryon_fsReadText("store.txt", buf, sizeof(buf)) >= 9) {
        for (int i = 0; i < SKIN_COUNT; i++) g_skinOwned[i] = (buf[i] == '1') ? 1 : 0;
        g_skinOwned[0] = 1;
        if (buf[4] >= '0' && buf[4] < '0' + SKIN_COUNT && g_skinOwned[buf[4] - '0']) g_curSkin = buf[4] - '0';
        g_shields = (buf[6] >= '0' && buf[6] <= '9') ? (buf[6] - '0') : 0;
        g_doubleCoins = (buf[8] == '1') ? 1 : 0;
    }
}

static void hj_save_progress(void) {
    char buf[16];
    hj_itoa(g_bestScore, buf); kryon_fsWriteText("best_score.txt", buf);
    hj_itoa(g_level, buf);     kryon_fsWriteText("level.txt", buf);
    hj_itoa(g_coins, buf);     kryon_fsWriteText("coins.txt", buf);
}

static void hj_save_settings(void) {
    char buf[16];
    buf[0] = (char)('0' + g_gfxQuality); buf[1] = ',';
    buf[2] = g_musicOn ? '1' : '0';     buf[3] = ',';
    buf[4] = g_showFps ? '1' : '0';     buf[5] = ',';
    buf[6] = (char)('0' + g_tbSensIdx);  buf[7] = ',';
    buf[8] = g_sfxOn ? '1' : '0';       buf[9] = ',';
    buf[10] = (char)('0' + (g_volume / 20)); buf[11] = '\0';
    kryon_fsWriteText("settings.txt", buf);
}

static void hj_save_store(void) {
    char buf[12];
    for (int i = 0; i < SKIN_COUNT; i++) buf[i] = g_skinOwned[i] ? '1' : '0';
    buf[4] = (char)('0' + g_curSkin); buf[5] = ',';
    buf[6] = (char)('0' + (g_shields > 9 ? 9 : g_shields)); buf[7] = ',';
    buf[8] = g_doubleCoins ? '1' : '0'; buf[9] = '\0';
    kryon_fsWriteText("store.txt", buf);
    hj_save_progress();
}

static void hj_apply_gfx_settings(void) {
    const LevelTheme *t = &kThemes[(g_level - 1) % 5];
    kryon_setShadingMode3D(g_gfxQuality > 0 ? 1 : 0);
    if (g_gfxQuality == 0) {
        kryon_setLight3D(0.0f, 1.0f, 0.0f, 0.95f, 0.05f);
        kryon_setFog3D(0, t->skyBot, 10.0f, 20.0f);
    } else if (g_gfxQuality == 1) {
        kryon_setLight3D(0.45f, 0.75f, 0.55f, 0.50f, 0.55f);
        kryon_setFog3D(0, t->skyBot, 10.0f, 20.0f);
    } else {
        kryon_setLight3D(0.55f, 0.85f, 0.45f, 0.30f, 0.85f);
        kryon_setFog3D(1, t->skyBot, 7.5f, 18.5f);
    }
}

/* Build 30-degree extruded arc wedge mesh */
static void hj_build_meshes(void) {
    const float r0 = 0.52f;
    const float r1 = 1.65f;
    const float yT = 0.0f;
    const float yB = -DISC_THICK;
    const float a0 = 0.01f;
    const float a1 = WEDGE_ANGLE - 0.01f;

    float s0 = kryon_mathSin(a0), c0 = kryon_mathCos(a0);
    float s1 = kryon_mathSin(a1), c1 = kryon_mathCos(a1);

    float p[8][3] = {
        { r0 * s0, yT, r0 * c0 }, { r1 * s0, yT, r1 * c0 },
        { r1 * s1, yT, r1 * c1 }, { r0 * s1, yT, r0 * c1 },
        { r0 * s0, yB, r0 * c0 }, { r1 * s0, yB, r1 * c0 },
        { r1 * s1, yB, r1 * c1 }, { r0 * s1, yB, r0 * c1 }
    };

    static const uint8_t faces[5][4] = {
        { 0, 1, 2, 3 }, { 1, 5, 6, 2 }, { 0, 4, 5, 1 }, { 2, 6, 7, 3 }, { 7, 6, 5, 4 }
    };
    float wV[20 * 3];
    float wUV[20 * 2];
    uint16_t wI[30];
    for (int f = 0; f < 5; f++) {
        for (int k = 0; k < 4; k++) {
            int vi = f * 4 + k;
            int pi = faces[f][k];
            wV[vi * 3 + 0] = p[pi][0];
            wV[vi * 3 + 1] = p[pi][1];
            wV[vi * 3 + 2] = p[pi][2];
            wUV[vi * 2 + 0] = (k == 1 || k == 2) ? 1.0f : 0.0f;
            wUV[vi * 2 + 1] = (k >= 2) ? 1.0f : 0.0f;
        }
        int b = f * 4;
        wI[f * 6 + 0] = (uint16_t)(b + 0); wI[f * 6 + 1] = (uint16_t)(b + 1); wI[f * 6 + 2] = (uint16_t)(b + 2);
        wI[f * 6 + 3] = (uint16_t)(b + 0); wI[f * 6 + 4] = (uint16_t)(b + 2); wI[f * 6 + 5] = (uint16_t)(b + 3);
    }
    g_wedgeMesh = kryon_createMesh3D(wV, 20, wUV, wI, 30, 1);

    float pV[24 * 3];
    float pUV[24 * 2];
    uint16_t pI[12 * 6];
    const float pr = 0.50f;
    for (int i = 0; i < 12; i++) {
        float ang = (float)i * WEDGE_ANGLE;
        float sx = kryon_mathSin(ang), cz = kryon_mathCos(ang);
        pV[i * 3 + 0] = pr * sx; pV[i * 3 + 1] =  12.0f; pV[i * 3 + 2] = pr * cz;
        pV[(i + 12) * 3 + 0] = pr * sx; pV[(i + 12) * 3 + 1] = -16.0f; pV[(i + 12) * 3 + 2] = pr * cz;
        pUV[i * 2 + 0] = (float)i / 12.0f; pUV[i * 2 + 1] = 0.0f;
        pUV[(i + 12) * 2 + 0] = (float)i / 12.0f; pUV[(i + 12) * 2 + 1] = 1.0f;

        int nxt = (i + 1) % 12;
        pI[i * 6 + 0] = (uint16_t)i;   pI[i * 6 + 1] = (uint16_t)nxt;      pI[i * 6 + 2] = (uint16_t)(nxt + 12);
        pI[i * 6 + 3] = (uint16_t)i;   pI[i * 6 + 4] = (uint16_t)(nxt + 12); pI[i * 6 + 5] = (uint16_t)(i + 12);
    }
    g_pillarMesh = kryon_createMesh3D(pV, 24, pUV, pI, 72, 1);

    const int rings = 5, secs = 8;
    float bV[48 * 3];
    float bUV[48 * 2];
    uint16_t bI[5 * 8 * 6];
    int vc = 0, ic = 0;
    for (int r = 0; r <= rings; r++) {
        float v = (float)r / (float)rings;
        float phi = v * PI_F;
        float sp = kryon_mathSin(phi), cp = kryon_mathCos(phi);
        for (int s = 0; s < secs; s++) {
            float u = (float)s / (float)secs;
            float th = u * TWO_PI_F;
            bV[vc * 3 + 0] = BALL_R * sp * kryon_mathSin(th);
            bV[vc * 3 + 1] = BALL_R * cp;
            bV[vc * 3 + 2] = BALL_R * sp * kryon_mathCos(th);
            bUV[vc * 2 + 0] = u;
            bUV[vc * 2 + 1] = v;
            vc++;
        }
    }
    for (int r = 0; r < rings; r++) {
        for (int s = 0; s < secs; s++) {
            int s2 = (s + 1) % secs;
            int a = r * secs + s, b = r * secs + s2;
            int c = (r + 1) * secs + s2, d = (r + 1) * secs + s;
            bI[ic++] = (uint16_t)a; bI[ic++] = (uint16_t)b; bI[ic++] = (uint16_t)c;
            bI[ic++] = (uint16_t)a; bI[ic++] = (uint16_t)c; bI[ic++] = (uint16_t)d;
        }
    }
    g_ballMesh = kryon_createMesh3D(bV, vc, bUV, bI, ic, 1);
}

static void hj_fill_tex(int32_t *slot, uint16_t mainC, uint16_t edgeC, int32_t mode) {
    if (*slot >= 0) { kryon_freeTexture3D(*slot); *slot = -1; }
    uint16_t px[16 * 16];
    for (int y = 0; y < 16; y++) {
        for (int x = 0; x < 16; x++) {
            if (mode == 1) {
                px[y * 16 + x] = (((x >> 2) ^ (y >> 2)) & 1) ? COL_WHITE : COL_DARK;
            } else if (mode == 2) {
                px[y * 16 + x] = ((x + y) & 3) == 0 ? COL_YELLOW : COL_ORANGE;
            } else if (mode == 3) {
                /* Hazard diagonal warning stripes */
                px[y * 16 + x] = (((x + y) >> 2) & 1) ? edgeC : mainC;
            } else if (mode == 4) {
                /* Ball skin stripe */
                px[y * 16 + x] = (y >= 5 && y <= 10) ? edgeC : mainC;
            } else {
                int border = (y == 0 || y == 15 || x == 0 || x == 15);
                px[y * 16 + x] = border ? edgeC : mainC;
            }
        }
    }
    *slot = kryon_createTexture3D(16, 16, px);
}

static void hj_apply_theme(int32_t lvl) {
    const LevelTheme *t = &kThemes[(lvl - 1) % 5];
    const BallSkin *sk = &kSkins[g_curSkin];
    hj_fill_tex(&g_texSafe,   t->safeMain,   t->safeEdge,   0);
    hj_fill_tex(&g_texHazard, t->hazardMain, t->hazardEdge, 3);
    hj_fill_tex(&g_texFinish, COL_WHITE,     COL_DARK,      1);
    hj_fill_tex(&g_texPillar, t->pillarMain, t->pillarMain, 0);
    hj_fill_tex(&g_texBall,   sk->mainCol,   sk->stripeCol, 4);
    hj_fill_tex(&g_texFire,   COL_ORANGE,    COL_YELLOW,    2);
}

static void hj_generate_level(int32_t lvl) {
    hj_apply_theme(lvl);
    hj_apply_gfx_settings();
    g_rng = (uint32_t)(lvl * 2654435761u) ^ 0xA5A55A5Au;

    g_discCount = 14 + (lvl * 2);
    if (g_discCount > MAX_DISCS) g_discCount = MAX_DISCS;

    for (int i = 0; i < g_discCount; i++) {
        Disc *d = &g_discs[i];
        d->y = -(float)i * DISC_SPACING;
        d->passed = 0;
        d->shattering = 0;
        d->shatterT = 0.0f;
        d->spinOffset = 0.0f;
        d->spinSpeed = (lvl >= 3 && i > 0 && i < g_discCount - 1 && (i % 5 == 0))
                       ? ((i & 1) ? 0.55f : -0.55f) : 0.0f;

        if (i == g_discCount - 1) {
            for (int w = 0; w < WEDGE_COUNT; w++) d->seg[w] = SEG_FINISH;
            continue;
        }

        for (int w = 0; w < WEDGE_COUNT; w++) d->seg[w] = SEG_SAFE;

        int gapW = (lvl <= 2) ? 3 : ((lvl <= 6) ? 2 : (1 + (int)(hj_rand() & 1)));
        int gapStart = (i == 0) ? 3 : (int)(hj_rand() % WEDGE_COUNT);
        for (int g = 0; g < gapW; g++) d->seg[(gapStart + g) % WEDGE_COUNT] = SEG_GAP;

        if (lvl <= 4 && (hj_rand() % 3 == 0)) {
            d->seg[(gapStart + 6) % WEDGE_COUNT] = SEG_GAP;
        }

        if (i > 0) {
            int hazMax = 1 + (lvl / 2);
            if (hazMax > 4) hazMax = 4;
            int hazCnt = (int)(hj_rand() % (uint32_t)(hazMax + 1));
            for (int h = 0; h < hazCnt; h++) {
                int hw = (int)(hj_rand() % WEDGE_COUNT);
                if (d->seg[hw] == SEG_SAFE) d->seg[hw] = SEG_HAZARD;
            }
        }
    }

    g_towerAngle = 0.0f;
    g_ballY = 1.25f;
    g_ballVy = 0.0f;
    g_minBallY = g_ballY;
    g_camY = g_ballY;
    g_squashT = 0.0f;
    g_combo = 0;
    g_isFireball = 0;
    g_shieldActive = (g_shields > 0) ? 1 : 0;
    g_levelCoinsEarned = 0;
    g_coinSfxAtMs = 0;
    g_fpsCount = 0;
    g_fpsTimerMs = kryon_millis();
    g_hudDirty = 1;
}

static int32_t hj_wedge_under_ball(const Disc *d) {
    float ang = -(g_towerAngle + d->spinOffset);
    while (ang < 0.0f) ang += TWO_PI_F;
    while (ang >= TWO_PI_F) ang -= TWO_PI_F;
    int32_t w = (int32_t)(ang / WEDGE_ANGLE);
    if (w < 0) w = 0;
    if (w >= WEDGE_COUNT) w = WEDGE_COUNT - 1;
    return w;
}

static void hj_draw_hud(void) {
    int32_t passedCnt = 0;
    for (int i = 0; i < g_discCount - 1; i++) {
        if (g_discs[i].passed) passedCnt++;
    }
    int32_t pct = (g_discCount > 1) ? ((passedCnt * 100) / (g_discCount - 1)) : 0;
    if (pct > 100) pct = 100;

    if (!g_hudDirty && g_score == g_lastHudScore && g_coins == g_lastHudCoins &&
        g_level == g_lastHudLvl && pct == g_lastHudPct && (!g_showFps || g_fps == g_lastHudFps)) {
        return;
    }
    g_hudDirty = 0;
    g_lastHudScore = g_score;
    g_lastHudCoins = g_coins;
    g_lastHudLvl = g_level;
    g_lastHudPct = pct;
    g_lastHudFps = g_fps;

    kryon_fillRect(0, 0, g_sw, HUD_H, COL_DARK);
    kryon_drawFastHLine(0, HUD_H - 1, g_sw, COL_PANEL);

    kryon_setTextColor(COL_WHITE, COL_DARK);
    hj_draw_label_int("S:", g_score, 4, 6, 1);

    kryon_setTextColor(COL_YELLOW, COL_DARK);
    hj_draw_label_int("C:", g_coins, 56, 6, 1);

    /* Level progress bar */
    kryon_setTextColor(COL_CYAN, COL_DARK);
    hj_draw_label_int("L", g_level, 108, 6, 1);
    int32_t barX = 132, barW = 58;
    kryon_fillRoundRect(barX, 7, barW, 12, 4, COL_PANEL);
    int32_t fillW = (barW * pct) / 100;
    if (fillW > 2) kryon_fillRoundRect(barX + 1, 8, fillW - 2, 10, 3, g_isFireball ? COL_ORANGE : COL_GREEN);

    if (g_showFps) {
        kryon_setTextColor(COL_GREEN, COL_DARK);
        hj_draw_label_int("F:", g_fps, 198, 6, 1);
    } else if (g_shieldActive) {
        kryon_setTextColor(COL_CYAN, COL_DARK);
        kryon_drawString("SHLD", 198, 6, 1);
    }

    kryon_fillRoundRect(g_sw - 50, 3, 46, 20, 4, COL_PANEL);
    kryon_setTextColor(COL_YELLOW, COL_PANEL);
    kryon_drawString("PAUSE", g_sw - 45, 7, 1);
}

static void hj_update_playing(float dt, uint32_t nowMs) {
    if (g_hasTb) {
        static const float kTbSens[4] = { 0.035f, 0.060f, 0.095f, 0.145f };
        int32_t tdx = 0, tdy = 0;
        kryon_trackballGetDelta(&tdx, &tdy);
        if (tdx != 0) g_towerAngle += (float)tdx * kTbSens[g_tbSensIdx];
        if (hj_tb_clicked()) { g_ovIdx = 0; g_state = STATE_PAUSED; g_uiDirty = 1; return; }
    }

    while (kryon_kbHasKey()) {
        int32_t k = kryon_kbGetKey();
        if (k == 'a' || k == 'A' || k == 'j' || k == 'J' || k == 'q' || k == 'Q') g_towerAngle -= 0.22f;
        else if (k == 'd' || k == 'D' || k == 'l' || k == 'L' || k == 'e' || k == 'E') g_towerAngle += 0.22f;
        else if (k == 'p' || k == 'P' || k == 27 || k == 8) { g_ovIdx = 0; g_state = STATE_PAUSED; g_uiDirty = 1; return; }
    }

    int32_t tx = 0, ty = 0;
    int32_t tDown = kryon_getTouch(&tx, &ty);
    if (tDown) {
        if (!g_prevTouch) {
            if (tx >= g_sw - 56 && ty <= HUD_H + 8) {
                g_ovIdx = 0;
                g_state = STATE_PAUSED;
                g_uiDirty = 1;
                g_prevTouch = 1;
                return;
            }
        } else {
            g_towerAngle += (float)(tx - g_prevTx) * 0.022f;
        }
        g_prevTx = tx;
        g_prevTy = ty;
        g_prevTouch = 1;
    } else {
        g_prevTouch = 0;
    }

    for (int i = 0; i < g_discCount; i++) {
        Disc *d = &g_discs[i];
        if (d->spinSpeed != 0.0f && !d->shattering) d->spinOffset += d->spinSpeed * dt;
        if (d->shattering) d->shatterT += dt * 3.2f;
    }

    /* Neon Cyan (skin 1) has 15% slower fall for tighter control */
    float grav = (g_curSkin == 1) ? 16.5f : 19.5f;
    float maxFall = (g_curSkin == 1) ? -12.4f : -14.5f;
    float prevBottom = g_ballY - BALL_R;
    g_ballVy -= grav * dt;
    if (g_ballVy < maxFall) g_ballVy = maxFall;
    g_ballY += g_ballVy * dt;
    float curBottom = g_ballY - BALL_R;

    if (g_squashT > 0.0f) {
        g_squashT -= dt * 5.0f;
        if (g_squashT < 0.0f) g_squashT = 0.0f;
    }

    /* Magma Core (skin 2) activates Fireball at 2 consecutive drops instead of 3 */
    int32_t smashThreshold = (g_curSkin == 2) ? 2 : 3;

    for (int i = 0; i < g_discCount; i++) {
        Disc *d = &g_discs[i];
        if (d->shattering) continue;

        /* Finish disc can never be passed/skipped: any contact at or below its surface wins */
        if (i == g_discCount - 1) {
            if (curBottom <= d->y) {
                g_ballY = d->y + BALL_R;
                g_ballVy = 0.0f;
                int32_t clearPts = 100 * g_level;
                if (g_curSkin == 3) clearPts = (clearPts * 3) / 2;
                g_score += clearPts;
                int32_t clearCoins = (15 + g_level * 5 + (g_curSkin == 3 ? 5 : 0)) * (g_doubleCoins ? 2 : 1);
                g_coins += clearCoins;
                g_levelCoinsEarned += clearCoins;
                if (g_score > g_bestScore) g_bestScore = g_score;
                hj_save_progress();
                hj_play_wav(SND_LVL_COMPLETE);
                g_coinSfxAtMs = nowMs + 1200;
                g_ovIdx = 0;
                g_state = STATE_VICTORY;
                g_uiDirty = 1;
                return;
            }
            continue;
        }

        /* Check landing on disc top BEFORE checking gap pass-through */
        if (g_ballVy < 0.0f && prevBottom >= d->y - DISC_THICK && curBottom <= d->y) {
            int32_t w = hj_wedge_under_ball(d);
            uint8_t seg = d->seg[w];
            if (seg != SEG_GAP) {
                if (g_isFireball) {
                    d->passed = 1;
                    d->shattering = 1;
                    g_isFireball = 0;
                    g_combo = 0;
                    g_ballY = d->y + BALL_R;
                    g_ballVy = 7.4f;
                    g_squashT = 1.0f;
                    g_shakeUntilMs = nowMs + 140;
                    int32_t sPts = 35 * g_level;
                    if (g_curSkin == 3) sPts = (sPts * 3) / 2;
                    g_score += sPts;
                    int32_t sGain = (3 + (g_curSkin == 3 ? 1 : 0)) * (g_doubleCoins ? 2 : 1);
                    g_coins += sGain;
                    g_levelCoinsEarned += sGain;
                    if (g_score > g_bestScore) g_bestScore = g_score;
                    g_hudDirty = 1;
                    hj_sfx(180, 80, 60);
                    break;
                }

                if (seg == SEG_HAZARD) {
                    if (g_shieldActive) {
                        g_shieldActive = 0;
                        if (g_shields > 0) g_shields--;
                        hj_save_store();
                        g_ballY = d->y + BALL_R;
                        g_ballVy = 7.8f;
                        g_squashT = 1.0f;
                        g_shakeUntilMs = nowMs + 120;
                        g_hudDirty = 1;
                        hj_sfx(660, 70, 55);
                        break;
                    }
                    hj_save_progress();
                    hj_play_wav(SND_LOSE);
                    g_ovIdx = 0;
                    g_state = STATE_GAMEOVER;
                    g_uiDirty = 1;
                    return;
                }

                g_combo = 0;
                g_isFireball = 0;
                g_ballY = d->y + BALL_R;
                g_ballVy = 7.4f;
                g_squashT = 1.0f;
                g_hudDirty = 1;
                hj_sfx(340, 35, 45);
                break;
            }
        }

        if (!d->passed && curBottom < d->y - DISC_THICK) {
            d->passed = 1;
            d->shattering = 1;
            g_combo++;
            if (g_combo >= smashThreshold) g_isFireball = 1;
            int32_t pts = 10 * g_level * (g_combo > 1 ? g_combo : 1);
            if (g_curSkin == 3) pts = (pts * 3) / 2; /* Royal Prism +50% score */
            g_score += pts;
            int32_t coinGain = ((g_combo >= smashThreshold ? 2 : 1) + (g_curSkin == 3 ? 1 : 0)) * (g_doubleCoins ? 2 : 1);
            g_coins += coinGain;
            g_levelCoinsEarned += coinGain;
            if (g_score > g_bestScore) g_bestScore = g_score;
            g_hudDirty = 1;
            hj_sfx((uint32_t)(520 + g_combo * 95), 35, 40);
        }
    }

    if (g_ballY < g_minBallY) g_minBallY = g_ballY;
    float camTarget = g_minBallY;
    g_camY += (camTarget - g_camY) * (dt * 7.5f > 1.0f ? 1.0f : dt * 7.5f);
}

static void hj_render_3d(uint32_t nowMs) {
    const LevelTheme *t = &kThemes[(g_level - 1) % 5];
    kryon_clear3D(t->skyTop);
    if (g_gfxQuality > 0) {
        kryon_drawSkyGradient3D(t->skyTop, t->skyMid, t->skyBot);
    }

    float shakeX = (g_gfxQuality > 0 && nowMs < g_shakeUntilMs) ? ((nowMs & 4) ? 0.08f : -0.08f) : 0.0f;
    kryon_setCamera3D(shakeX, g_camY + 2.6f, 5.1f, 0.0f, g_camY - 1.6f, 0.0f, 55.0f);

    kryon_drawModel3D(g_pillarMesh, 0.0f, g_camY, 0.0f, 0.0f, g_towerAngle, 0.0f, 1.0f, g_texPillar, 0, 0, 0.0f);

    float minVisY = (g_gfxQuality == 0) ? (g_camY - 7.5f) : ((g_gfxQuality == 1) ? (g_camY - 11.0f) : (g_camY - 15.0f));
    for (int i = 0; i < g_discCount; i++) {
        Disc *d = &g_discs[i];
        if (d->y > g_camY + 3.2f || d->y < minVisY) continue;
        if (d->shatterT >= 1.0f) continue;

        float baseAng = g_towerAngle + d->spinOffset;
        float sc = d->shattering ? (1.0f + d->shatterT * 0.75f) : 1.0f;
        float dy = d->shattering ? (d->y - d->shatterT * 0.8f) : d->y;

        for (int w = 0; w < WEDGE_COUNT; w++) {
            uint8_t seg = d->seg[w];
            if (seg == SEG_GAP) continue;
            int32_t tex = (seg == SEG_FINISH) ? g_texFinish : ((seg == SEG_HAZARD) ? g_texHazard : g_texSafe);
            float ang = baseAng + (float)w * WEDGE_ANGLE;
            kryon_drawModel3D(g_wedgeMesh, 0.0f, dy, 0.0f, 0.0f, ang, 0.0f, sc, tex, 0, 0, 0.0f);
        }
    }

    float bScale = 1.0f + g_squashT * 0.12f;
    int32_t bTex = g_isFireball ? g_texFire : g_texBall;
    kryon_drawModel3D(g_ballMesh, 0.0f, g_ballY, BALL_ORBIT_Z, g_ballVy * 0.08f, g_towerAngle * 0.3f, 0.0f, bScale, bTex, 0, 0, 0.0f);

    kryon_end3D(0, HUD_H);
}

static void hj_draw_coin_icon(int32_t cx, int32_t cy, int32_t r) {
    kryon_fillCircle(cx, cy, r, COL_ORANGE);
    kryon_fillCircle(cx, cy, r - 2, COL_YELLOW);
    kryon_fillCircle(cx - 2, cy - 2, 2, COL_WHITE);
}

static void hj_draw_shield_icon(int32_t cx, int32_t cy) {
    kryon_fillRoundRect(cx - 6, cy - 7, 12, 10, 3, COL_CYAN);
    kryon_fillTriangle(cx - 6, cy + 1, cx + 6, cy + 1, cx, cy + 8, COL_CYAN);
    kryon_fillCircle(cx - 2, cy - 3, 2, COL_WHITE);
}

static void hj_draw_ball_preview(int32_t cx, int32_t cy, int32_t r, uint16_t mainCol, uint16_t stripeCol) {
    kryon_fillCircle(cx + 2, cy + 2, r, COL_BLACK);
    kryon_fillCircle(cx, cy, r, mainCol);
    kryon_fillRect(cx - r + 2, cy - 2, (r - 2) * 2, 4, stripeCol);
    kryon_drawCircle(cx, cy, r, COL_WHITE);
    kryon_fillCircle(cx - r / 3, cy - r / 3, 2, COL_WHITE);
}

static void hj_draw_arcade_btn(int32_t x, int32_t y, int32_t w, int32_t h, const char *txt, int32_t sel, uint16_t baseCol, uint16_t hiCol) {
    /* Drop shadow */
    kryon_fillRoundRect(x + 2, y + 3, w, h, 8, COL_BLACK);
    /* Body */
    uint16_t body = sel ? baseCol : COL_PANEL;
    uint16_t edge = sel ? COL_WHITE : baseCol;
    kryon_fillRoundRect(x, y, w, h, 8, body);
    /* Top glossy highlight strip */
    kryon_fillRoundRect(x + 4, y + 2, w - 8, 5, 2, sel ? hiCol : COL_CARD);
    kryon_drawRoundRect(x, y, w, h, 8, edge);
    if (sel) kryon_drawRoundRect(x + 1, y + 1, w - 2, h - 2, 7, COL_YELLOW);
    kryon_setTextColor(sel ? COL_DARK : COL_WHITE, body);
    kryon_drawString(txt, x + 16, y + (h / 2) - 4, 1);
}

static void hj_draw_menu_item(int32_t i) {
    static const char *kItems[4] = { "PLAY TOWER", "BALL & POWER STORE", "SETTINGS", "EXIT GAME" };
    static const uint16_t kBase[4] = { COL_GREEN, COL_ORANGE, COL_CYAN, COL_RED };
    static const uint16_t kHi[4]   = { COL_WHITE, COL_YELLOW, COL_WHITE, COL_ORANGE };
    int32_t bw = 192, bh = 30, bx = (g_sw - bw) / 2;
    hj_draw_arcade_btn(bx, 82 + i * 36, bw, bh, kItems[i], g_menuIdx == i, kBase[i], kHi[i]);
}

static void hj_exit_game(void) {
    hj_stop_menu_music();
    if (g_wedgeMesh  >= 0) kryon_freeMesh3D(g_wedgeMesh);
    if (g_pillarMesh >= 0) kryon_freeMesh3D(g_pillarMesh);
    if (g_ballMesh   >= 0) kryon_freeMesh3D(g_ballMesh);
    if (g_texSafe    >= 0) kryon_freeTexture3D(g_texSafe);
    if (g_texHazard  >= 0) kryon_freeTexture3D(g_texHazard);
    if (g_texFinish  >= 0) kryon_freeTexture3D(g_texFinish);
    if (g_texPillar  >= 0) kryon_freeTexture3D(g_texPillar);
    if (g_texBall    >= 0) kryon_freeTexture3D(g_texBall);
    if (g_texFire    >= 0) kryon_freeTexture3D(g_texFire);
    kryon_exit();
}

static void hj_run_menu(void) {
    int32_t bw = 192, bh = 30, bx = (g_sw - bw) / 2;

    if (g_uiFullDirty) {
        g_uiFullDirty = 0;
        g_uiDirty = 0;
        g_prevMenuIdx = g_menuIdx;
        kryon_fillScreen(COL_DARK);

        /* Decorative arcade stripes */
        kryon_fillRect(0, 0, g_sw, HUD_H, COL_PANEL);
        kryon_drawFastHLine(0, HUD_H - 1, g_sw, COL_CYAN);
        kryon_setTextColor(COL_CYAN, COL_PANEL);
        hj_draw_label_int("LVL ", g_level, 8, 6, 1);
        kryon_setTextColor(COL_WHITE, COL_PANEL);
        hj_draw_label_int("BEST ", g_bestScore, 92, 6, 1);
        hj_draw_coin_icon(g_sw - 78, 12, 6);
        kryon_setTextColor(COL_YELLOW, COL_PANEL);
        hj_draw_label_int("", g_coins, g_sw - 66, 6, 1);

        /* Floating Game Title Badge */
        kryon_fillRoundRect(34, 34, g_sw - 68, 38, 10, COL_BLACK);
        kryon_fillRoundRect(32, 32, g_sw - 68, 38, 10, COL_PANEL);
        kryon_drawRoundRect(32, 32, g_sw - 68, 38, 10, COL_CYAN);
        kryon_setTextColor(COL_YELLOW, COL_PANEL);
        kryon_drawString("HELIX", 62, 42, 2);
        kryon_setTextColor(COL_CYAN, COL_PANEL);
        kryon_drawString("JUMP 3D", 136, 42, 2);

        for (int i = 0; i < 4; i++) hj_draw_menu_item(i);
    } else if (g_uiDirty) {
        g_uiDirty = 0;
        if (g_prevMenuIdx >= 0 && g_prevMenuIdx < 4 && g_prevMenuIdx != g_menuIdx) {
            hj_draw_menu_item(g_prevMenuIdx);
        }
        hj_draw_menu_item(g_menuIdx);
        g_prevMenuIdx = g_menuIdx;
    }

    int32_t tbClick = 0;
    int32_t tbNav = hj_poll_tb_nav(&tbClick);
    if (tbNav < 0 && g_menuIdx > 0) { g_menuIdx--; g_uiDirty = 1; hj_sfx(600, 20, 30); }
    else if (tbNav > 0 && g_menuIdx < 3) { g_menuIdx++; g_uiDirty = 1; hj_sfx(600, 20, 30); }

    int32_t activate = tbClick;
    while (kryon_kbHasKey()) {
        int32_t k = kryon_kbGetKey();
        if (k == 'w' || k == 'W') { if (g_menuIdx > 0) { g_menuIdx--; g_uiDirty = 1; hj_sfx(600, 20, 30); } }
        else if (k == 's' || k == 'S') { if (g_menuIdx < 3) { g_menuIdx++; g_uiDirty = 1; hj_sfx(600, 20, 30); } }
        else if (k >= '1' && k <= '4') { g_menuIdx = k - '1'; activate = 1; }
        else if (k == ' ' || k == '\r' || k == '\n') { activate = 1; }
    }
    if (activate) {
        if (g_menuIdx == 0) { hj_stop_menu_music(); hj_sfx(740, 25, 35); g_score = 0; hj_generate_level(g_level); g_state = STATE_PLAYING; }
        else if (g_menuIdx == 1) { hj_sfx(740, 25, 35); g_storeIdx = 0; g_state = STATE_STORE; g_uiFullDirty = 1; }
        else if (g_menuIdx == 2) { hj_sfx(740, 25, 35); g_setIdx = 0; g_state = STATE_SETTINGS; g_uiFullDirty = 1; }
        else { hj_exit_game(); }
    }

    int32_t tx = 0, ty = 0;
    int32_t td = kryon_getTouch(&tx, &ty);
    if (td && !g_prevTouch) {
        for (int i = 0; i < 4; i++) {
            if (hj_in_rect(tx, ty, bx, 82 + i * 36, bw, bh)) {
                g_menuIdx = i;
                if (i == 0) { hj_stop_menu_music(); hj_sfx(740, 25, 35); g_score = 0; hj_generate_level(g_level); g_state = STATE_PLAYING; }
                else if (i == 1) { hj_sfx(740, 25, 35); g_storeIdx = 0; g_state = STATE_STORE; g_uiFullDirty = 1; }
                else if (i == 2) { hj_sfx(740, 25, 35); g_setIdx = 0; g_state = STATE_SETTINGS; g_uiFullDirty = 1; }
                else { hj_exit_game(); }
            }
        }
    }
    g_prevTouch = td;
}

static void hj_buy_store_item(int32_t idx) {
    if (idx < SKIN_COUNT) {
        if (g_skinOwned[idx]) {
            g_curSkin = idx;
            hj_save_store();
            hj_sfx(780, 45, 45);
            g_uiDirty = 1;
        } else if (g_coins >= kSkins[idx].price) {
            g_coins -= kSkins[idx].price;
            g_skinOwned[idx] = 1;
            g_curSkin = idx;
            hj_save_store();
            g_menuMusicActive = 0;
            hj_play_wav(SND_TREASURE);
            g_uiDirty = 1;
        } else {
            hj_sfx(180, 50, 40);
        }
    } else if (idx == SKIN_COUNT) {
        if (g_coins >= 80 && g_shields < 9) {
            g_coins -= 80;
            g_shields++;
            hj_save_store();
            g_menuMusicActive = 0;
            hj_play_wav(SND_TREASURE);
            g_uiDirty = 1;
        }
    } else if (idx == SKIN_COUNT + 1) {
        if (!g_doubleCoins && g_coins >= 150) {
            g_coins -= 150;
            g_doubleCoins = 1;
            hj_save_store();
            g_menuMusicActive = 0;
            hj_play_wav(SND_TREASURE);
            g_uiDirty = 1;
        }
    } else {
        g_state = STATE_MENU;
        g_uiFullDirty = 1;
    }
}

static void hj_draw_store_item(int32_t i) {
    if (i < SKIN_COUNT) {
        int32_t y = 34 + i * 28;
        int32_t sel = (g_storeIdx == i);
        uint16_t bg = sel ? COL_CARD : COL_PANEL;
        kryon_fillRoundRect(10, y, g_sw - 22, 25, 6, bg);
        kryon_drawRoundRect(10, y, g_sw - 22, 25, 6, sel ? COL_YELLOW : COL_CARD);
        hj_draw_ball_preview(24, y + 12, 8, kSkins[i].mainCol, kSkins[i].stripeCol);
        kryon_setTextColor(sel ? COL_YELLOW : COL_WHITE, bg);
        kryon_drawString(kSkins[i].name, 38, y + 3, 1);
        kryon_setTextColor(COL_CYAN, bg);
        kryon_drawString(kSkins[i].powerDesc, 38, y + 14, 1);
        if (g_curSkin == i) {
            kryon_fillRoundRect(g_sw - 78, y + 4, 62, 17, 5, COL_GREEN);
            kryon_setTextColor(COL_DARK, COL_GREEN);
            kryon_drawString("ACTIVE", g_sw - 68, y + 8, 1);
        } else if (g_skinOwned[i]) {
            kryon_fillRoundRect(g_sw - 72, y + 4, 56, 17, 5, COL_CYAN);
            kryon_setTextColor(COL_DARK, COL_CYAN);
            kryon_drawString("EQUIP", g_sw - 60, y + 8, 1);
        } else {
            kryon_fillRoundRect(g_sw - 68, y + 4, 52, 17, 5, COL_ORANGE);
            kryon_setTextColor(COL_DARK, COL_ORANGE);
            hj_draw_label_int("$", kSkins[i].price, g_sw - 58, y + 8, 1);
        }
    } else if (i == SKIN_COUNT) {
        int32_t yPow = 34 + SKIN_COUNT * 28;
        int32_t pw = (g_sw - 28) / 2;
        uint16_t bgSh = (g_storeIdx == SKIN_COUNT) ? COL_CARD : COL_PANEL;
        kryon_fillRoundRect(10, yPow, pw, 28, 6, bgSh);
        kryon_drawRoundRect(10, yPow, pw, 28, 6, g_storeIdx == SKIN_COUNT ? COL_CYAN : COL_CARD);
        hj_draw_shield_icon(22, yPow + 14);
        kryon_setTextColor(COL_CYAN, bgSh);
        hj_draw_label_int("Shield x", g_shields, 34, yPow + 4, 1);
        kryon_setTextColor(COL_YELLOW, bgSh);
        kryon_drawString("$80 (1 Hit)", 34, yPow + 16, 1);
    } else if (i == SKIN_COUNT + 1) {
        int32_t yPow = 34 + SKIN_COUNT * 28;
        int32_t pw = (g_sw - 28) / 2;
        uint16_t bg2x = (g_storeIdx == SKIN_COUNT + 1) ? COL_CARD : COL_PANEL;
        kryon_fillRoundRect(16 + pw, yPow, pw, 28, 6, bg2x);
        kryon_drawRoundRect(16 + pw, yPow, pw, 28, 6, g_storeIdx == SKIN_COUNT + 1 ? COL_PURPLE : COL_CARD);
        hj_draw_coin_icon(28 + pw, yPow + 14, 6);
        kryon_setTextColor(COL_ORANGE, bg2x);
        kryon_drawString("2x Coins", 40 + pw, yPow + 4, 1);
        kryon_setTextColor(g_doubleCoins ? COL_GREEN : COL_YELLOW, bg2x);
        kryon_drawString(g_doubleCoins ? "OWNED" : "$150", 40 + pw, yPow + 16, 1);
    } else {
        int32_t yPow = 34 + SKIN_COUNT * 28;
        hj_draw_arcade_btn(10, yPow + 33, g_sw - 22, 26, "BACK TO MENU", g_storeIdx == SKIN_COUNT + 2, COL_CYAN, COL_WHITE);
    }
}

static void hj_run_store(void) {
    if (g_uiFullDirty) {
        g_uiFullDirty = 0;
        g_uiDirty = 0;
        g_prevStoreIdx = g_storeIdx;
        kryon_fillScreen(COL_DARK);

        /* Arcade Store Header */
        kryon_fillRect(0, 0, g_sw, 30, COL_PANEL);
        kryon_drawFastHLine(0, 29, g_sw, COL_ORANGE);
        kryon_setTextColor(COL_YELLOW, COL_PANEL);
        kryon_drawString("BALL & POWER STORE", 10, 7, 2);
        kryon_fillRoundRect(g_sw - 86, 4, 78, 22, 11, COL_DARK);
        kryon_drawRoundRect(g_sw - 86, 4, 78, 22, 11, COL_YELLOW);
        hj_draw_coin_icon(g_sw - 75, 15, 6);
        kryon_setTextColor(COL_YELLOW, COL_DARK);
        hj_draw_label_int("", g_coins, g_sw - 64, 11, 1);

        for (int i = 0; i <= SKIN_COUNT + 2; i++) hj_draw_store_item(i);
    } else if (g_uiDirty) {
        g_uiDirty = 0;
        /* Update coins badge + changed rows only (zero flicker!) */
        kryon_fillRoundRect(g_sw - 86, 4, 78, 22, 11, COL_DARK);
        kryon_drawRoundRect(g_sw - 86, 4, 78, 22, 11, COL_YELLOW);
        hj_draw_coin_icon(g_sw - 75, 15, 6);
        kryon_setTextColor(COL_YELLOW, COL_DARK);
        hj_draw_label_int("", g_coins, g_sw - 64, 11, 1);
        if (g_prevStoreIdx >= 0 && g_prevStoreIdx != g_storeIdx) hj_draw_store_item(g_prevStoreIdx);
        for (int i = 0; i < SKIN_COUNT; i++) {
            if (i == g_storeIdx || i == g_prevStoreIdx || g_skinOwned[i]) hj_draw_store_item(i);
        }
        if (g_storeIdx >= SKIN_COUNT) hj_draw_store_item(g_storeIdx);
        g_prevStoreIdx = g_storeIdx;
    }

    int32_t tbClick = 0;
    int32_t tbNav = hj_poll_tb_nav(&tbClick);
    if (tbNav < 0 && g_storeIdx > 0) { g_storeIdx--; g_uiDirty = 1; hj_sfx(600, 20, 30); }
    else if (tbNav > 0 && g_storeIdx < SKIN_COUNT + 2) { g_storeIdx++; g_uiDirty = 1; hj_sfx(600, 20, 30); }
    if (tbClick) hj_buy_store_item(g_storeIdx);

    while (kryon_kbHasKey()) {
        int32_t k = kryon_kbGetKey();
        if (k == 'w' || k == 'W') { if (g_storeIdx > 0) { g_storeIdx--; g_uiDirty = 1; } }
        else if (k == 's' || k == 'S') { if (g_storeIdx < SKIN_COUNT + 2) { g_storeIdx++; g_uiDirty = 1; } }
        else if (k == ' ' || k == '\r' || k == '\n') hj_buy_store_item(g_storeIdx);
        else if (k == 27 || k == 'b' || k == 'B' || k == 8) { g_state = STATE_MENU; g_uiFullDirty = 1; }
    }

    int32_t tx = 0, ty = 0;
    int32_t td = kryon_getTouch(&tx, &ty);
    if (td && !g_prevTouch) {
        for (int i = 0; i < SKIN_COUNT; i++) {
            int32_t y = 34 + i * 28;
            if (hj_in_rect(tx, ty, 10, y, g_sw - 22, 25)) { g_storeIdx = i; hj_buy_store_item(i); }
        }
        int32_t yPow = 34 + SKIN_COUNT * 28;
        int32_t pw = (g_sw - 28) / 2;
        if (hj_in_rect(tx, ty, 10, yPow, pw, 28)) { g_storeIdx = SKIN_COUNT; hj_buy_store_item(SKIN_COUNT); }
        else if (hj_in_rect(tx, ty, 16 + pw, yPow, pw, 28)) { g_storeIdx = SKIN_COUNT + 1; hj_buy_store_item(SKIN_COUNT + 1); }
        else if (hj_in_rect(tx, ty, 10, yPow + 33, g_sw - 22, 26)) { g_storeIdx = SKIN_COUNT + 2; hj_buy_store_item(SKIN_COUNT + 2); }
    }
    g_prevTouch = td;
}

static void hj_toggle_setting(int32_t idx) {
    int32_t backIdx = g_hasTb ? 4 : 3;
    if (idx == 0) g_gfxQuality = (g_gfxQuality + 1) % 3;
    else if (idx == 1) { g_sndIdx = 0; g_state = STATE_SOUND_SETTINGS; g_uiFullDirty = 1; hj_sfx(740, 35, 40); return; }
    else if (idx == 2) g_showFps = !g_showFps;
    else if (g_hasTb && idx == 3) g_tbSensIdx = (g_tbSensIdx + 1) % 4;
    else if (idx == backIdx) { g_state = STATE_MENU; g_uiFullDirty = 1; return; }
    hj_apply_gfx_settings();
    hj_save_settings();
    hj_sfx(740, 40, 40);
    g_uiDirty = 1;
}

static void hj_draw_setting_item(int32_t i) {
    static const char *kGfxNames[3] = { "Graphics: LOW (Fast)", "Graphics: MEDIUM", "Graphics: HIGH (Fog)" };
    static const char *kTbNames[4]  = { "Trackball: LOW", "Trackball: MEDIUM", "Trackball: HIGH", "Trackball: TURBO" };
    int32_t bx = 20, bw = g_sw - 40;
    int32_t bh = g_hasTb ? 28 : 34;
    int32_t step = g_hasTb ? 34 : 42;
    int32_t y0 = g_hasTb ? 42 : 48;
    int32_t backIdx = g_hasTb ? 4 : 3;

    if (i == 0) hj_draw_arcade_btn(bx, y0 + 0 * step, bw, bh, kGfxNames[g_gfxQuality], g_setIdx == 0, COL_CYAN, COL_WHITE);
    else if (i == 1) hj_draw_arcade_btn(bx, y0 + 1 * step, bw, bh, "Sound Settings  >", g_setIdx == 1, COL_GREEN, COL_WHITE);
    else if (i == 2) hj_draw_arcade_btn(bx, y0 + 2 * step, bw, bh, g_showFps ? "Show FPS: ON" : "Show FPS: OFF", g_setIdx == 2, g_showFps ? COL_YELLOW : COL_GRAY, COL_WHITE);
    else if (g_hasTb && i == 3) hj_draw_arcade_btn(bx, y0 + 3 * step, bw, bh, kTbNames[g_tbSensIdx], g_setIdx == 3, COL_PURPLE, COL_WHITE);
    else if (i == backIdx) hj_draw_arcade_btn(bx, y0 + backIdx * step + (g_hasTb ? 4 : 8), bw, bh, "BACK TO MENU", g_setIdx == backIdx, COL_ORANGE, COL_YELLOW);
}

static void hj_run_settings(void) {
    int32_t maxIdx = g_hasTb ? 4 : 3;
    if (g_uiFullDirty) {
        g_uiFullDirty = 0;
        g_uiDirty = 0;
        g_prevSetIdx = g_setIdx;
        kryon_fillScreen(COL_DARK);
        kryon_fillRect(0, 0, g_sw, 34, COL_PANEL);
        kryon_drawFastHLine(0, 33, g_sw, COL_CYAN);
        kryon_setTextColor(COL_CYAN, COL_PANEL);
        kryon_drawString("GAME SETTINGS", 14, 9, 2);
        for (int i = 0; i <= maxIdx; i++) hj_draw_setting_item(i);
    } else if (g_uiDirty) {
        g_uiDirty = 0;
        if (g_prevSetIdx >= 0 && g_prevSetIdx <= maxIdx && g_prevSetIdx != g_setIdx) hj_draw_setting_item(g_prevSetIdx);
        hj_draw_setting_item(g_setIdx);
        g_prevSetIdx = g_setIdx;
    }

    int32_t tbClick = 0;
    int32_t tbNav = hj_poll_tb_nav(&tbClick);
    if (tbNav < 0 && g_setIdx > 0) { g_setIdx--; g_uiDirty = 1; hj_sfx(600, 20, 30); }
    else if (tbNav > 0 && g_setIdx < maxIdx) { g_setIdx++; g_uiDirty = 1; hj_sfx(600, 20, 30); }
    if (tbClick) hj_toggle_setting(g_setIdx);

    while (kryon_kbHasKey()) {
        int32_t k = kryon_kbGetKey();
        if (k == 'w' || k == 'W') { if (g_setIdx > 0) { g_setIdx--; g_uiDirty = 1; } }
        else if (k == 's' || k == 'S') { if (g_setIdx < maxIdx) { g_setIdx++; g_uiDirty = 1; } }
        else if (k == ' ' || k == '\r' || k == '\n') hj_toggle_setting(g_setIdx);
        else if (k == 27 || k == 'b' || k == 'B' || k == 8) { g_state = STATE_MENU; g_uiFullDirty = 1; }
    }

    int32_t tx = 0, ty = 0;
    int32_t td = kryon_getTouch(&tx, &ty);
    if (td && !g_prevTouch) {
        int32_t bh = g_hasTb ? 28 : 34;
        int32_t step = g_hasTb ? 34 : 42;
        int32_t y0 = g_hasTb ? 42 : 48;
        for (int i = 0; i <= maxIdx; i++) {
            int32_t y = y0 + i * step + (i == maxIdx ? (g_hasTb ? 4 : 8) : 0);
            if (hj_in_rect(tx, ty, 20, y, g_sw - 40, bh)) { g_setIdx = i; hj_toggle_setting(i); break; }
        }
    }
    g_prevTouch = td;
}

static void hj_toggle_sound_setting(int32_t idx) {
    if (idx == 0) {
        g_musicOn = !g_musicOn;
        if (!g_musicOn) hj_stop_menu_music();
        else hj_ensure_menu_music(kryon_millis());
    } else if (idx == 1) {
        g_sfxOn = !g_sfxOn;
    } else if (idx == 2) {
        g_volume = (g_volume >= 100) ? 0 : (g_volume + 20);
        int32_t mVol = (g_volume * 80) / 100;
        kryon_speakerSetVolume(g_volume > 0 ? (mVol < 10 ? 10 : mVol) : 0);
        if (g_volume == 0) hj_stop_menu_music();
    } else {
        g_state = STATE_SETTINGS;
        g_uiFullDirty = 1;
        return;
    }
    hj_save_settings();
    hj_sfx(740, 40, 40);
    g_uiDirty = 1;
}

static void hj_draw_sound_item(int32_t i) {
    int32_t bx = 20, bw = g_sw - 40;
    if (i == 0) {
        hj_draw_arcade_btn(bx, 48, bw, 34, g_musicOn ? "Menu Music: ON" : "Menu Music: OFF", g_sndIdx == 0, g_musicOn ? COL_GREEN : COL_RED, COL_WHITE);
    } else if (i == 1) {
        hj_draw_arcade_btn(bx, 90, bw, 34, g_sfxOn ? "Game Sound SFX: ON" : "Game Sound SFX: OFF", g_sndIdx == 1, g_sfxOn ? COL_CYAN : COL_RED, COL_WHITE);
    } else if (i == 2) {
        char vBuf[24];
        vBuf[0]='V';vBuf[1]='o';vBuf[2]='l';vBuf[3]='u';vBuf[4]='m';vBuf[5]='e';vBuf[6]=':';vBuf[7]=' ';
        hj_itoa(g_volume, vBuf + 8);
        int32_t l = (int32_t)strlen(vBuf);
        vBuf[l++] = '%'; vBuf[l] = '\0';
        hj_draw_arcade_btn(bx, 132, bw, 34, vBuf, g_sndIdx == 2, COL_YELLOW, COL_WHITE);
    } else {
        hj_draw_arcade_btn(bx, 182, bw, 34, "BACK TO SETTINGS", g_sndIdx == 3, COL_ORANGE, COL_YELLOW);
    }
}

static void hj_run_sound_settings(void) {
    if (g_uiFullDirty) {
        g_uiFullDirty = 0;
        g_uiDirty = 0;
        g_prevSndIdx = g_sndIdx;
        kryon_fillScreen(COL_DARK);
        kryon_fillRect(0, 0, g_sw, 34, COL_PANEL);
        kryon_drawFastHLine(0, 33, g_sw, COL_GREEN);
        kryon_setTextColor(COL_GREEN, COL_PANEL);
        kryon_drawString("SOUND SETTINGS", 14, 9, 2);
        for (int i = 0; i < 4; i++) hj_draw_sound_item(i);
    } else if (g_uiDirty) {
        g_uiDirty = 0;
        if (g_prevSndIdx >= 0 && g_prevSndIdx < 4 && g_prevSndIdx != g_sndIdx) hj_draw_sound_item(g_prevSndIdx);
        hj_draw_sound_item(g_sndIdx);
        g_prevSndIdx = g_sndIdx;
    }

    int32_t tbClick = 0;
    int32_t tbNav = hj_poll_tb_nav(&tbClick);
    if (tbNav < 0 && g_sndIdx > 0) { g_sndIdx--; g_uiDirty = 1; hj_sfx(600, 20, 30); }
    else if (tbNav > 0 && g_sndIdx < 3) { g_sndIdx++; g_uiDirty = 1; hj_sfx(600, 20, 30); }
    if (tbClick) hj_toggle_sound_setting(g_sndIdx);

    while (kryon_kbHasKey()) {
        int32_t k = kryon_kbGetKey();
        if (k == 'w' || k == 'W') { if (g_sndIdx > 0) { g_sndIdx--; g_uiDirty = 1; } }
        else if (k == 's' || k == 'S') { if (g_sndIdx < 3) { g_sndIdx++; g_uiDirty = 1; } }
        else if (k == ' ' || k == '\r' || k == '\n') hj_toggle_sound_setting(g_sndIdx);
        else if (k == 27 || k == 'b' || k == 'B' || k == 8) { g_state = STATE_SETTINGS; g_uiFullDirty = 1; }
    }

    int32_t tx = 0, ty = 0;
    int32_t td = kryon_getTouch(&tx, &ty);
    if (td && !g_prevTouch) {
        if (hj_in_rect(tx, ty, 20, 48, g_sw - 40, 34)) { g_sndIdx = 0; hj_toggle_sound_setting(0); }
        else if (hj_in_rect(tx, ty, 20, 90, g_sw - 40, 34)) { g_sndIdx = 1; hj_toggle_sound_setting(1); }
        else if (hj_in_rect(tx, ty, 20, 132, g_sw - 40, 34)) { g_sndIdx = 2; hj_toggle_sound_setting(2); }
        else if (hj_in_rect(tx, ty, 20, 182, g_sw - 40, 34)) { g_sndIdx = 3; hj_toggle_sound_setting(3); }
    }
    g_prevTouch = td;
}

static void hj_draw_overlay(const char *title, uint16_t titleCol, const char *sub, const char *btnTxt) {
    int32_t cw = 232, ch = 142;
    int32_t cx = (g_sw - cw) / 2;
    int32_t cy = HUD_H + (g_viewH - ch) / 2;

    /* Modal shadow & card */
    kryon_fillRoundRect(cx + 4, cy + 5, cw, ch, 12, COL_BLACK);
    kryon_fillRoundRect(cx, cy, cw, ch, 12, COL_DARK);
    kryon_fillRoundRect(cx + 2, cy + 2, cw - 4, 34, 10, titleCol);
    kryon_drawRoundRect(cx, cy, cw, ch, 12, COL_WHITE);

    kryon_setTextColor(COL_DARK, titleCol);
    kryon_drawString(title, cx + 22, cy + 11, 2);

    kryon_setTextColor(COL_GRAY, COL_DARK);
    kryon_drawString(sub, cx + 20, cy + 44, 1);

    /* Stat pills */
    kryon_fillRoundRect(cx + 14, cy + 60, 96, 24, 6, COL_PANEL);
    kryon_setTextColor(COL_WHITE, COL_PANEL);
    hj_draw_label_int("SCORE ", g_score, cx + 20, cy + 68, 1);

    kryon_fillRoundRect(cx + 120, cy + 60, 96, 24, 6, COL_PANEL);
    hj_draw_coin_icon(cx + 131, cy + 72, 5);
    kryon_setTextColor(COL_YELLOW, COL_PANEL);
    hj_draw_label_int("", g_coins, cx + 140, cy + 68, 1);

    hj_draw_arcade_btn(cx + 12,  cy + 94, 114, 34, btnTxt, g_ovIdx == 0, titleCol, COL_WHITE);
    hj_draw_arcade_btn(cx + 134, cy + 94, 84,  34, "MENU",   g_ovIdx == 1, COL_CYAN, COL_WHITE);
}

static void hj_draw_victory_dialog(void) {
    int32_t cw = 246, ch = 158;
    int32_t cx = (g_sw - cw) / 2;
    int32_t cy = HUD_H + (g_viewH - ch) / 2;

    /* Shadow + Glowing Gold/Green Victory Card */
    kryon_fillRoundRect(cx + 4, cy + 5, cw, ch, 12, COL_BLACK);
    kryon_fillRoundRect(cx, cy, cw, ch, 12, COL_DARK);
    kryon_fillRoundRect(cx + 2, cy + 2, cw - 4, 34, 10, COL_GREEN);
    kryon_drawRoundRect(cx, cy, cw, ch, 12, COL_YELLOW);

    /* Decorative stars on header */
    kryon_fillCircle(cx + 18, cy + 19, 5, COL_YELLOW);
    kryon_fillCircle(cx + cw - 18, cy + 19, 5, COL_YELLOW);
    kryon_setTextColor(COL_DARK, COL_GREEN);
    hj_draw_label_int("LEVEL ", g_level, cx + 44, cy + 11, 2);
    kryon_drawString("CLEAR!", cx + 132, cy + 11, 2);

    /* Highlighted Coin Reward Banner */
    kryon_fillRoundRect(cx + 14, cy + 42, cw - 28, 34, 8, COL_PANEL);
    kryon_drawRoundRect(cx + 14, cy + 42, cw - 28, 34, 8, COL_YELLOW);
    hj_draw_coin_icon(cx + 32, cy + 59, 9);
    kryon_setTextColor(COL_YELLOW, COL_PANEL);
    hj_draw_label_int("+", g_levelCoinsEarned, cx + 48, cy + 51, 2);
    kryon_setTextColor(COL_WHITE, COL_PANEL);
    kryon_drawString("COINS EARNED!", cx + 98, cy + 55, 1);

    /* Score & Total Coins Pills */
    kryon_fillRoundRect(cx + 14, cy + 82, 104, 22, 6, COL_PANEL);
    kryon_setTextColor(COL_CYAN, COL_PANEL);
    hj_draw_label_int("SCORE ", g_score, cx + 20, cy + 89, 1);

    kryon_fillRoundRect(cx + 126, cy + 82, 106, 22, 6, COL_PANEL);
    hj_draw_coin_icon(cx + 137, cy + 93, 5);
    kryon_setTextColor(COL_YELLOW, COL_PANEL);
    hj_draw_label_int("TOT ", g_coins, cx + 146, cy + 89, 1);

    hj_draw_arcade_btn(cx + 14,  cy + 112, 122, 34, "NEXT LVL", g_ovIdx == 0, COL_GREEN, COL_WHITE);
    hj_draw_arcade_btn(cx + 144, cy + 112, 88,  34, "MENU",     g_ovIdx == 1, COL_CYAN, COL_WHITE);
}

static int32_t hj_wait_action(void) {
    if (kryon_deviceHasTrackball()) {
        int32_t dx = 0, dy = 0;
        kryon_trackballGetDelta(&dx, &dy);
        g_tbAccumX += dx;
        if (g_tbAccumX >= 2) { g_tbAccumX = 0; if (g_ovIdx != 1) { g_ovIdx = 1; g_uiDirty = 1; hj_sfx(600, 20, 30); } }
        else if (g_tbAccumX <= -2) { g_tbAccumX = 0; if (g_ovIdx != 0) { g_ovIdx = 0; g_uiDirty = 1; hj_sfx(600, 20, 30); } }
        if (hj_tb_clicked()) return (g_ovIdx == 1) ? 2 : 1;
    }
    while (kryon_kbHasKey()) {
        int32_t k = kryon_kbGetKey();
        if (k == 'a' || k == 'A') { if (g_ovIdx != 0) { g_ovIdx = 0; g_uiDirty = 1; } }
        else if (k == 'd' || k == 'D') { if (g_ovIdx != 1) { g_ovIdx = 1; g_uiDirty = 1; } }
        else if (k == ' ' || k == '\r' || k == '\n') return (g_ovIdx == 1) ? 2 : 1;
        else if (k == 27 || k == 'q' || k == 'Q' || k == 'm' || k == 'M') return 2;
    }
    int32_t tx = 0, ty = 0;
    int32_t td = kryon_getTouch(&tx, &ty);
    if (td && !g_prevTouch) {
        g_prevTouch = 1;
        int32_t cw = (g_state == STATE_VICTORY) ? 246 : 232;
        int32_t ch = (g_state == STATE_VICTORY) ? 158 : 142;
        int32_t cx = (g_sw - cw) / 2;
        int32_t cy = HUD_H + (g_viewH - ch) / 2;
        int32_t mx = (g_state == STATE_VICTORY) ? (cx + 144) : (cx + 134);
        int32_t my = (g_state == STATE_VICTORY) ? (cy + 112) : (cy + 94);
        int32_t mw = (g_state == STATE_VICTORY) ? 88 : 84;
        if (hj_in_rect(tx, ty, mx, my, mw, 34)) return 2;
        return 1;
    }
    if (!td) g_prevTouch = 0;
    return 0;
}

int main(void) {
    g_sw = kryon_screenWidth();
    g_sh = kryon_screenHeight();
    if (g_sw <= 0) g_sw = 320;
    if (g_sh <= 0) g_sh = 240;
    g_viewH = g_sh - HUD_H;

    g_hasTb = kryon_deviceHasTrackball();
    hj_load_all();

    if (!kryon_begin3D(g_sw, g_viewH)) {
        kryon_fillScreen(COL_BLACK);
        kryon_setTextColor(COL_RED, COL_BLACK);
        kryon_drawString("Kryon3D init failed!", 40, 100, 2);
        kryon_delay(2000);
        return 1;
    }

    kryon_enableZBuffer3D(1);
    kryon_setClipPlanes3D(0.2f, 45.0f);
    hj_apply_gfx_settings();
    hj_build_meshes();

    uint32_t prevMs = kryon_millis();

    while (!kryon_shouldExit() && !g_exitReq) {
        uint32_t nowMs = kryon_millis();
        float dt = (float)(nowMs - prevMs) * 0.001f;
        if (dt > 0.05f) dt = 0.05f;
        if (dt < 0.005f) dt = 0.005f;
        prevMs = nowMs;

        if (g_state == STATE_MENU) {
            hj_run_menu();
            hj_ensure_menu_music(nowMs);
            kryon_delay(16);
        } else if (g_state == STATE_STORE) {
            hj_run_store();
            kryon_delay(16);
        } else if (g_state == STATE_SETTINGS) {
            hj_run_settings();
            kryon_delay(16);
        } else if (g_state == STATE_SOUND_SETTINGS) {
            hj_run_sound_settings();
            kryon_delay(16);
        } else if (g_state == STATE_PLAYING) {
            hj_update_playing(dt, nowMs);
            if (g_state == STATE_PLAYING) {
                hj_render_3d(nowMs);
                g_fpsCount++;
                if (nowMs - g_fpsTimerMs >= 1000) {
                    g_fps = (int32_t)g_fpsCount;
                    g_fpsCount = 0;
                    g_fpsTimerMs = nowMs;
                    g_hudDirty = 1;
                }
                hj_draw_hud();
            }
        } else {
            if (g_state == STATE_VICTORY && g_coinSfxAtMs != 0 && nowMs >= g_coinSfxAtMs) {
                g_coinSfxAtMs = 0;
                hj_play_wav(SND_COIN_WIN);
            }
            if (g_uiDirty) {
                int32_t onlyBtn = (g_prevOvIdx >= 0 && g_prevOvIdx != g_ovIdx);
                g_uiDirty = 0;
                g_prevOvIdx = g_ovIdx;
                if (onlyBtn) {
                    if (g_state == STATE_VICTORY) {
                        int32_t cw = 246, ch = 158, cx = (g_sw - cw) / 2, cy = HUD_H + (g_viewH - ch) / 2;
                        hj_draw_arcade_btn(cx + 14,  cy + 112, 122, 34, "NEXT LVL", g_ovIdx == 0, COL_GREEN, COL_WHITE);
                        hj_draw_arcade_btn(cx + 144, cy + 112, 88,  34, "MENU",     g_ovIdx == 1, COL_CYAN, COL_WHITE);
                    } else {
                        int32_t cw = 232, ch = 142, cx = (g_sw - cw) / 2, cy = HUD_H + (g_viewH - ch) / 2;
                        uint16_t tCol = (g_state == STATE_PAUSED) ? COL_YELLOW : COL_RED;
                        const char *bTxt = (g_state == STATE_PAUSED) ? "RESUME" : "RETRY";
                        hj_draw_arcade_btn(cx + 12,  cy + 94, 114, 34, bTxt,   g_ovIdx == 0, tCol, COL_WHITE);
                        hj_draw_arcade_btn(cx + 134, cy + 94, 84,  34, "MENU", g_ovIdx == 1, COL_CYAN, COL_WHITE);
                    }
                } else {
                    hj_render_3d(nowMs);
                    hj_draw_hud();
                    if (g_state == STATE_PAUSED) {
                        hj_draw_overlay("PAUSED", COL_YELLOW, "Tap RESUME or MENU", "RESUME");
                    } else if (g_state == STATE_GAMEOVER) {
                        hj_draw_overlay("GAME OVER", COL_RED, "Avoid red hazard zones!", "RETRY");
                    } else if (g_state == STATE_VICTORY) {
                        hj_draw_victory_dialog();
                    }
                }
            }

            int32_t act = hj_wait_action();
            if (act == 1) {
                g_prevOvIdx = -1;
                if (g_state == STATE_PAUSED) {
                    g_state = STATE_PLAYING;
                    g_hudDirty = 1;
                } else if (g_state == STATE_GAMEOVER) {
                    g_score = 0;
                    hj_generate_level(g_level);
                    g_state = STATE_PLAYING;
                } else if (g_state == STATE_VICTORY) {
                    g_level++;
                    hj_save_progress();
                    hj_generate_level(g_level);
                    g_state = STATE_PLAYING;
                }
            } else if (act == 2) {
                g_prevOvIdx = -1;
                g_state = STATE_MENU;
                g_uiFullDirty = 1;
            }
            kryon_delay(20);
        }
    }

    hj_stop_menu_music();
    if (g_wedgeMesh  >= 0) kryon_freeMesh3D(g_wedgeMesh);
    if (g_pillarMesh >= 0) kryon_freeMesh3D(g_pillarMesh);
    if (g_ballMesh   >= 0) kryon_freeMesh3D(g_ballMesh);
    if (g_texSafe    >= 0) kryon_freeTexture3D(g_texSafe);
    if (g_texHazard  >= 0) kryon_freeTexture3D(g_texHazard);
    if (g_texFinish  >= 0) kryon_freeTexture3D(g_texFinish);
    if (g_texPillar  >= 0) kryon_freeTexture3D(g_texPillar);
    if (g_texBall    >= 0) kryon_freeTexture3D(g_texBall);
    if (g_texFire    >= 0) kryon_freeTexture3D(g_texFire);
    return 0;
}
