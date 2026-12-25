// True 3D Rotating Trefoil Torus Knot (Cached Mesh + Z-Buffer + Texture + Point Light)
// WAMR Xtensa AOT Edition using Kryon3D Engine

#include "../../../sdk/kryon_wasm.h"

#define TFT_BLACK  0x0000
#define TFT_WHITE  0xFFFF
#define TFT_CYAN   0x07FF
#define TFT_GREEN  0x07E0
#define TFT_RED    0xF800
#define TFT_DARKBG 0x0841

#define U_STEPS   48
#define V_STEPS   10
#define TOTAL_V   (U_STEPS * V_STEPS)
#define TOTAL_IDX (U_STEPS * V_STEPS * 6)
#define TWO_PI    6.2831853f

typedef struct { float x, y, z; } Vec3;

static float    g_verts[TOTAL_V * 3];
static float    g_uvs[TOTAL_V * 2];
static uint16_t g_indices[TOTAL_IDX];
static uint16_t g_tex[64 * 8];

static void format_fps(uint32_t fps, char* out) {
    out[0] = 'F'; out[1] = 'P'; out[2] = 'S'; out[3] = ':'; out[4] = ' ';
    if (fps >= 100) {
        out[5] = (char)('0' + (fps / 100) % 10);
        out[6] = (char)('0' + (fps / 10) % 10);
        out[7] = (char)('0' + (fps % 10));
        out[8] = ' '; out[9] = '\0';
    } else if (fps >= 10) {
        out[5] = (char)('0' + (fps / 10));
        out[6] = (char)('0' + (fps % 10));
        out[7] = ' '; out[8] = ' '; out[9] = '\0';
    } else {
        out[5] = (char)('0' + fps);
        out[6] = ' '; out[7] = ' '; out[8] = '\0';
    }
}

static void trefoil_center(float u, Vec3* out) {
    out->x = 0.56f * (kryon_mathSin(u) + 2.0f * kryon_mathSin(2.0f * u));
    out->y = 0.56f * (kryon_mathCos(u) - 2.0f * kryon_mathCos(2.0f * u));
    out->z = -0.88f * kryon_mathSin(3.0f * u);
}

static void build_torus_knot_mesh(void) {
    const float tubeR = 0.28f;
    Vec3 prevN = { 0, 0, 1 };

    for (int i = 0; i < U_STEPS; i++) {
        float u = ((float)i / (float)U_STEPS) * TWO_PI;
        Vec3 c, c2;
        trefoil_center(u, &c);
        trefoil_center(u + 0.015f, &c2);

        float tx = c2.x - c.x, ty = c2.y - c.y, tz = c2.z - c.z;
        float tLen = kryon_mathSqrt(tx * tx + ty * ty + tz * tz);
        if (tLen < 1e-5f) tLen = 1.0f;
        tx /= tLen; ty /= tLen; tz /= tLen;

        float nx, ny, nz;
        if (i == 0) {
            float ax = 0.0f, ay = 0.0f, az = 1.0f;
            if (tz > 0.9f || tz < -0.9f) { ax = 1.0f; az = 0.0f; }
            nx = ty * az - tz * ay;
            ny = tz * ax - tx * az;
            nz = tx * ay - ty * ax;
        } else {
            float dot = prevN.x * tx + prevN.y * ty + prevN.z * tz;
            nx = prevN.x - dot * tx;
            ny = prevN.y - dot * ty;
            nz = prevN.z - dot * tz;
        }
        float nLen = kryon_mathSqrt(nx * nx + ny * ny + nz * nz);
        if (nLen < 1e-5f) nLen = 1.0f;
        nx /= nLen; ny /= nLen; nz /= nLen;

        float bx = ty * nz - tz * ny;
        float by = tz * nx - tx * nz;
        float bz = tx * ny - ty * nx;
        prevN.x = nx; prevN.y = ny; prevN.z = nz;

        for (int j = 0; j < V_STEPS; j++) {
            float v = ((float)j / (float)V_STEPS) * TWO_PI;
            float cv = kryon_mathCos(v), sv = kryon_mathSin(v);
            int idx = i * V_STEPS + j;
            g_verts[idx * 3 + 0] = c.x + tubeR * (cv * nx + sv * bx);
            g_verts[idx * 3 + 1] = c.y + tubeR * (cv * ny + sv * by);
            g_verts[idx * 3 + 2] = c.z + tubeR * (cv * nz + sv * bz);
            g_uvs[idx * 2 + 0] = (float)i / (float)U_STEPS;
            g_uvs[idx * 2 + 1] = (float)j / (float)V_STEPS;
        }
    }

    int k = 0;
    for (int i = 0; i < U_STEPS; i++) {
        int iNext = (i + 1) % U_STEPS;
        for (int j = 0; j < V_STEPS; j++) {
            int jNext = (j + 1) % V_STEPS;
            uint16_t i00 = (uint16_t)(i * V_STEPS + j);
            uint16_t i10 = (uint16_t)(iNext * V_STEPS + j);
            uint16_t i11 = (uint16_t)(iNext * V_STEPS + jNext);
            uint16_t i01 = (uint16_t)(i * V_STEPS + jNext);
            g_indices[k++] = i00; g_indices[k++] = i10; g_indices[k++] = i11;
            g_indices[k++] = i00; g_indices[k++] = i11; g_indices[k++] = i01;
        }
    }

    for (int y = 0; y < 8; y++) {
        float stripe = (y == 0 || y == 4) ? 1.0f : 0.72f;
        for (int x = 0; x < 64; x++) {
            float ang = ((float)x / 64.0f) * TWO_PI;
            int r = (int)((128.0f + 127.0f * kryon_mathSin(ang)) * stripe);
            int g = (int)((128.0f + 127.0f * kryon_mathSin(ang + 2.0944f)) * stripe);
            int b = (int)((128.0f + 127.0f * kryon_mathSin(ang + 4.1888f)) * stripe);
            g_tex[y * 64 + x] = (uint16_t)(((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3));
        }
    }
}

int main(void) {
    int32_t sw = kryon_screenWidth();
    int32_t sh = kryon_screenHeight();
    if (sw <= 0) sw = 320;
    if (sh <= 0) sh = 240;

    const int32_t hudH = 34;
    const int32_t viewH = sh - hudH;

    kryon_fillScreen(TFT_BLACK);
    kryon_fillRect(0, 0, sw, hudH, TFT_BLACK);
    kryon_setTextColor(TFT_CYAN, TFT_BLACK);
    kryon_drawString("3D Torus Knot", 8, 8, 2);

    kryon_fillRoundRect(sw - 38, 4, 34, 26, 4, TFT_RED);
    kryon_setTextColor(TFT_WHITE, TFT_RED);
    kryon_drawString("X", sw - 25, 9, 2);

    if (!kryon_begin3D(sw, viewH)) {
        kryon_setTextColor(TFT_RED, TFT_BLACK);
        kryon_drawString("begin3D failed!", 20, 100, 2);
        kryon_delay(2000);
        return 1;
    }

    build_torus_knot_mesh();
    kryon_enableZBuffer3D(1);
    kryon_setCamera3D(0.0f, 0.0f, -5.4f, 0.0f, 0.0f, 0.0f, 58.0f);
    kryon_setLight3D(0.45f, -0.65f, -0.60f, 0.25f, 0.75f);
    kryon_setPointLight3D(0, 1.8f, 1.2f, -2.5f, 0x07FF, 6.0f, 0.8f);
    kryon_setShadingMode3D(1);

    int32_t meshId = kryon_createMesh3D(g_verts, TOTAL_V, g_uvs, g_indices, TOTAL_IDX, 1);
    int32_t texId  = kryon_createTexture3D(64, 8, g_tex);

    float rx = 0.35f, ry = 0.0f, rz = 0.1f;
    float vx = 0.018f, vy = 0.032f, vz = 0.008f;
    const float baseVx = 0.018f, baseVy = 0.032f, baseVz = 0.008f;

    int32_t tx = 0, ty = 0, lastTx = 0, lastTy = 0, wasTouched = 0;
    uint32_t frames = 0;
    uint32_t lastFpsMs = kryon_millis();
    char fpsBuf[16];
    format_fps(0, fpsBuf);
    kryon_setTextColor(TFT_GREEN, TFT_BLACK);
    kryon_drawString(fpsBuf, sw / 2 - 10, 8, 2);

    while (!kryon_shouldExit()) {
        int32_t touched = kryon_getTouch(&tx, &ty);
        if (touched) {
            if (wasTouched) {
                vy += (float)(tx - lastTx) * 0.0035f;
                vx -= (float)(ty - lastTy) * 0.0035f;
            }
            lastTx = tx;
            lastTy = ty;
        }
        wasTouched = touched;

        int32_t tbDx = 0, tbDy = 0;
        kryon_trackballGetDelta(&tbDx, &tbDy);
        if (tbDx != 0 || tbDy != 0) {
            vy += (float)tbDx * 0.025f;
            vx -= (float)tbDy * 0.025f;
        }

        if (kryon_kbHasKey()) {
            int32_t k = kryon_kbGetKey();
            if (k == 'q' || k == 'Q' || k == 27) break;
        }

        vx = vx * 0.96f + baseVx * 0.04f;
        vy = vy * 0.96f + baseVy * 0.04f;
        vz = vz * 0.96f + baseVz * 0.04f;
        rx += vx; ry += vy; rz += vz;

        kryon_clear3D(TFT_DARKBG);
        kryon_drawSkyGradient3D(0x0008, 0x0842, 0x0000);
        if (meshId >= 0) {
            kryon_drawModel3D(meshId, 0.0f, 0.0f, 0.0f, rx, ry, rz, 1.0f, texId, 0, 0, 0.0f);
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

    if (meshId >= 0) kryon_freeMesh3D(meshId);
    if (texId >= 0) kryon_freeTexture3D(texId);
    return 0;
}
