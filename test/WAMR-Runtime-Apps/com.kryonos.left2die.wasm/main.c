#include <stdint.h>
#include <stddef.h>
#include "kryon_wasm.h"
#include "loader_3d.h"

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

/* RGB565 color helpers */
#define RGB565(r, g, b) ((((r) & 0xF8) << 8) | (((g) & 0xFC) << 3) | (((b) & 0xF8) >> 3))
#define COL_BLACK   0x0000
#define COL_WHITE   0xFFFF
#define COL_RED     RGB565(220, 30, 30)
#define COL_DARKRED RGB565(120, 15, 15)
#define COL_GREEN   RGB565(40, 210, 60)
#define COL_YELLOW  RGB565(245, 210, 40)
#define COL_CYAN    RGB565(60, 210, 235)
#define COL_GRAY    RGB565(120, 125, 130)
#define COL_LGRAY   RGB565(175, 180, 185)
#define COL_DGRAY   RGB565(55, 60, 68)
#define COL_DARK    RGB565(18, 20, 24)
#define COL_PANEL   RGB565(34, 38, 46)
#define COL_ORANGE  RGB565(235, 120, 25)
#define COL_BROWN   RGB565(110, 68, 35)

#define HUD_H              22
#define MAX_ACTIVE_ZOMBIES 14
#define WEAPON_COUNT       5

typedef enum {
    STATE_MENU = 0,
    STATE_LEVEL_SELECT,
    STATE_SHOP,
    STATE_PLAYING,
    STATE_PAUSED,
    STATE_GAMEOVER,
    STATE_VICTORY
} GameState;

typedef enum {
    WEAP_PISTOL = 0,
    WEAP_DUAL_PISTOL,
    WEAP_UZI,
    WEAP_SHOTGUN,
    WEAP_M16
} WeaponId;

typedef struct {
    const char *name;
    const char *iconPng;
    int32_t damage;
    int32_t fireDelayMs;
    int32_t ammoPerBuy;
    int32_t spreadCount;
    float   range;
} WeaponDef;

static const WeaponDef kWeapons[WEAPON_COUNT] = {
    { "Pistol",      "assets/icon_pistol.png",  34,  340, 24, 1, 28.0f },
    { "Dual Pistol", "assets/icon_pistol2.png", 40,  200, 36, 2, 28.0f },
    { "UZI",         "assets/icon_uzi.png",     24,  110, 50, 1, 24.0f },
    { "Shotgun",     "assets/icon_shotgun.png", 35,  650, 12, 4, 15.0f },
    { "M16",         "assets/icon_m16.png",     48,  140, 45, 1, 38.0f }
};

typedef struct {
    uint8_t active;
    uint8_t isBig;
    float   x, y, z;
    float   yaw;
    int32_t hp;
    int32_t maxHp;
    float   speed;
    uint32_t lastAttackMs;
} Zombie;

/* Global state */
static int32_t g_sw = 320, g_sh = 240;
static int32_t g_viewH = 218;
static GameState g_state = STATE_MENU;
static int32_t g_menuIdx = 0;
static int32_t g_levelNum = 1;
static int32_t g_shopIdx = 0;
static int32_t g_pauseIdx = 0;
static int32_t g_exitRequested = 0;
static int32_t g_uiDirty = 1;
static int32_t g_hudDirty = 1;
static int32_t g_3dReady = 0;

static L2dSettings g_cfg;
static L2dLevel    g_lvl;

/* 3D handles */
static int32_t g_worldMesh = -1;
static int32_t g_worldTex  = -1;
static int32_t g_skyTex    = -1;
static int32_t g_zombMesh  = -1;
static int32_t g_zombTex   = -1;
static int32_t g_bigMesh   = -1;
static int32_t g_bigTex    = -1;
static int32_t g_weapTex[WEAPON_COUNT] = { -1, -1, -1, -1, -1 };
static int32_t g_fireTex   = -1;
static int32_t g_sightTex  = -1;

/* Player */
static float   g_px = 0.0f, g_py = 1.6f, g_pz = 0.0f;
static float   g_yaw = 0.0f, g_pitch = 0.0f;
static int32_t g_hp = 100;
static int32_t g_maxHp = 100;
static int32_t g_money = 120;
static int32_t g_medkits = 1;
static uint8_t g_owned[WEAPON_COUNT] = { 1, 0, 0, 0, 0 };
static int32_t g_ammo[WEAPON_COUNT]  = { 60, 0, 0, 0, 0 };
static int32_t g_curWeap = WEAP_PISTOL;

/* HUD cache */
static int32_t g_lastHudHp = -1, g_lastHudMoney = -1, g_lastHudAmmo = -1, g_lastHudRem = -1, g_lastHudFps = -1;
static uint32_t g_fpsCount = 0, g_fpsTimerMs = 0;
static int32_t g_fps = 0;

/* Wave & combat */
static Zombie   g_zombies[MAX_ACTIVE_ZOMBIES];
static int32_t  g_spawnedTotal = 0;
static int32_t  g_killedTotal  = 0;
static uint32_t g_lastSpawnMs  = 0;
static uint32_t g_lastFireMs   = 0;
static uint32_t g_muzzleUntilMs = 0;
static uint32_t g_hurtUntilMs   = 0;
static uint32_t g_rngState      = 0x12345678u;

/* Touch state */
static int32_t g_prevTouchDown = 0;
static int32_t g_prevTx = 0, g_prevTy = 0;

/* Freestanding helpers */
static uint32_t l2d_rand(void) {
    g_rngState = g_rngState * 1664525u + 1013904223u;
    return g_rngState;
}

static float l2d_clampf(float v, float lo, float hi) {
    if (v < lo) return lo;
    if (v > hi) return hi;
    return v;
}

static void l2d_itoa(int32_t val, char *buf) {
    char tmp[16];
    int32_t i = 0, neg = 0, pos = 0;
    if (val < 0) { neg = 1; val = -val; }
    if (val == 0) {
        tmp[i++] = '0';
    } else {
        while (val > 0 && i < 15) {
            tmp[i++] = (char)('0' + (val % 10));
            val /= 10;
        }
    }
    if (neg) buf[pos++] = '-';
    while (i > 0) buf[pos++] = tmp[--i];
    buf[pos] = '\0';
}

static void l2d_draw_label_int(const char *prefix, int32_t val, int32_t x, int32_t y, int32_t font) {
    char buf[48];
    int32_t i = 0;
    while (prefix[i] && i < 30) { buf[i] = prefix[i]; i++; }
    l2d_itoa(val, buf + i);
    kryon_drawString(buf, x, y, font);
}

static int32_t l2d_in_rect(int32_t px, int32_t py, int32_t x, int32_t y, int32_t w, int32_t h) {
    return (px >= x && px < x + w && py >= y && py < y + h);
}

static void l2d_set_state(GameState st) {
    g_state = st;
    g_uiDirty = 1;
    g_hudDirty = 1;
}

static void l2d_free_level_assets(void) {
    if (g_worldMesh >= 0) { kryon_freeMesh3D(g_worldMesh); g_worldMesh = -1; }
    if (g_worldTex  >= 0) { kryon_freeTexture3D(g_worldTex); g_worldTex = -1; }
    if (g_skyTex    >= 0) { kryon_freeTexture3D(g_skyTex);   g_skyTex = -1; }
}

static void l2d_ensure_3d_init(void) {
    if (!g_3dReady) {
        g_viewH = g_sh - HUD_H;
        if (g_viewH < 120) g_viewH = g_sh;
        if (kryon_begin3D(g_sw, g_viewH)) {
            g_3dReady = 1;
        }
    }
    if (g_3dReady) {
        kryon_enableZBuffer3D(1);
        kryon_setClipPlanes3D(0.15f, 65.0f);
        kryon_setShadingMode3D(1);
        kryon_setLight3D(0.4f, 0.8f, 0.3f, 0.45f, 0.75f);
        kryon_setFog3D(1, RGB565(18, 22, 28), 16.0f, 62.0f);
    }
}

static void l2d_ensure_zombie_assets(void) {
    if (g_zombMesh < 0) {
        g_zombMesh = l2d_load_3d_mesh("assets/zombie.3d", 0.0055f, 0);
        g_zombTex  = kryon_loadTexture3D("assets/zombie.png");
    }
    if (g_bigMesh < 0) {
        g_bigMesh = l2d_load_3d_mesh("assets/big_zombie.3d", 0.0065f, 0);
        g_bigTex  = kryon_loadTexture3D("assets/big_zombie.png");
    }
    if (g_weapTex[WEAP_PISTOL] < 0) {
        g_weapTex[WEAP_PISTOL]      = kryon_loadTexture3D("assets/pistol.png");
        g_weapTex[WEAP_DUAL_PISTOL] = g_weapTex[WEAP_PISTOL];
        g_weapTex[WEAP_UZI]         = kryon_loadTexture3D("assets/uzi.png");
        g_weapTex[WEAP_SHOTGUN]     = kryon_loadTexture3D("assets/shotgun.png");
        g_weapTex[WEAP_M16]         = kryon_loadTexture3D("assets/m16.png");
        g_fireTex                   = kryon_loadTexture3D("assets/fire.png");
        g_sightTex                  = kryon_loadTexture3D("assets/sight.png");
    }
}

static int32_t l2d_start_level(int32_t levelNum) {
    kryon_fillScreen(COL_DARK);
    kryon_setTextColor(COL_YELLOW, COL_DARK);
    kryon_drawString("Loading Level...", (g_sw / 2) - 56, (g_sh / 2) - 8, 2);

    l2d_free_level_assets();
    if (!l2d_load_level(levelNum, &g_lvl)) {
        l2d_set_state(STATE_MENU);
        return 0;
    }

    l2d_ensure_3d_init();

    float wScale = g_lvl.worldScale * 0.001f;
    if (wScale <= 0.0f) wScale = 0.025f;

    g_worldMesh = l2d_load_3d_mesh(g_lvl.worldModel, wScale, 0);
    g_worldTex  = kryon_loadTexture3D(g_lvl.worldTex);
    g_skyTex    = kryon_loadTexture3D(g_lvl.skyTex);
    l2d_ensure_zombie_assets();

    g_px = g_lvl.start.x;
    g_py = g_lvl.start.y + 1.6f;
    g_pz = g_lvl.start.z;

    float tx = g_lvl.finish.x - g_px;
    float tz = g_lvl.finish.z - g_pz;
    g_yaw = kryon_mathAtan2(tx, tz);
    g_pitch = 0.0f;

    g_hp = g_maxHp;
    g_spawnedTotal = 0;
    g_killedTotal  = 0;
    g_lastSpawnMs  = kryon_millis();
    g_hurtUntilMs  = 0;
    g_muzzleUntilMs = 0;
    g_fpsCount = 0;
    g_fpsTimerMs = g_lastSpawnMs;
    g_lastHudHp = -1;

    for (int32_t i = 0; i < MAX_ACTIVE_ZOMBIES; i++) {
        g_zombies[i].active = 0;
    }

    for (int32_t i = 0; i < 3 && i < g_lvl.enemyCount && g_lvl.spawnCount > 0; i++) {
        int32_t sp = i % g_lvl.spawnCount;
        g_zombies[i].active = 1;
        g_zombies[i].isBig  = (i == 2 && levelNum >= 2) ? 1 : 0;
        g_zombies[i].x      = g_lvl.spawns[sp].x;
        g_zombies[i].y      = g_lvl.spawns[sp].y;
        g_zombies[i].z      = g_lvl.spawns[sp].z;
        g_zombies[i].maxHp  = g_zombies[i].isBig ? g_cfg.lifeBigZombie : g_cfg.lifeZombie;
        g_zombies[i].hp     = g_zombies[i].maxHp;
        g_zombies[i].speed  = g_zombies[i].isBig ? 1.3f : (1.8f + 0.18f * (float)levelNum);
        g_zombies[i].lastAttackMs = 0;
        g_spawnedTotal++;
    }

    kryon_fillScreen(COL_BLACK);
    l2d_set_state(STATE_PLAYING);
    return 1;
}

static int32_t l2d_weapon_price(int32_t idx) {
    switch (idx) {
        case WEAP_PISTOL:      return g_cfg.pricePistol;
        case WEAP_DUAL_PISTOL: return g_cfg.priceDualPistol;
        case WEAP_UZI:         return g_cfg.priceUzi;
        case WEAP_SHOTGUN:     return g_cfg.priceShotgun;
        case WEAP_M16:         return g_cfg.priceM16;
        default:               return 50;
    }
}

static void l2d_fire_weapon(uint32_t nowMs) {
    const WeaponDef *w = &kWeapons[g_curWeap];
    if (nowMs - g_lastFireMs < (uint32_t)w->fireDelayMs) return;
    if (g_ammo[g_curWeap] <= 0) {
        kryon_speakerPlayTone(220, 40, 35);
        g_lastFireMs = nowMs;
        return;
    }

    g_ammo[g_curWeap]--;
    g_hudDirty = 1;
    g_lastFireMs = nowMs;
    g_muzzleUntilMs = nowMs + 70;
    kryon_speakerPlayTone(g_curWeap == WEAP_SHOTGUN ? 140 : 480, 40, 45);

    float cosP = kryon_mathCos(g_pitch);
    float sinP = kryon_mathSin(g_pitch);
    float sinY = kryon_mathSin(g_yaw);
    float cosY = kryon_mathCos(g_yaw);

    float dx = sinY * cosP;
    float dy = sinP;
    float dz = cosY * cosP;

    for (int32_t p = 0; p < w->spreadCount; p++) {
        float sdx = dx, sdy = dy, sdz = dz;
        if (w->spreadCount > 1) {
            float jx = ((int32_t)(l2d_rand() % 100) - 50) * 0.0018f;
            float jy = ((int32_t)(l2d_rand() % 100) - 50) * 0.0015f;
            sdx += jx;
            sdy += jy;
        }

        int32_t bestIdx = -1;
        float   bestDist = w->range;

        for (int32_t i = 0; i < MAX_ACTIVE_ZOMBIES; i++) {
            Zombie *z = &g_zombies[i];
            if (!z->active) continue;
            float halfW = z->isBig ? 0.65f : 0.48f;
            float height = z->isBig ? 2.3f : 1.9f;
            float dist = kryon_raycastAABB3D(
                g_px, g_py, g_pz,
                sdx, sdy, sdz,
                z->x - halfW, z->y,          z->z - halfW,
                z->x + halfW, z->y + height, z->z + halfW
            );
            if (dist > 0.0f && dist < bestDist) {
                bestDist = dist;
                bestIdx = i;
            }
        }

        if (bestIdx >= 0) {
            Zombie *hit = &g_zombies[bestIdx];
            hit->hp -= w->damage;
            if (hit->hp <= 0) {
                hit->active = 0;
                g_killedTotal++;
                g_money += hit->isBig ? 45 : 15;
                g_hudDirty = 1;
                kryon_speakerPlayTone(780, 45, 45);
            }
        }
    }
}

static void l2d_use_medkit(void) {
    if (g_medkits > 0 && g_hp < g_maxHp) {
        g_medkits--;
        g_hp += 50;
        if (g_hp > g_maxHp) g_hp = g_maxHp;
        g_hudDirty = 1;
        kryon_speakerPlayTone(880, 60, 50);
    }
}

static void l2d_cycle_weapon(int32_t target) {
    if (target >= 0 && target < WEAPON_COUNT) {
        if (g_owned[target]) { g_curWeap = target; g_hudDirty = 1; }
        return;
    }
    for (int32_t step = 1; step <= WEAPON_COUNT; step++) {
        int32_t cand = (g_curWeap + step) % WEAPON_COUNT;
        if (g_owned[cand]) {
            g_curWeap = cand;
            g_hudDirty = 1;
            return;
        }
    }
}

static void l2d_update_gameplay(float dt, uint32_t nowMs) {
    float moveSpeed = 5.5f * dt;
    float turnSpeed = 2.4f * dt;

    float sinY = kryon_mathSin(g_yaw);
    float cosY = kryon_mathCos(g_yaw);

    if (kryon_deviceHasTrackball()) {
        int32_t tdx = 0, tdy = 0;
        kryon_trackballGetDelta(&tdx, &tdy);
        if (tdx != 0 || tdy != 0) {
            g_yaw   += (float)tdx * 0.045f;
            g_pitch -= (float)tdy * 0.030f;
            g_pitch = l2d_clampf(g_pitch, -0.65f, 0.65f);
        }
        if (kryon_trackballIsClicked()) {
            l2d_fire_weapon(nowMs);
        }
    }

    while (kryon_kbHasKey()) {
        int32_t key = kryon_kbGetKey();
        if (key == 'w' || key == 'W') {
            g_px += sinY * moveSpeed * 2.5f;
            g_pz += cosY * moveSpeed * 2.5f;
        } else if (key == 's' || key == 'S') {
            g_px -= sinY * moveSpeed * 2.5f;
            g_pz -= cosY * moveSpeed * 2.5f;
        } else if (key == 'a' || key == 'A') {
            g_px -= cosY * moveSpeed * 2.2f;
            g_pz += sinY * moveSpeed * 2.2f;
        } else if (key == 'd' || key == 'D') {
            g_px += cosY * moveSpeed * 2.2f;
            g_pz -= sinY * moveSpeed * 2.2f;
        } else if (key == 'q' || key == 'Q' || key == 'j' || key == 'J') {
            g_yaw -= turnSpeed * 2.2f;
        } else if (key == 'e' || key == 'E' || key == 'l' || key == 'L') {
            g_yaw += turnSpeed * 2.2f;
        } else if (key == ' ' || key == '\r' || key == '\n' || key == 'f' || key == 'F') {
            l2d_fire_weapon(nowMs);
        } else if (key == 'h' || key == 'H') {
            l2d_use_medkit();
        } else if (key == '\t' || key == 'r' || key == 'R') {
            l2d_cycle_weapon(-1);
        } else if (key >= '1' && key <= '5') {
            l2d_cycle_weapon(key - '1');
        } else if (key == 'p' || key == 'P' || key == 27 || key == 8) {
            g_pauseIdx = 0;
            l2d_set_state(STATE_PAUSED);
            return;
        }
    }

    int32_t tx = 0, ty = 0;
    int32_t tDown = kryon_getTouch(&tx, &ty);
    if (tDown) {
        if (!g_prevTouchDown) {
            if (l2d_in_rect(tx, ty, g_sw - 58, 0, 58, HUD_H + 6)) {
                g_pauseIdx = 0;
                l2d_set_state(STATE_PAUSED);
                g_prevTouchDown = 1;
                g_prevTx = tx; g_prevTy = ty;
                return;
            } else if (l2d_in_rect(tx, ty, g_sw - 72, g_sh - 60, 72, 60)) {
                l2d_fire_weapon(nowMs);
            } else if (l2d_in_rect(tx, ty, 0, g_sh - 44, 96, 44)) {
                l2d_cycle_weapon(-1);
            }
        } else {
            int32_t dtx = tx - g_prevTx;
            int32_t dty = ty - g_prevTy;
            if (tx < g_sw / 2) {
                g_px += sinY * (float)(-dty) * 0.04f;
                g_pz += cosY * (float)(-dty) * 0.04f;
                g_yaw += (float)dtx * 0.012f;
            } else {
                g_yaw   += (float)dtx * 0.014f;
                g_pitch -= (float)dty * 0.010f;
                g_pitch = l2d_clampf(g_pitch, -0.65f, 0.65f);
            }
        }
        g_prevTx = tx;
        g_prevTy = ty;
        g_prevTouchDown = 1;
    } else {
        g_prevTouchDown = 0;
    }

    if (g_spawnedTotal < g_lvl.enemyCount && g_lvl.spawnCount > 0 &&
        (nowMs - g_lastSpawnMs >= (uint32_t)g_lvl.frequencyMs)) {
        for (int32_t i = 0; i < MAX_ACTIVE_ZOMBIES; i++) {
            if (!g_zombies[i].active) {
                int32_t sp = (int32_t)(l2d_rand() % (uint32_t)g_lvl.spawnCount);
                uint8_t isBig = ((g_spawnedTotal % 5) == 4) ? 1 : 0;
                g_zombies[i].active = 1;
                g_zombies[i].isBig  = isBig;
                g_zombies[i].x      = g_lvl.spawns[sp].x;
                g_zombies[i].y      = g_lvl.spawns[sp].y;
                g_zombies[i].z      = g_lvl.spawns[sp].z;
                g_zombies[i].maxHp  = isBig ? g_cfg.lifeBigZombie : g_cfg.lifeZombie;
                g_zombies[i].hp     = g_zombies[i].maxHp;
                g_zombies[i].speed  = isBig ? 1.35f : (1.85f + 0.18f * (float)g_levelNum);
                g_zombies[i].lastAttackMs = 0;
                g_spawnedTotal++;
                g_lastSpawnMs = nowMs;
                break;
            }
        }
    }

    for (int32_t i = 0; i < MAX_ACTIVE_ZOMBIES; i++) {
        Zombie *z = &g_zombies[i];
        if (!z->active) continue;

        float vx = g_px - z->x;
        float vz = g_pz - z->z;
        float dist = kryon_mathSqrt(vx * vx + vz * vz);
        z->yaw = kryon_mathAtan2(vx, vz);

        if (dist > 1.25f) {
            float inv = (z->speed * dt) / dist;
            z->x += vx * inv;
            z->z += vz * inv;
        } else if (nowMs - z->lastAttackMs >= 950) {
            z->lastAttackMs = nowMs;
            g_hp -= z->isBig ? 18 : 9;
            g_hurtUntilMs = nowMs + 220;
            g_hudDirty = 1;
            kryon_speakerPlayTone(110, 55, 55);
            if (g_hp <= 0) {
                g_hp = 0;
                l2d_set_state(STATE_GAMEOVER);
                return;
            }
        }
    }

    float fx = g_lvl.finish.x - g_px;
    float fz = g_lvl.finish.z - g_pz;
    if (g_killedTotal >= g_lvl.enemyCount || (fx * fx + fz * fz) < 12.25f) {
        g_money += 100 * g_levelNum;
        l2d_set_state(STATE_VICTORY);
    }
}

static void l2d_draw_cam_sprite(int32_t texId, float offR, float offU, float halfW, float halfH,
                                float fx, float fy, float fz,
                                float rx, float ry, float rz,
                                float ux, float uy, float uz) {
    if (texId < 0) return;
    const float dist = 0.28f;
    float cx = g_px + fx * dist + rx * offR + ux * offU;
    float cy = g_py + fy * dist + ry * offR + uy * offU;
    float cz = g_pz + fz * dist + rz * offR + uz * offU;

    float tlx = cx - rx * halfW + ux * halfH, tly = cy - ry * halfW + uy * halfH, tlz = cz - rz * halfW + uz * halfH;
    float trx = cx + rx * halfW + ux * halfH, try_ = cy + ry * halfW + uy * halfH, trz = cz + rz * halfW + uz * halfH;
    float brx = cx + rx * halfW - ux * halfH, bry = cy + ry * halfW - uy * halfH, brz = cz + rz * halfW - uz * halfH;
    float blx = cx - rx * halfW - ux * halfH, bly = cy - ry * halfW - uy * halfH, blz = cz - rz * halfW - uz * halfH;

    kryon_bindTexture3D(texId, 0xFFFF);
    kryon_fillTexturedTriangle3D(tlx, tly, tlz, 0.0f, 0.0f,
                                trx, try_, trz, 1.0f, 0.0f,
                                brx, bry, brz, 1.0f, 1.0f);
    kryon_fillTexturedTriangle3D(tlx, tly, tlz, 0.0f, 0.0f,
                                brx, bry, brz, 1.0f, 1.0f,
                                blx, bly, blz, 0.0f, 1.0f);
}

static void l2d_draw_hud_bar(void) {
    int32_t rem = g_lvl.enemyCount - g_killedTotal;
    if (rem < 0) rem = 0;
    if (!g_hudDirty && g_hp == g_lastHudHp && g_money == g_lastHudMoney &&
        g_ammo[g_curWeap] == g_lastHudAmmo && rem == g_lastHudRem && g_fps == g_lastHudFps) {
        return;
    }

    g_hudDirty = 0;
    g_lastHudHp = g_hp;
    g_lastHudMoney = g_money;
    g_lastHudAmmo = g_ammo[g_curWeap];
    g_lastHudRem = rem;
    g_lastHudFps = g_fps;

    kryon_fillRect(0, 0, g_sw, HUD_H, COL_DARK);
    kryon_drawFastHLine(0, HUD_H - 1, g_sw, COL_DGRAY);

    kryon_setTextColor(g_hp > 30 ? COL_GREEN : COL_RED, COL_DARK);
    l2d_draw_label_int("HP:", g_hp, 4, 4, 1);

    kryon_setTextColor(COL_YELLOW, COL_DARK);
    l2d_draw_label_int("$", g_money, 56, 4, 1);

    kryon_setTextColor(COL_CYAN, COL_DARK);
    l2d_draw_label_int("A:", g_ammo[g_curWeap], 108, 4, 1);

    kryon_setTextColor(COL_ORANGE, COL_DARK);
    l2d_draw_label_int("Z:", rem, 158, 4, 1);

    kryon_setTextColor(COL_LGRAY, COL_DARK);
    l2d_draw_label_int("FPS:", g_fps, 206, 4, 1);

    kryon_fillRoundRect(g_sw - 52, 2, 48, 17, 4, COL_PANEL);
    kryon_setTextColor(COL_YELLOW, COL_PANEL);
    kryon_drawString("PAUSE", g_sw - 46, 4, 1);
}

static void l2d_render_gameplay(uint32_t nowMs) {
    if (!g_3dReady) return;

    if (g_skyTex >= 0) {
        kryon_clear3D(COL_BLACK);
        kryon_drawSkybox3D(g_skyTex);
    } else {
        kryon_clear3D(RGB565(16, 20, 30));
        kryon_drawSkyGradient3D(RGB565(12, 18, 36), RGB565(45, 55, 72), RGB565(25, 22, 20));
    }

    float cosP = kryon_mathCos(g_pitch);
    float sinP = kryon_mathSin(g_pitch);
    float sinY = kryon_mathSin(g_yaw);
    float cosY = kryon_mathCos(g_yaw);

    kryon_setCamera3D(
        g_px, g_py, g_pz,
        g_px + sinY * cosP, g_py + sinP, g_pz + cosY * cosP,
        65.0f
    );

    if (g_worldMesh >= 0) {
        kryon_drawModel3D(g_worldMesh, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f, g_worldTex, 0, 0, 0.0f);
    }

    for (int32_t i = 0; i < MAX_ACTIVE_ZOMBIES; i++) {
        Zombie *z = &g_zombies[i];
        if (!z->active) continue;
        float dx = z->x - g_px;
        float dz = z->z - g_pz;
        if (dx * dx + dz * dz > 2025.0f) continue; /* > 45 units */
        int32_t mesh = z->isBig ? g_bigMesh : g_zombMesh;
        int32_t tex  = z->isBig ? g_bigTex  : g_zombTex;
        if (mesh >= 0) {
            kryon_drawModel3D(mesh, z->x, z->y, z->z, 0.0f, z->yaw, 0.0f, 1.0f, tex, 0, 0, 0.0f);
        }
    }

    /* Draw inbuilt sight, muzzle flash, and weapon PNG sprites inside 3D buffer */
    kryon_enableZBuffer3D(0);
    kryon_setLight3D(0.0f, 1.0f, 0.0f, 1.0f, 0.0f);
    float fx = sinY * cosP, fy = sinP, fz = cosY * cosP;
    float rx = cosY, ry = 0.0f, rz = -sinY;
    float ux = -sinY * sinP, uy = cosP, uz = -cosY * sinP;

    l2d_draw_cam_sprite(g_sightTex, 0.0f, 0.0f, 0.018f, 0.018f, fx, fy, fz, rx, ry, rz, ux, uy, uz);

    float kick = (nowMs < g_muzzleUntilMs) ? -0.015f : 0.0f;
    if (nowMs < g_muzzleUntilMs) {
        l2d_draw_cam_sprite(g_fireTex, 0.075f, -0.025f, 0.032f, 0.032f, fx, fy, fz, rx, ry, rz, ux, uy, uz);
    }
    if (g_curWeap == WEAP_DUAL_PISTOL) {
        l2d_draw_cam_sprite(g_weapTex[WEAP_PISTOL], -0.085f, -0.072f + kick, 0.045f, 0.062f, fx, fy, fz, rx, ry, rz, ux, uy, uz);
    }
    float hw = (g_curWeap <= WEAP_DUAL_PISTOL) ? 0.045f : 0.075f;
    float hh = (g_curWeap <= WEAP_DUAL_PISTOL) ? 0.062f : 0.068f;
    l2d_draw_cam_sprite(g_weapTex[g_curWeap], 0.078f, -0.070f + kick, hw, hh, fx, fy, fz, rx, ry, rz, ux, uy, uz);
    kryon_bindTexture3D(-1, -1);
    kryon_enableZBuffer3D(1);
    kryon_setLight3D(0.4f, 0.8f, 0.3f, 0.45f, 0.75f);

    kryon_end3D(0, HUD_H);

    if (nowMs < g_hurtUntilMs) {
        kryon_drawRect(0, HUD_H, g_sw, g_viewH, COL_RED);
        kryon_drawRect(1, HUD_H + 1, g_sw - 2, g_viewH - 2, COL_RED);
    }

    kryon_fillRoundRect(4, g_sh - 20, 82, 16, 4, COL_PANEL);
    kryon_setTextColor(COL_CYAN, COL_PANEL);
    kryon_drawString(kWeapons[g_curWeap].name, 9, g_sh - 18, 1);

    g_fpsCount++;
    if (nowMs - g_fpsTimerMs >= 1000) {
        g_fps = (int32_t)g_fpsCount;
        g_fpsCount = 0;
        g_fpsTimerMs = nowMs;
    }

    l2d_draw_hud_bar();
}

static void l2d_draw_button(int32_t x, int32_t y, int32_t w, int32_t h, const char *txt, int32_t selected) {
    uint16_t bg = selected ? COL_DARKRED : COL_PANEL;
    uint16_t bd = selected ? COL_ORANGE  : COL_GRAY;
    kryon_fillRoundRect(x, y, w, h, 6, bg);
    kryon_drawRoundRect(x, y, w, h, 6, bd);
    kryon_setTextColor(selected ? COL_YELLOW : COL_WHITE, bg);
    kryon_drawString(txt, x + 12, y + (h / 2) - 5, 1);
}

static int32_t l2d_poll_nav_key(void) {
    if (kryon_kbHasKey()) return kryon_kbGetKey();
    return 0;
}

static void l2d_run_menu(void) {
    static const char *kItems[4] = { "Play Campaign", "Select Level", "Weapon Shop", "Exit" };
    int32_t bw = 180, bh = 28, bx = (g_sw - bw) / 2;

    if (g_uiDirty) {
        g_uiDirty = 0;
        kryon_fillScreen(COL_BLACK);
        kryon_drawPNG("assets/background.png", (g_sw - 240) / 2, 0, 0);
        kryon_setTextColor(COL_RED, COL_BLACK);
        kryon_drawString("LEFT 2 DIE 3D", (g_sw / 2) - 70, 16, 2);

        for (int32_t i = 0; i < 4; i++) {
            l2d_draw_button(bx, 56 + i * 36, bw, bh, kItems[i], g_menuIdx == i);
        }

        kryon_setTextColor(COL_LGRAY, COL_BLACK);
        l2d_draw_label_int("Level: ", g_levelNum, 10, g_sh - 18, 1);
        l2d_draw_label_int("Cash: $", g_money, g_sw - 95, g_sh - 18, 1);
    }

    int32_t key = l2d_poll_nav_key();
    if (key == 'w' || key == 'W') { if (g_menuIdx > 0) { g_menuIdx--; g_uiDirty = 1; } }
    else if (key == 's' || key == 'S') { if (g_menuIdx < 3) { g_menuIdx++; g_uiDirty = 1; } }
    else if (key == ' ' || key == '\r' || key == '\n') {
        if (g_menuIdx == 0) l2d_start_level(g_levelNum);
        else if (g_menuIdx == 1) l2d_set_state(STATE_LEVEL_SELECT);
        else if (g_menuIdx == 2) l2d_set_state(STATE_SHOP);
        else g_exitRequested = 1;
    }

    int32_t tx = 0, ty = 0;
    int32_t tDown = kryon_getTouch(&tx, &ty);
    if (tDown && !g_prevTouchDown) {
        for (int32_t i = 0; i < 4; i++) {
            if (l2d_in_rect(tx, ty, bx, 56 + i * 36, bw, bh)) {
                g_menuIdx = i;
                if (i == 0) l2d_start_level(g_levelNum);
                else if (i == 1) l2d_set_state(STATE_LEVEL_SELECT);
                else if (i == 2) l2d_set_state(STATE_SHOP);
                else g_exitRequested = 1;
            }
        }
    }
    g_prevTouchDown = tDown;
}

static void l2d_run_level_select(void) {
    static const char *kLvls[4] = {
        "Level 1: Metro Outbreak",
        "Level 2: City Streets",
        "Level 3: Metro Depths",
        "Level 4: Final Escape"
    };
    int32_t bw = 240, bh = 30, bx = (g_sw - bw) / 2;

    if (g_uiDirty) {
        g_uiDirty = 0;
        kryon_fillScreen(COL_DARK);
        kryon_setTextColor(COL_YELLOW, COL_DARK);
        kryon_drawString("SELECT LEVEL", (g_sw / 2) - 60, 16, 2);
        for (int32_t i = 0; i < 4; i++) {
            l2d_draw_button(bx, 52 + i * 38, bw, bh, kLvls[i], g_levelNum == (i + 1));
        }
        kryon_setTextColor(COL_GRAY, COL_DARK);
        kryon_drawString("W/S: Pick  Enter: Start  B: Back", 28, g_sh - 20, 1);
    }

    int32_t key = l2d_poll_nav_key();
    if (key == 'w' || key == 'W') { if (g_levelNum > 1) { g_levelNum--; g_uiDirty = 1; } }
    else if (key == 's' || key == 'S') { if (g_levelNum < 4) { g_levelNum++; g_uiDirty = 1; } }
    else if (key == ' ' || key == '\r' || key == '\n') { l2d_start_level(g_levelNum); }
    else if (key == 'b' || key == 'B' || key == 27 || key == 8) { l2d_set_state(STATE_MENU); }

    int32_t tx = 0, ty = 0;
    int32_t tDown = kryon_getTouch(&tx, &ty);
    if (tDown && !g_prevTouchDown) {
        for (int32_t i = 0; i < 4; i++) {
            if (l2d_in_rect(tx, ty, bx, 52 + i * 38, bw, bh)) {
                g_levelNum = i + 1;
                l2d_start_level(g_levelNum);
            }
        }
    }
    g_prevTouchDown = tDown;
}

static void l2d_buy_shop_item(int32_t idx) {
    if (idx < WEAPON_COUNT) {
        int32_t price = l2d_weapon_price(idx);
        if (!g_owned[idx]) {
            if (g_money >= price) {
                g_money -= price;
                g_owned[idx] = 1;
                g_ammo[idx] += kWeapons[idx].ammoPerBuy;
                g_curWeap = idx;
                kryon_speakerPlayTone(880, 60, 50);
                g_uiDirty = 1;
            }
        } else {
            int32_t ammoCost = price / 2;
            if (ammoCost < 10) ammoCost = 10;
            if (g_money >= ammoCost) {
                g_money -= ammoCost;
                g_ammo[idx] += kWeapons[idx].ammoPerBuy;
                kryon_speakerPlayTone(880, 60, 50);
                g_uiDirty = 1;
            }
        }
    } else if (idx == WEAPON_COUNT) {
        if (g_money >= g_cfg.priceMedkit) {
            g_money -= g_cfg.priceMedkit;
            g_medkits++;
            kryon_speakerPlayTone(880, 60, 50);
            g_uiDirty = 1;
        }
    } else {
        l2d_set_state(STATE_MENU);
    }
}

static void l2d_run_shop(void) {
    if (g_uiDirty) {
        g_uiDirty = 0;
        kryon_fillScreen(COL_DARK);
        kryon_setTextColor(COL_YELLOW, COL_DARK);
        kryon_drawString("WEAPON SHOP", 14, 10, 2);
        kryon_setTextColor(COL_GREEN, COL_DARK);
        l2d_draw_label_int("$", g_money, g_sw - 75, 12, 2);

        for (int32_t i = 0; i < WEAPON_COUNT; i++) {
            int32_t y = 38 + i * 26;
            int32_t sel = (g_shopIdx == i);
            uint16_t bg = sel ? COL_DARKRED : COL_PANEL;
            kryon_fillRoundRect(12, y, g_sw - 24, 22, 4, bg);
            kryon_drawPNG(kWeapons[i].iconPng, 16, y + 2, 1);
            kryon_setTextColor(sel ? COL_YELLOW : COL_WHITE, bg);
            kryon_drawString(kWeapons[i].name, 42, y + 4, 1);
            if (g_owned[i]) l2d_draw_label_int("Ammo:", g_ammo[i], g_sw - 100, y + 4, 1);
            else l2d_draw_label_int("$", l2d_weapon_price(i), g_sw - 72, y + 4, 1);
        }

        int32_t medY = 38 + WEAPON_COUNT * 26;
        uint16_t mbg = g_shopIdx == WEAPON_COUNT ? COL_DARKRED : COL_PANEL;
        kryon_fillRoundRect(12, medY, g_sw - 24, 22, 4, mbg);
        kryon_drawPNG("assets/icon_medicine_chest.png", 16, medY + 2, 1);
        kryon_setTextColor(COL_WHITE, mbg);
        l2d_draw_label_int("Medkit x", g_medkits, 42, medY + 4, 1);
        l2d_draw_label_int("$", g_cfg.priceMedkit, g_sw - 72, medY + 4, 1);

        l2d_draw_button(12, medY + 28, g_sw - 24, 24, "Back to Menu", g_shopIdx == WEAPON_COUNT + 1);
    }

    int32_t key = l2d_poll_nav_key();
    if (key == 'w' || key == 'W') { if (g_shopIdx > 0) { g_shopIdx--; g_uiDirty = 1; } }
    else if (key == 's' || key == 'S') { if (g_shopIdx < WEAPON_COUNT + 1) { g_shopIdx++; g_uiDirty = 1; } }
    else if (key == ' ' || key == '\r' || key == '\n') { l2d_buy_shop_item(g_shopIdx); }
    else if (key == 'b' || key == 'B' || key == 27 || key == 8) { l2d_set_state(STATE_MENU); }

    int32_t tx = 0, ty = 0;
    int32_t tDown = kryon_getTouch(&tx, &ty);
    if (tDown && !g_prevTouchDown) {
        for (int32_t i = 0; i <= WEAPON_COUNT + 1; i++) {
            int32_t y = 38 + i * 26;
            if (l2d_in_rect(tx, ty, 12, y, g_sw - 24, 24)) {
                g_shopIdx = i;
                g_uiDirty = 1;
                l2d_buy_shop_item(i);
            }
        }
    }
    g_prevTouchDown = tDown;
}

static void l2d_run_paused(void) {
    static const char *kOpts[3] = { "Resume", "Weapon Shop", "Main Menu" };
    int32_t bw = 180, bh = 30, bx = (g_sw - bw) / 2;

    if (g_uiDirty) {
        g_uiDirty = 0;
        kryon_fillScreen(COL_DARK);
        kryon_setTextColor(COL_YELLOW, COL_DARK);
        kryon_drawString("PAUSED", (g_sw / 2) - 36, 26, 2);
        for (int32_t i = 0; i < 3; i++) {
            l2d_draw_button(bx, 72 + i * 38, bw, bh, kOpts[i], g_pauseIdx == i);
        }
    }

    int32_t key = l2d_poll_nav_key();
    if (key == 'w' || key == 'W') { if (g_pauseIdx > 0) { g_pauseIdx--; g_uiDirty = 1; } }
    else if (key == 's' || key == 'S') { if (g_pauseIdx < 2) { g_pauseIdx++; g_uiDirty = 1; } }
    else if (key == 'p' || key == 'P' || key == 27) { l2d_set_state(STATE_PLAYING); }
    else if (key == ' ' || key == '\r' || key == '\n') {
        if (g_pauseIdx == 0) l2d_set_state(STATE_PLAYING);
        else if (g_pauseIdx == 1) l2d_set_state(STATE_SHOP);
        else { l2d_free_level_assets(); l2d_set_state(STATE_MENU); }
    }

    int32_t tx = 0, ty = 0;
    int32_t tDown = kryon_getTouch(&tx, &ty);
    if (tDown && !g_prevTouchDown) {
        for (int32_t i = 0; i < 3; i++) {
            if (l2d_in_rect(tx, ty, bx, 72 + i * 38, bw, bh)) {
                if (i == 0) l2d_set_state(STATE_PLAYING);
                else if (i == 1) l2d_set_state(STATE_SHOP);
                else { l2d_free_level_assets(); l2d_set_state(STATE_MENU); }
            }
        }
    }
    g_prevTouchDown = tDown;
}

static void l2d_run_end_screen(int32_t victory) {
    if (g_uiDirty) {
        g_uiDirty = 0;
        kryon_fillScreen(COL_DARK);
        kryon_setTextColor(victory ? COL_GREEN : COL_RED, COL_DARK);
        kryon_drawString(victory ? "LEVEL COMPLETE!" : "YOU DIED", (g_sw / 2) - 72, 46, 2);

        kryon_setTextColor(COL_WHITE, COL_DARK);
        l2d_draw_label_int("Kills: ", g_killedTotal, (g_sw / 2) - 42, 92, 1);
        l2d_draw_label_int("Cash: $", g_money, (g_sw / 2) - 42, 112, 1);

        l2d_draw_button((g_sw / 2) - 85, 146, 170, 32, victory ? "Next Level" : "Retry Level", 1);
    }

    int32_t key = l2d_poll_nav_key();
    int32_t tx = 0, ty = 0;
    int32_t tDown = kryon_getTouch(&tx, &ty);
    if (key == ' ' || key == '\r' || key == '\n' || (tDown && !g_prevTouchDown)) {
        if (victory) g_levelNum = (g_levelNum < 4) ? (g_levelNum + 1) : 1;
        l2d_start_level(g_levelNum);
    } else if (key == 'b' || key == 'B' || key == 27 || key == 8) {
        l2d_free_level_assets();
        l2d_set_state(STATE_MENU);
    }
    g_prevTouchDown = tDown;
}

int main(void) {
    kryon_print("[L2D] Starting Left 2 Die 3D");
    g_sw = kryon_screenWidth();
    g_sh = kryon_screenHeight();
    if (g_sw <= 0) g_sw = 320;
    if (g_sh <= 0) g_sh = 240;

    l2d_load_settings(&g_cfg);

    kryon_fillScreen(COL_BLACK);
    kryon_drawPNG("assets/splash.png", (g_sw - 124) / 2, (g_sh - 87) / 2, 0);
    uint32_t splashStart = kryon_millis();
    while (!kryon_shouldExit() && (kryon_millis() - splashStart < 1200)) {
        if (kryon_kbHasKey()) { kryon_kbGetKey(); break; }
        kryon_delay(20);
    }
    l2d_set_state(STATE_MENU);

    uint32_t prevMs = kryon_millis();
    while (!kryon_shouldExit() && !g_exitRequested) {
        uint32_t nowMs = kryon_millis();
        float dt = (float)(nowMs - prevMs) * 0.001f;
        if (dt > 0.08f) dt = 0.08f;
        if (dt < 0.005f) dt = 0.005f;
        prevMs = nowMs;

        switch (g_state) {
            case STATE_MENU:
                l2d_run_menu();
                kryon_delay(16);
                break;
            case STATE_LEVEL_SELECT:
                l2d_run_level_select();
                kryon_delay(16);
                break;
            case STATE_SHOP:
                l2d_run_shop();
                kryon_delay(16);
                break;
            case STATE_PLAYING:
                l2d_update_gameplay(dt, nowMs);
                if (g_state == STATE_PLAYING) {
                    l2d_render_gameplay(nowMs);
                }
                break;
            case STATE_PAUSED:
                l2d_run_paused();
                kryon_delay(16);
                break;
            case STATE_GAMEOVER:
                l2d_run_end_screen(0);
                kryon_delay(16);
                break;
            case STATE_VICTORY:
                l2d_run_end_screen(1);
                kryon_delay(16);
                break;
            default:
                l2d_set_state(STATE_MENU);
                break;
        }
    }

    l2d_free_level_assets();
    if (g_zombMesh >= 0) kryon_freeMesh3D(g_zombMesh);
    if (g_zombTex  >= 0) kryon_freeTexture3D(g_zombTex);
    if (g_bigMesh  >= 0) kryon_freeMesh3D(g_bigMesh);
    if (g_bigTex   >= 0) kryon_freeTexture3D(g_bigTex);
    if (g_weapTex[WEAP_PISTOL] >= 0) kryon_freeTexture3D(g_weapTex[WEAP_PISTOL]);
    if (g_weapTex[WEAP_UZI] >= 0)    kryon_freeTexture3D(g_weapTex[WEAP_UZI]);
    if (g_weapTex[WEAP_SHOTGUN] >= 0) kryon_freeTexture3D(g_weapTex[WEAP_SHOTGUN]);
    if (g_weapTex[WEAP_M16] >= 0)    kryon_freeTexture3D(g_weapTex[WEAP_M16]);
    if (g_fireTex >= 0)  kryon_freeTexture3D(g_fireTex);
    if (g_sightTex >= 0) kryon_freeTexture3D(g_sightTex);
    return 0;
}
