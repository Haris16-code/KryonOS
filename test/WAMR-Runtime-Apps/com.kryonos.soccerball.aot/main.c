#include "kryon_wasm.h"

/* ============================================================================
 * Pure In-App .OBJ / .MTL 3D Renderer — Jumping Soccer Ball
 * - Parses assets/ball.mtl and assets/ball.obj directly inside WAMR
 * - No Kryon3D engine calls: pure C99 3D math, lighting, 256-bucket Z-sort,
 *   and double-buffered sprite triangle rasterization
 * ============================================================================ */

#define MAX_VERTS   1024
#define MAX_TRIS    2048
#define MAX_MTLS    8
#define OBJ_BUF_SZ  (64 * 1024)
#define MTL_BUF_SZ  4096

#define COL_BLACK   0x0000
#define COL_WHITE   0xFFFF
#define COL_CYAN    0x07FF
#define COL_YELLOW  0xFFE0
#define COL_GREEN   0x07E0
#define COL_RED     0xF800
#define COL_PANEL   0x10A3

/* --- Mesh & Material Storage (PSRAM-backed WASM linear memory) --- */
static uint8_t  g_objBuf[OBJ_BUF_SZ];
static char     g_mtlBuf[MTL_BUF_SZ];

static float    g_vx[MAX_VERTS];
static float    g_vy[MAX_VERTS];
static float    g_vz[MAX_VERTS];
static int16_t  g_px[MAX_VERTS];
static int16_t  g_py[MAX_VERTS];
static float    g_pz[MAX_VERTS];
static float    g_wx[MAX_VERTS];
static float    g_wy[MAX_VERTS];
static float    g_wz[MAX_VERTS];

static uint16_t g_t0[MAX_TRIS];
static uint16_t g_t1[MAX_TRIS];
static uint16_t g_t2[MAX_TRIS];
static uint8_t  g_tMat[MAX_TRIS];
static float    g_fnx[MAX_TRIS];
static float    g_fny[MAX_TRIS];
static float    g_fnz[MAX_TRIS];

static uint16_t g_visIdx[MAX_TRIS];
static uint8_t  g_visBucket[MAX_TRIS];
static uint16_t g_visColor[MAX_TRIS];
static uint16_t g_sortedIdx[MAX_TRIS];
static uint16_t g_bucketCount[256];
static uint16_t g_bucketOffset[256];

typedef struct {
    char name[24];
    float r, g, b;
} ObjMtl;

static ObjMtl   g_mtls[MAX_MTLS];
static int32_t  g_numMtls  = 0;
static int32_t  g_numVerts = 0;
static int32_t  g_numTris  = 0;

/* --- Screen & Physics State --- */
static int32_t  g_sw = 320;
static int32_t  g_sh = 240;
static int32_t  g_prevTouch = 0;

/* ============================================================================
 * Minimal -nostdlib Helpers (Zero env.* imports)
 * ============================================================================ */
void *memset(void *dst, int c, unsigned long n) {
    uint8_t *d = (uint8_t *)dst;
    uint8_t v = (uint8_t)c;
    while (n--) *d++ = v;
    return dst;
}

static uint16_t rgb565(int32_t r, int32_t g, int32_t b) {
    if (r < 0) r = 0; if (r > 255) r = 255;
    if (g < 0) g = 0; if (g > 255) g = 255;
    if (b < 0) b = 0; if (b > 255) b = 255;
    return (uint16_t)(((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3));
}

static float sb_fabs(float x) { return x < 0.0f ? -x : x; }

static float sb_sqrt(float x) {
    if (x <= 0.0f) return 0.0f;
    float r = x > 1.0f ? x * 0.5f : 1.0f;
    for (int i = 0; i < 10; i++) {
        r = 0.5f * (r + x / r);
    }
    return r;
}

static int32_t sb_streq(const char *a, const char *b) {
    while (*a && *b) {
        if (*a != *b) return 0;
        a++; b++;
    }
    return *a == *b;
}

static void sb_strcpy_lim(char *dst, const char *src, int32_t maxLen) {
    int32_t i = 0;
    while (i < maxLen - 1 && src[i]) {
        dst[i] = src[i];
        i++;
    }
    dst[i] = '\0';
}

static int32_t sb_starts_with(const char *s, const char *pfx) {
    while (*pfx) {
        if (*s != *pfx) return 0;
        s++; pfx++;
    }
    return 1;
}

static const char* sb_skip_ws(const char *p) {
    while (*p == ' ' || *p == '\t' || *p == '\r') p++;
    return p;
}

static const char* sb_read_word(const char *p, char *out, int32_t maxLen) {
    p = sb_skip_ws(p);
    int32_t i = 0;
    while (*p && *p != ' ' && *p != '\t' && *p != '\r' && *p != '\n') {
        if (i < maxLen - 1) out[i++] = *p;
        p++;
    }
    out[i] = '\0';
    return p;
}

static const char* sb_read_float(const char *p, float *out) {
    p = sb_skip_ws(p);
    float sign = 1.0f;
    if (*p == '-') { sign = -1.0f; p++; }
    else if (*p == '+') { p++; }

    float val = 0.0f;
    while (*p >= '0' && *p <= '9') {
        val = val * 10.0f + (float)(*p - '0');
        p++;
    }
    if (*p == '.') {
        p++;
        float frac = 0.1f;
        while (*p >= '0' && *p <= '9') {
            val += (float)(*p - '0') * frac;
            frac *= 0.1f;
            p++;
        }
    }
    *out = val * sign;
    return p;
}

static int32_t sb_read_face_vert(const char **pp) {
    const char *p = sb_skip_ws(*pp);
    if (!*p || *p == '\n' || *p == '\r') { *pp = p; return 0; }
    int32_t sign = 1;
    if (*p == '-') { sign = -1; p++; }
    int32_t v = 0;
    while (*p >= '0' && *p <= '9') {
        v = v * 10 + (*p - '0');
        p++;
    }
    /* Skip /vt/vn tokens */
    while (*p && *p != ' ' && *p != '\t' && *p != '\r' && *p != '\n') p++;
    *pp = p;
    return v * sign;
}

static void sb_int_to_str(int32_t v, char *buf) {
    if (v == 0) { buf[0] = '0'; buf[1] = '\0'; return; }
    char tmp[16];
    int32_t n = 0, neg = 0;
    if (v < 0) { neg = 1; v = -v; }
    while (v > 0 && n < 15) {
        tmp[n++] = (char)('0' + (v % 10));
        v /= 10;
    }
    int32_t k = 0;
    if (neg) buf[k++] = '-';
    while (n > 0) buf[k++] = tmp[--n];
    buf[k] = '\0';
}

static void sb_draw_label_int(const char *pfx, int32_t val, int32_t x, int32_t y, int32_t font) {
    char line[32], num[16];
    int32_t k = 0;
    while (*pfx && k < 20) line[k++] = *pfx++;
    sb_int_to_str(val, num);
    for (int32_t i = 0; num[i] && k < 31; i++) line[k++] = num[i];
    line[k] = '\0';
    kryon_drawString(line, x, y, font);
}

/* ============================================================================
 * Pure In-App .MTL & .OBJ Loader
 * ============================================================================ */
static int32_t sb_find_mtl(const char *name) {
    for (int32_t i = 0; i < g_numMtls; i++) {
        if (sb_streq(g_mtls[i].name, name)) return i;
    }
    return -1;
}

static void sb_load_mtl(const char *path) {
    int32_t len = kryon_fsReadText(path, g_mtlBuf, MTL_BUF_SZ - 1);
    if (len <= 0) return;
    g_mtlBuf[len] = '\0';

    int32_t cur = -1;
    const char *p = g_mtlBuf;
    while (*p) {
        const char *lineStart = sb_skip_ws(p);
        if (sb_starts_with(lineStart, "newmtl ")) {
            char name[24];
            sb_read_word(lineStart + 7, name, sizeof(name));
            if (g_numMtls < MAX_MTLS) {
                cur = g_numMtls++;
                sb_strcpy_lim(g_mtls[cur].name, name, 24);
                g_mtls[cur].r = 0.8f;
                g_mtls[cur].g = 0.8f;
                g_mtls[cur].b = 0.8f;
            }
        } else if (cur >= 0 && sb_starts_with(lineStart, "Kd ")) {
            float r = 0.8f, g = 0.8f, b = 0.8f;
            const char *q = sb_read_float(lineStart + 3, &r);
            q = sb_read_float(q, &g);
            sb_read_float(q, &b);
            g_mtls[cur].r = r;
            g_mtls[cur].g = g;
            g_mtls[cur].b = b;
        }
        while (*p && *p != '\n') p++;
        if (*p == '\n') p++;
    }
}

static int32_t sb_load_obj(const char *path) {
    int32_t fsz = kryon_fsGetFileSize(path);
    if (fsz <= 0 || fsz >= OBJ_BUF_SZ) return 0;

    int32_t got = kryon_fsReadBinary(path, g_objBuf, (uint32_t)fsz);
    if (got <= 0) return 0;
    g_objBuf[got] = '\0';

    g_numMtls = 0;
    g_numVerts = 0;
    g_numTris = 0;

    /* Fallback material 0 */
    sb_strcpy_lim(g_mtls[0].name, "default", 24);
    g_mtls[0].r = 0.85f; g_mtls[0].g = 0.85f; g_mtls[0].b = 0.85f;
    g_numMtls = 1;
    uint8_t curMtl = 0;

    float minX =  1e9f, minY =  1e9f, minZ =  1e9f;
    float maxX = -1e9f, maxY = -1e9f, maxZ = -1e9f;

    const char *p = (const char *)g_objBuf;
    while (*p) {
        const char *ls = sb_skip_ws(p);
        if (ls[0] == 'v' && ls[1] == ' ') {
            if (g_numVerts < MAX_VERTS) {
                float x = 0.0f, y = 0.0f, z = 0.0f;
                const char *q = sb_read_float(ls + 2, &x);
                q = sb_read_float(q, &y);
                sb_read_float(q, &z);
                g_vx[g_numVerts] = x;
                g_vy[g_numVerts] = y;
                g_vz[g_numVerts] = z;
                if (x < minX) minX = x; if (x > maxX) maxX = x;
                if (y < minY) minY = y; if (y > maxY) maxY = y;
                if (z < minZ) minZ = z; if (z > maxZ) maxZ = z;
                g_numVerts++;
            }
        } else if (ls[0] == 'f' && ls[1] == ' ') {
            int32_t poly[12];
            int32_t nPoly = 0;
            const char *q = ls + 2;
            while (*q && *q != '\n' && *q != '\r' && nPoly < 12) {
                int32_t idx = sb_read_face_vert(&q);
                if (idx == 0) break;
                if (idx < 0) idx = g_numVerts + idx;
                else idx = idx - 1;
                if (idx >= 0 && idx < g_numVerts) {
                    poly[nPoly++] = idx;
                }
            }
            for (int32_t k = 1; k + 1 < nPoly; k++) {
                if (g_numTris < MAX_TRIS) {
                    g_t0[g_numTris] = (uint16_t)poly[0];
                    g_t1[g_numTris] = (uint16_t)poly[k];
                    g_t2[g_numTris] = (uint16_t)poly[k + 1];
                    g_tMat[g_numTris] = curMtl;
                    g_numTris++;
                }
            }
        } else if (sb_starts_with(ls, "usemtl ")) {
            char name[24];
            sb_read_word(ls + 7, name, sizeof(name));
            int32_t found = sb_find_mtl(name);
            if (found >= 0) curMtl = (uint8_t)found;
        } else if (sb_starts_with(ls, "mtllib ")) {
            char fname[48], pathBuf[64];
            sb_read_word(ls + 7, fname, sizeof(fname));
            const char *ap = "assets/";
            int32_t k = 0;
            while (*ap) pathBuf[k++] = *ap++;
            for (int32_t i = 0; fname[i] && k < 63; i++) pathBuf[k++] = fname[i];
            pathBuf[k] = '\0';
            sb_load_mtl(pathBuf);
        }

        while (*p && *p != '\n') p++;
        if (*p == '\n') p++;
    }

    if (g_numVerts == 0 || g_numTris == 0) return 0;

    /* Center model at (0,0,0) and normalize radius to 1.0 */
    float cx = 0.5f * (minX + maxX);
    float cy = 0.5f * (minY + maxY);
    float cz = 0.5f * (minZ + maxZ);
    float rx = 0.5f * (maxX - minX);
    float ry = 0.5f * (maxY - minY);
    float rz = 0.5f * (maxZ - minZ);
    float maxR = rx;
    if (ry > maxR) maxR = ry;
    if (rz > maxR) maxR = rz;
    if (maxR < 0.0001f) maxR = 1.0f;
    float invR = 1.0f / maxR;

    for (int32_t i = 0; i < g_numVerts; i++) {
        g_vx[i] = (g_vx[i] - cx) * invR;
        g_vy[i] = (g_vy[i] - cy) * invR;
        g_vz[i] = (g_vz[i] - cz) * invR;
    }

    /* Precompute unit face normals for fast per-frame culling & shading */
    for (int32_t t = 0; t < g_numTris; t++) {
        uint16_t i0 = g_t0[t], i1 = g_t1[t], i2 = g_t2[t];
        float ax = g_vx[i1] - g_vx[i0];
        float ay = g_vy[i1] - g_vy[i0];
        float az = g_vz[i1] - g_vz[i0];
        float bx = g_vx[i2] - g_vx[i0];
        float by = g_vy[i2] - g_vy[i0];
        float bz = g_vz[i2] - g_vz[i0];
        float nx = ay * bz - az * by;
        float ny = az * bx - ax * bz;
        float nz = ax * by - ay * bx;
        float len = sb_sqrt(nx * nx + ny * ny + nz * nz);
        if (len > 1e-6f) {
            float inv = 1.0f / len;
            nx *= inv; ny *= inv; nz *= inv;
        } else {
            nx = 0.0f; ny = 1.0f; nz = 0.0f;
        }
        g_fnx[t] = nx;
        g_fny[t] = ny;
        g_fnz[t] = nz;
    }

    return 1;
}

/* ============================================================================
 * 3D Pitch Floor, Shadow & Pure Software Triangle Renderer
 * ============================================================================ */
static void sb_draw_pitch_scene(float ballY, float floorY, float camZ, float focal) {
    /* Sky gradient bands */
    int32_t horizonY = (g_sh * 46) / 100;
    kryon_fillRect(0, 0, g_sw, horizonY / 2, rgb565(18, 42, 92));
    kryon_fillRect(0, horizonY / 2, g_sw, horizonY - horizonY / 2, rgb565(44, 108, 178));

    /* Grass pitch stripes in perspective */
    int32_t grassH = g_sh - horizonY;
    int32_t bands = 6;
    for (int32_t b = 0; b < bands; b++) {
        int32_t y0 = horizonY + (b * b * grassH) / (bands * bands);
        int32_t y1 = horizonY + ((b + 1) * (b + 1) * grassH) / (bands * bands);
        if (y1 <= y0) y1 = y0 + 1;
        uint16_t col = (b & 1) ? rgb565(24, 124, 48) : rgb565(32, 148, 60);
        kryon_fillRect(0, y0, g_sw, y1 - y0, col);
    }

    /* Horizon & perspective pitch lines */
    kryon_drawFastHLine(0, horizonY, g_sw, rgb565(190, 235, 200));
    int32_t cx = g_sw / 2;
    kryon_drawLine(cx, horizonY, 0, g_sh - 1, rgb565(180, 230, 185));
    kryon_drawLine(cx, horizonY, g_sw - 1, g_sh - 1, rgb565(180, 230, 185));
    kryon_drawLine(cx, horizonY, cx, g_sh - 1, rgb565(150, 210, 160));

    /* Dynamic ground shadow directly below the jumping ball */
    float heightAboveFloor = ballY - (floorY + 1.0f);
    if (heightAboveFloor < 0.0f) heightAboveFloor = 0.0f;
    float shadowScale = 1.0f / (1.0f + heightAboveFloor * 0.38f);
    int32_t sy = (int32_t)(g_sh * 0.5f - (floorY * focal) / camZ);
    if (sy >= horizonY && sy < g_sh) {
        int32_t rx = (int32_t)((1.0f * focal / camZ) * 0.92f * shadowScale);
        int32_t ry = (int32_t)(rx * 0.28f);
        if (rx < 6) rx = 6;
        if (ry < 3) ry = 3;
        uint16_t shCol = rgb565(12, 54, 20);
        for (int32_t dy = -ry; dy <= ry; dy++) {
            float t = (float)dy / (float)ry;
            float w = sb_sqrt(1.0f - t * t);
            int32_t hw = (int32_t)(rx * w);
            if (hw > 0) {
                kryon_drawFastHLine(cx - hw, sy + dy, hw * 2, shCol);
            }
        }
    }
}

static void sb_render_obj(float ballY, float rotX, float rotY, float rotZ,
                          float scaleX, float scaleY, float scaleZ,
                          float camZ, float focal, int32_t *outVisCount) {
    float sx = kryon_mathSin(rotX), cx = kryon_mathCos(rotX);
    float sy = kryon_mathSin(rotY), cy = kryon_mathCos(rotY);
    float sz = kryon_mathSin(rotZ), cz = kryon_mathCos(rotZ);

    /* Combined rotation matrix R = Rz * Ry * Rx */
    float r00 = cz * cy;
    float r01 = cz * sy * sx - sz * cx;
    float r02 = cz * sy * cx + sz * sx;

    float r10 = sz * cy;
    float r11 = sz * sy * sx + cz * cx;
    float r12 = sz * sy * cx - cz * sx;

    float r20 = -sy;
    float r21 = cy * sx;
    float r22 = cy * cx;

    float halfW = (float)g_sw * 0.5f;
    float halfH = (float)g_sh * 0.5f;

    /* 1. Transform & project all vertices */
    for (int32_t i = 0; i < g_numVerts; i++) {
        float x = g_vx[i] * scaleX;
        float y = g_vy[i] * scaleY;
        float z = g_vz[i] * scaleZ;

        float wx = r00 * x + r01 * y + r02 * z;
        float wy = r10 * x + r11 * y + r12 * z + ballY;
        float wz = r20 * x + r21 * y + r22 * z + camZ;

        g_wx[i] = wx;
        g_wy[i] = wy;
        g_wz[i] = wz;

        float invZ = (wz > 0.2f) ? (focal / wz) : (focal / 0.2f);
        g_px[i] = (int16_t)(halfW + wx * invZ);
        g_py[i] = (int16_t)(halfH - wy * invZ);
        g_pz[i] = wz;
    }

    /* 2. Backface cull, shade from .mtl Kd, and bucket by Z */
    for (int32_t b = 0; b < 256; b++) g_bucketCount[b] = 0;

    const float lx = 0.46f, ly = 0.78f, lz = -0.43f;
    float zMin = camZ - 1.5f;
    float zSpanInv = 255.0f / 3.0f;

    int32_t vis = 0;
    for (int32_t t = 0; t < g_numTris; t++) {
        float nx = r00 * g_fnx[t] + r01 * g_fny[t] + r02 * g_fnz[t];
        float ny = r10 * g_fnx[t] + r11 * g_fny[t] + r12 * g_fnz[t];
        float nz = r20 * g_fnx[t] + r21 * g_fny[t] + r22 * g_fnz[t];

        uint16_t i0 = g_t0[t];
        /* View vector from vertex to camera (0, 0, 0) is (-wx, -wy, -wz) */
        float dotCam = -(nx * g_wx[i0] + ny * g_wy[i0] + nz * g_wz[i0]);
        if (dotCam <= 0.0f) continue;

        uint16_t i1 = g_t1[t], i2 = g_t2[t];
        float zAvg = (g_pz[i0] + g_pz[i1] + g_pz[i2]) * 0.333333f;
        int32_t bucket = (int32_t)((zAvg - zMin) * zSpanInv);
        if (bucket < 0) bucket = 0;
        if (bucket > 255) bucket = 255;

        /* Directional + hemisphere lighting */
        float ndotl = nx * lx + ny * ly + nz * lz;
        if (ndotl < 0.0f) ndotl = 0.0f;
        float intensity = 0.28f + 0.12f * ny + 0.72f * ndotl;
        if (intensity > 1.15f) intensity = 1.15f;

        ObjMtl *m = &g_mtls[g_tMat[t]];
        /* Boost dark/light contrast slightly for crisp LCD soccer panels */
        float mr = m->r, mg = m->g, mb = m->b;
        if (mr < 0.25f) { mr = 0.14f; mg = 0.15f; mb = 0.18f; }
        else            { mr = 0.96f; mg = 0.97f; mb = 1.00f; }

        int32_t cr = (int32_t)(mr * intensity * 255.0f);
        int32_t cg = (int32_t)(mg * intensity * 255.0f);
        int32_t cb = (int32_t)(mb * intensity * 255.0f);

        g_visIdx[vis]    = (uint16_t)t;
        g_visBucket[vis] = (uint8_t)bucket;
        g_visColor[vis]  = rgb565(cr, cg, cb);
        g_bucketCount[bucket]++;
        vis++;
    }

    /* 3. Prefix sum & scatter for O(N) back-to-front painter's sort */
    uint16_t acc = 0;
    for (int32_t b = 255; b >= 0; b--) {
        g_bucketOffset[b] = acc;
        acc = (uint16_t)(acc + g_bucketCount[b]);
    }
    for (int32_t v = 0; v < vis; v++) {
        uint8_t b = g_visBucket[v];
        g_sortedIdx[g_bucketOffset[b]++] = (uint16_t)v;
    }

    /* 4. Rasterize sorted triangles into sprite */
    for (int32_t s = 0; s < vis; s++) {
        int32_t v = g_sortedIdx[s];
        uint16_t t = g_visIdx[v];
        uint16_t i0 = g_t0[t], i1 = g_t1[t], i2 = g_t2[t];
        kryon_fillTriangle(g_px[i0], g_py[i0],
                           g_px[i1], g_py[i1],
                           g_px[i2], g_py[i2],
                           g_visColor[v]);
    }

    *outVisCount = vis;
}

/* ============================================================================
 * Main Entry
 * ============================================================================ */
int main(void) {
    g_sw = kryon_screenWidth();
    g_sh = kryon_screenHeight();

    kryon_fillScreen(COL_BLACK);
    kryon_setTextColor(COL_CYAN, COL_BLACK);
    kryon_drawString("Loading assets/ball.obj...", 20, g_sh / 2 - 12, 2);

    if (!sb_load_obj("assets/ball.obj")) {
        kryon_fillScreen(COL_RED);
        kryon_setTextColor(COL_WHITE, COL_RED);
        kryon_drawString("Failed to load assets/ball.obj", 12, g_sh / 2 - 10, 2);
        kryon_delay(2000);
        kryon_exit();
        return 1;
    }

    if (!kryon_createSprite(g_sw, g_sh)) {
        kryon_fillScreen(COL_RED);
        kryon_setTextColor(COL_WHITE, COL_RED);
        kryon_drawString("Sprite alloc failed", 20, g_sh / 2 - 10, 2);
        kryon_delay(1500);
        kryon_exit();
        return 1;
    }
    kryon_bindSprite(1);

    /* Jumping ball physics state */
    const float floorY = -1.35f;
    const float camZ   = 4.8f;
    const float focal  = (float)g_sh * 1.15f;

    float ballY  = floorY + 1.0f;
    float velY   = 5.4f;
    float rotX   = 0.25f, rotY = 0.0f, rotZ = 0.1f;
    float spinVX = 1.1f,  spinVY = 1.8f;
    float squash = 0.0f;

    int32_t bounces  = 0;
    int32_t visTris  = 0;
    int32_t fps      = 0;
    int32_t frames   = 0;
    uint32_t fpsMs   = kryon_millis();
    uint32_t lastMs  = fpsMs;

    int32_t exitBtnX = g_sw - 58;
    int32_t exitBtnY = g_sh - 24;
    int32_t kickBtnX = 6;
    int32_t kickBtnY = g_sh - 24;

    while (!kryon_shouldExit()) {
        uint32_t now = kryon_millis();
        float dt = (float)(now - lastMs) * 0.001f;
        lastMs = now;
        if (dt > 0.06f) dt = 0.06f;
        if (dt < 0.001f) dt = 0.001f;

        /* Keyboard & Trackball input */
        while (kryon_kbHasKey()) {
            int32_t k = kryon_kbGetKey();
            if (k == ' ' || k == '\r' || k == '\n') {
                velY = 6.2f;
                spinVY += 1.4f;
                squash = 0.18f;
            } else if (k == 'a' || k == 'A') {
                spinVY -= 1.2f;
            } else if (k == 'd' || k == 'D') {
                spinVY += 1.2f;
            } else if (k == 'q' || k == 'Q' || k == 27) {
                kryon_bindSprite(0);
                kryon_deleteSprite();
                kryon_exit();
                return 0;
            }
        }

        int32_t dx = 0, dy = 0;
        kryon_trackballGetDelta(&dx, &dy);
        if (dx != 0 || dy != 0) {
            rotY += (float)dx * 0.05f;
            rotX += (float)dy * 0.05f;
        }
        if (kryon_trackballIsClicked()) {
            velY = 6.2f;
            spinVY += 1.2f;
        }

        /* Touch input: [EXIT], [KICK], or tap anywhere to jump higher */
        int32_t tx = 0, ty = 0;
        int32_t td = kryon_getTouch(&tx, &ty);
        if (td && !g_prevTouch) {
            if (tx >= exitBtnX && tx <= g_sw - 4 && ty >= exitBtnY && ty <= g_sh - 4) {
                kryon_bindSprite(0);
                kryon_deleteSprite();
                kryon_exit();
                return 0;
            } else {
                velY = 6.4f;
                spinVY = (tx < g_sw / 2) ? -3.0f : 3.0f;
                squash = 0.16f;
            }
        }
        g_prevTouch = td;

        /* Ball jump & bounce physics */
        velY -= 12.5f * dt;
        ballY += velY * dt;
        if (ballY <= floorY + 1.0f) {
            ballY = floorY + 1.0f;
            if (velY < -0.5f) {
                bounces++;
                squash = 0.22f;
                spinVX = -spinVX * 0.85f + 0.7f;
            }
            velY = 5.2f;
        }

        if (squash > 0.0f) {
            squash -= dt * 1.4f;
            if (squash < 0.0f) squash = 0.0f;
        }

        rotX += spinVX * dt;
        rotY += spinVY * dt;
        rotZ += 0.45f * dt;

        float scaleY = 1.0f - squash;
        float scaleXZ = 1.0f + squash * 0.5f;

        /* Render 3D pitch, shadow & .obj soccer ball */
        sb_draw_pitch_scene(ballY, floorY, camZ, focal);
        sb_render_obj(ballY, rotX, rotY, rotZ,
                      scaleXZ, scaleY, scaleXZ,
                      camZ, focal, &visTris);

        /* Minimal HUD */
        kryon_fillRect(0, 0, g_sw, 20, COL_PANEL);
        kryon_drawFastHLine(0, 19, g_sw, COL_CYAN);
        kryon_setTextColor(COL_YELLOW, COL_PANEL);
        kryon_drawString("SOCCER .OBJ", 6, 4, 1);
        kryon_setTextColor(COL_GREEN, COL_PANEL);
        sb_draw_label_int("FPS:", fps, 118, 4, 1);
        kryon_setTextColor(COL_WHITE, COL_PANEL);
        sb_draw_label_int("TRI:", visTris, 174, 4, 1);
        kryon_setTextColor(COL_CYAN, COL_PANEL);
        sb_draw_label_int("JMP:", bounces, 246, 4, 1);

        /* [KICK] & [EXIT] pills */
        kryon_fillRoundRect(kickBtnX, kickBtnY, 54, 18, 4, COL_PANEL);
        kryon_drawRoundRect(kickBtnX, kickBtnY, 54, 18, 4, COL_GREEN);
        kryon_setTextColor(COL_GREEN, COL_PANEL);
        kryon_drawString("KICK", kickBtnX + 13, kickBtnY + 5, 1);

        kryon_fillRoundRect(exitBtnX, exitBtnY, 54, 18, 4, COL_RED);
        kryon_setTextColor(COL_WHITE, COL_RED);
        kryon_drawString("EXIT", exitBtnX + 13, exitBtnY + 5, 1);

        kryon_pushSprite(0, 0);

        frames++;
        if (now - fpsMs >= 1000) {
            fps = frames;
            frames = 0;
            fpsMs = now;
        }
        kryon_delay(0);
    }

    kryon_bindSprite(0);
    kryon_deleteSprite();
    return 0;
}
