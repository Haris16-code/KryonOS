#include "../../../sdk/kryon_wasm.h"
#include "loader_3d.h"

#define MAX_3D_FILE    40960
#define MAX_SUB_VERTS  1024
#define MAX_MERGED_V   5400
#define MAX_MERGED_I   8200

static uint8_t  g_fileBuf[MAX_3D_FILE];
static float    g_srcV[MAX_SUB_VERTS * 3];
static float    g_vBuf[MAX_MERGED_V * 3];
static float    g_uvBuf[MAX_MERGED_V * 2];
static uint16_t g_iBuf[MAX_MERGED_I];

static int32_t rd_i32_be(const uint8_t *p) {
    return (int32_t)(((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) |
                     ((uint32_t)p[2] << 8)  |  (uint32_t)p[3]);
}
static int16_t rd_i16_be(const uint8_t *p) {
    return (int16_t)(((uint16_t)p[0] << 8) | (uint16_t)p[1]);
}

static void s_copy(char *d, const char *s, int m) {
    int i = 0; while (s && s[i] && i < m - 1) { d[i] = s[i]; i++; } d[i] = '\0';
}
static void s_cat(char *d, const char *s, int m) {
    int i = 0; while (d[i]) i++;
    int j = 0; while (s && s[j] && i < m - 1) d[i++] = s[j++]; d[i] = '\0';
}
static int s_starts(const char *s, const char *pfx) {
    while (*pfx) { if (*s++ != *pfx++) return 0; }
    return 1;
}

static int parse_int(const char **pp) {
    const char *p = *pp;
    while (*p == ' ' || *p == '\t' || *p == ',' || *p == ';') p++;
    int neg = 0, val = 0;
    if (*p == '-') { neg = 1; p++; }
    while (*p >= '0' && *p <= '9') { val = val * 10 + (*p - '0'); p++; }
    *pp = p;
    return neg ? -val : val;
}

static void emit_vert(int32_t *totalV, const float *src, int32_t srcIdx, uint8_t u, uint8_t v) {
    int32_t tv = *totalV;
    g_vBuf[tv * 3 + 0] = src[srcIdx * 3 + 0];
    g_vBuf[tv * 3 + 1] = src[srcIdx * 3 + 1];
    g_vBuf[tv * 3 + 2] = src[srcIdx * 3 + 2];
    g_uvBuf[tv * 2 + 0] = (float)u / 255.0f;
    g_uvBuf[tv * 2 + 1] = (float)v / 255.0f;
    *totalV = tv + 1;
}

int32_t l2d_load_3d_mesh(const char *path, float scale, int32_t flipY) {
    int32_t sz = kryon_fsGetFileSize(path);
    if (sz <= 4 || sz > MAX_3D_FILE) return -1;
    int32_t nread = kryon_fsReadBinary(path, g_fileBuf, (uint32_t)sz);
    if (nread < 6) return -1;

    int32_t pos = 0;
    int32_t meshCount = rd_i32_be(g_fileBuf + pos);
    pos += 4;
    if (meshCount <= 0 || meshCount > 128) return -1;

    int32_t totalV = 0;
    int32_t totalI = 0;
    float ySign = flipY ? -1.0f : 1.0f;

    for (int32_t m = 0; m < meshCount; m++) {
        if (pos + 2 > nread) break;
        int16_t vc = rd_i16_be(g_fileBuf + pos); pos += 2;
        if (vc < 0 || pos + vc * 6 > nread) break;

        int32_t subV = (vc < MAX_SUB_VERTS) ? vc : MAX_SUB_VERTS;
        for (int32_t v = 0; v < vc; v++) {
            int16_t vx = rd_i16_be(g_fileBuf + pos);
            int16_t vy = rd_i16_be(g_fileBuf + pos + 2);
            int16_t vz = rd_i16_be(g_fileBuf + pos + 4);
            pos += 6;
            if (v < subV) {
                g_srcV[v * 3 + 0] = (float)vx * scale;
                g_srcV[v * 3 + 1] = (float)vy * scale * ySign;
                g_srcV[v * 3 + 2] = (float)vz * scale;
            }
        }

        if (pos + 2 > nread) break;
        int16_t tc = rd_i16_be(g_fileBuf + pos); pos += 2;
        if (tc < 0 || pos + tc * 12 > nread) break;
        for (int32_t t = 0; t < tc; t++) {
            int16_t i0 = rd_i16_be(g_fileBuf + pos);
            int16_t i1 = rd_i16_be(g_fileBuf + pos + 2);
            int16_t i2 = rd_i16_be(g_fileBuf + pos + 4);
            uint8_t u0 = g_fileBuf[pos + 6],  v0 = g_fileBuf[pos + 7];
            uint8_t u1 = g_fileBuf[pos + 8],  v1 = g_fileBuf[pos + 9];
            uint8_t u2 = g_fileBuf[pos + 10], v2 = g_fileBuf[pos + 11];
            pos += 12;
            if (i0 >= 0 && i1 >= 0 && i2 >= 0 &&
                i0 < subV && i1 < subV && i2 < subV &&
                totalV + 3 <= MAX_MERGED_V && totalI + 3 <= MAX_MERGED_I) {
                int32_t b = totalV;
                emit_vert(&totalV, g_srcV, i2, u2, v2);
                emit_vert(&totalV, g_srcV, i1, u1, v1);
                emit_vert(&totalV, g_srcV, i0, u0, v0);
                g_iBuf[totalI++] = (uint16_t)(b + 0);
                g_iBuf[totalI++] = (uint16_t)(b + 1);
                g_iBuf[totalI++] = (uint16_t)(b + 2);
            }
        }

        if (pos + 2 > nread) break;
        int16_t qc = rd_i16_be(g_fileBuf + pos); pos += 2;
        if (qc < 0 || pos + qc * 16 > nread) break;
        for (int32_t q = 0; q < qc; q++) {
            int16_t i0 = rd_i16_be(g_fileBuf + pos);
            int16_t i1 = rd_i16_be(g_fileBuf + pos + 2);
            int16_t i2 = rd_i16_be(g_fileBuf + pos + 4);
            int16_t i3 = rd_i16_be(g_fileBuf + pos + 6);
            uint8_t u0 = g_fileBuf[pos + 8],  v0 = g_fileBuf[pos + 9];
            uint8_t u1 = g_fileBuf[pos + 10], v1 = g_fileBuf[pos + 11];
            uint8_t u2 = g_fileBuf[pos + 12], v2 = g_fileBuf[pos + 13];
            uint8_t u3 = g_fileBuf[pos + 14], v3 = g_fileBuf[pos + 15];
            pos += 16;
            if (i0 >= 0 && i1 >= 0 && i2 >= 0 && i3 >= 0 &&
                i0 < subV && i1 < subV && i2 < subV && i3 < subV &&
                totalV + 4 <= MAX_MERGED_V && totalI + 6 <= MAX_MERGED_I) {
                int32_t b = totalV;
                emit_vert(&totalV, g_srcV, i3, u3, v3);
                emit_vert(&totalV, g_srcV, i2, u2, v2);
                emit_vert(&totalV, g_srcV, i1, u1, v1);
                emit_vert(&totalV, g_srcV, i0, u0, v0);
                g_iBuf[totalI++] = (uint16_t)(b + 0);
                g_iBuf[totalI++] = (uint16_t)(b + 1);
                g_iBuf[totalI++] = (uint16_t)(b + 2);
                g_iBuf[totalI++] = (uint16_t)(b + 0);
                g_iBuf[totalI++] = (uint16_t)(b + 2);
                g_iBuf[totalI++] = (uint16_t)(b + 3);
            }
        }
    }

    if (totalV <= 0 || totalI < 3) return -1;
    return kryon_createMesh3D(g_vBuf, totalV, g_uvBuf, g_iBuf, totalI, 1);
}

static void make_asset_path(const char *raw, char *out, int maxLen) {
    s_copy(out, "assets/", maxLen);
    if (raw[0] == '/') raw++;
    s_cat(out, raw, maxLen);
}

int32_t l2d_load_level(int32_t levelNum, L2dLevel *out) {
    char path[32];
    s_copy(path, "assets/level1.txt", sizeof(path));
    path[12] = (char)('0' + levelNum);

    for (int i = 0; i < (int)sizeof(*out); i++) ((uint8_t*)out)[i] = 0;
    out->worldScale = 25.0f;
    out->enemyCount = 20;
    out->frequencyMs = 4500;

    char txt[2048];
    int32_t n = kryon_fsReadText(path, txt, sizeof(txt));
    if (n <= 0) return 0;

    const char *p = txt;
    while (*p) {
        char line[1024];
        int li = 0;
        while (*p && *p != '\n' && *p != '\r') {
            if (li < 1022) line[li++] = *p;
            p++;
        }
        line[li] = '\0';
        while (*p == '\n' || *p == '\r') p++;

        if (s_starts(line, "WORLD_MODEL=")) {
            make_asset_path(line + 12, out->worldModel, sizeof(out->worldModel));
        } else if (s_starts(line, "WORLD_TEXTURE=")) {
            make_asset_path(line + 14, out->worldTex, sizeof(out->worldTex));
        } else if (s_starts(line, "SKYBOX_TEXTURE=")) {
            make_asset_path(line + 15, out->skyTex, sizeof(out->skyTex));
        } else if (s_starts(line, "WORLD_SCALE=")) {
            const char *q = line + 12;
            int sc = parse_int(&q);
            if (sc > 0) out->worldScale = (float)sc;
        } else if (s_starts(line, "START=")) {
            const char *q = line + 6;
            out->start.x = (float)parse_int(&q) * 0.001f;
            out->start.y = (float)parse_int(&q) * 0.001f;
            out->start.z = (float)parse_int(&q) * 0.001f;
        } else if (s_starts(line, "FINISH=")) {
            const char *q = line + 7;
            out->finish.x = (float)parse_int(&q) * 0.001f;
            out->finish.y = (float)parse_int(&q) * 0.001f;
            out->finish.z = (float)parse_int(&q) * 0.001f;
        } else if (s_starts(line, "ENEMIES=")) {
            const char *q = line + 8;
            while (*q && out->spawnCount < L2D_MAX_SPAWNS) {
                while (*q == ' ' || *q == ';' || *q == ',') q++;
                if (!*q) break;
                float ex = (float)parse_int(&q) * 0.001f;
                float ey = (float)parse_int(&q) * 0.001f;
                float ez = (float)parse_int(&q) * 0.001f;
                out->spawns[out->spawnCount].x = ex;
                out->spawns[out->spawnCount].y = ey;
                out->spawns[out->spawnCount].z = ez;
                out->spawnCount++;
            }
        } else if (s_starts(line, "ENEMY_COUNT=")) {
            const char *q = line + 12;
            out->enemyCount = parse_int(&q);
        } else if (s_starts(line, "FREQUENCY=")) {
            const char *q = line + 10;
            out->frequencyMs = parse_int(&q);
        }
    }
    return 1;
}

void l2d_load_settings(L2dSettings *out) {
    out->pricePistol = 20;
    out->priceDualPistol = 100;
    out->priceShotgun = 300;
    out->priceM16 = 350;
    out->priceUzi = 250;
    out->priceMedkit = 50;
    out->lifeZombie = 100;
    out->lifeBigZombie = 400;

    char txt[512];
    if (kryon_fsReadText("assets/setting.txt", txt, sizeof(txt)) <= 0) return;
    const char *p = txt;
    while (*p) {
        char line[64]; int li = 0;
        while (*p && *p != '\n' && *p != '\r') { if (li < 62) line[li++] = *p; p++; }
        line[li] = '\0';
        while (*p == '\n' || *p == '\r') p++;
        const char *q = line;
        if (s_starts(line, "PRICE_PISTOL=")) { q += 13; out->pricePistol = parse_int(&q); }
        else if (s_starts(line, "PRICE_TWO_PISTOL=")) { q += 17; out->priceDualPistol = parse_int(&q); }
        else if (s_starts(line, "PRICE_SHOTGUN=")) { q += 14; out->priceShotgun = parse_int(&q); }
        else if (s_starts(line, "PRICE_M16=")) { q += 10; out->priceM16 = parse_int(&q); }
        else if (s_starts(line, "PRICE_UZI=")) { q += 10; out->priceUzi = parse_int(&q); }
        else if (s_starts(line, "PRICE_MEDICINE_CHEST=")) { q += 21; out->priceMedkit = parse_int(&q); }
        else if (s_starts(line, "LIFE_ZOMBIE=")) { q += 12; out->lifeZombie = parse_int(&q); }
        else if (s_starts(line, "LIFE_BIG_ZOMBIE=")) { q += 16; out->lifeBigZombie = parse_int(&q); }
    }
}
