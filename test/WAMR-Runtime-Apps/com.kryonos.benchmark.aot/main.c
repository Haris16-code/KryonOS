#include "../../../sdk/kryon_wasm.h"

// KryonOS Hardware Benchmark Suite - WAMR Xtensa AOT (.aot) Edition
// Interactive Menu + FastMath + 2D DMA + 3D Cube + Multi-Cube + Complex 3D Scene (Knot + Orbiting Octahedrons)

#define C_BLACK   0x0000
#define C_WHITE   0xFFFF
#define C_GRAY    0x7BEF
#define C_DARK    0x2104
#define C_CARD    0x18C3
#define C_BORDER  0x39E7
#define C_GREEN   0x07E0
#define C_BTN_GRN 0x2664
#define C_BTN_BLU 0x1B3F
#define C_RED     0xF800
#define C_CYAN    0x07FF
#define C_YELLOW  0xFFE0
#define C_ORANGE  0xFD20

enum BenchState {
    ST_MENU = 0,
    ST_RESULTS = 1
};

static int32_t SW = 320;
static int32_t SH = 240;

static uint32_t scoreMath = 0;
static uint32_t score2D = 0;
static uint32_t scoreCube = 0;
static uint32_t scoreMulti = 0;
static uint32_t scoreComplex = 0;
static uint32_t fpsCube = 0;
static uint32_t fpsMulti = 0;
static uint32_t fpsComplex = 0;

static const float CUBE_VERTS[8][3] = {
    {-1.0f, -1.0f, -1.0f}, { 1.0f, -1.0f, -1.0f},
    { 1.0f,  1.0f, -1.0f}, {-1.0f,  1.0f, -1.0f},
    {-1.0f, -1.0f,  1.0f}, { 1.0f, -1.0f,  1.0f},
    { 1.0f,  1.0f,  1.0f}, {-1.0f,  1.0f,  1.0f}
};

static const uint8_t CUBE_FACES[6][4] = {
    {0, 1, 2, 3}, {5, 4, 7, 6}, {4, 0, 3, 7},
    {1, 5, 6, 2}, {3, 2, 6, 7}, {4, 5, 1, 0}
};

static const uint16_t FACE_COLORS[6] = {
    0xF800, 0x07E0, 0x001F, 0xFFE0, 0x07FF, 0xF81F
};

static void uint_to_str(uint32_t v, char* buf) {
    if (v == 0) { buf[0] = '0'; buf[1] = '\0'; return; }
    char tmp[12];
    int n = 0;
    while (v > 0 && n < 11) {
        tmp[n++] = (char)('0' + (v % 10));
        v /= 10;
    }
    int pos = 0;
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

static int32_t hit(int32_t tx, int32_t ty, int32_t x, int32_t y, int32_t w, int32_t h) {
    return (tx >= x && tx <= x + w && ty >= y && ty <= y + h);
}

static void drawHeader(const char* title) {
    kryon_fillRect(0, 0, SW, 30, C_CARD);
    kryon_setTextColor(C_WHITE, C_CARD);
    kryon_drawString(title, 10, 7, 2);
    kryon_fillRoundRect(SW - 36, 3, 32, 24, 4, C_RED);
    kryon_setTextColor(C_WHITE, C_RED);
    kryon_drawString("X", SW - 24, 7, 2);
}

static void drawBtn(int32_t x, int32_t y, int32_t w, int32_t h, const char* lbl, uint16_t bg, uint16_t border) {
    kryon_fillRoundRect(x, y, w, h, 5, bg);
    kryon_drawRoundRect(x, y, w, h, 5, border);
    kryon_setTextColor(C_WHITE, bg);
    kryon_drawString(lbl, x + 10, y + ((h - 14) >> 1), 2);
}

static void drawSolidCube(float cx, float cy, float cz, float scale, float rx, float ry, float rz, float camZ) {
    (void)camZ;
    kryon_drawCube3D(cx, cy, cz, scale * 2.0f, rx, ry, rz, 0x07FF);
}

static void runMathBench(void) {
    kryon_fillScreen(C_BLACK);
    drawHeader("1/5: FastMath FPU");
    kryon_setTextColor(C_WHITE, C_BLACK);
    kryon_drawString("Running 50,000 trig/sqrt...", 10, 50, 2);

    uint32_t start = kryon_millis();
    volatile float sum = 0.0f;
    for (int32_t i = 0; i < 50000; i++) {
        float x = (float)i * 0.01f;
        sum += (kryon_mathSin(x) * kryon_mathCos(x)) + kryon_mathSqrt((float)i);
        if ((i & 4095) == 4095) kryon_delay(0);
    }
    (void)sum;

    uint32_t dur = kryon_millis() - start;
    if (dur == 0) dur = 1;
    scoreMath = 1000000u / dur;

    char line[40], num[16];
    kryon_fillScreen(C_BLACK);
    drawHeader("1/5: FastMath FPU");
    kryon_setTextColor(C_WHITE, C_BLACK);
    line[0] = '\0'; append_str(line, "Time: "); uint_to_str(dur, num); append_str(line, num); append_str(line, "ms");
    kryon_drawString(line, 10, 80, 2);
    line[0] = '\0'; append_str(line, "Score: "); uint_to_str(scoreMath, num); append_str(line, num);
    kryon_drawString(line, 10, 104, 2);
    kryon_delay(800);
}

static void run2DBench(void) {
    kryon_fillScreen(C_BLACK);
    drawHeader("2/5: 2D DMA Fill");
    uint32_t start = kryon_millis();
    for (int32_t i = 0; i < 2000; i++) {
        int32_t x = (int32_t)kryon_mathRandomRange(0.0f, (float)SW);
        int32_t y = (int32_t)kryon_mathRandomRange(30.0f, (float)SH);
        int32_t w = (int32_t)kryon_mathRandomRange(10.0f, 60.0f);
        int32_t h = (int32_t)kryon_mathRandomRange(10.0f, 60.0f);
        kryon_fillRect(x, y, w, h, (uint32_t)kryon_mathRandomRange(0.0f, 65535.0f));
        if ((i & 255) == 255) kryon_delay(0);
    }
    uint32_t dur = kryon_millis() - start;
    if (dur == 0) dur = 1;
    score2D = 1000000u / dur;

    char line[40], num[16];
    kryon_fillScreen(C_BLACK);
    drawHeader("2/5: 2D DMA Fill");
    kryon_setTextColor(C_WHITE, C_BLACK);
    line[0] = '\0'; append_str(line, "Time: "); uint_to_str(dur, num); append_str(line, num); append_str(line, "ms");
    kryon_drawString(line, 10, 80, 2);
    line[0] = '\0'; append_str(line, "Score: "); uint_to_str(score2D, num); append_str(line, num);
    kryon_drawString(line, 10, 104, 2);
    kryon_delay(800);
}

static void runSingleCubeBench(void) {
    kryon_fillScreen(C_BLACK);
    drawHeader("3/5: Solid 3D Cube");
    if (!kryon_begin3D(160, 160)) {
        kryon_setTextColor(C_RED, C_BLACK);
        kryon_drawString("begin3D failed!", 10, 60, 2);
        kryon_delay(1200);
        return;
    }
    kryon_enableZBuffer3D(1);
    kryon_setCamera3D(0.0f, 0.0f, -4.0f, 0.0f, 0.0f, 0.0f, 60.0f);
    int32_t dx = (SW - 160) / 2, dy = 38 + (SH - 38 - 160) / 2;

    uint32_t start = kryon_millis();
    float a = 0.0f;
    for (int32_t f = 0; f < 150; f++) {
        kryon_clear3D(0x0841);
        a += 0.08f;
        drawSolidCube(0.0f, 0.0f, 0.0f, 1.0f, a * 0.7f, a, a * 0.35f, -4.0f);
        kryon_end3D(dx, dy);
        kryon_delay(0);
    }
    uint32_t dur = kryon_millis() - start;
    if (dur == 0) dur = 1;
    fpsCube = (1000u * 150u) / dur;
    scoreCube = fpsCube * 150u;

    char line[40], num[16];
    kryon_fillScreen(C_BLACK);
    drawHeader("3/5: Solid 3D Cube");
    kryon_setTextColor(C_WHITE, C_BLACK);
    line[0] = '\0'; append_str(line, "Avg FPS: "); uint_to_str(fpsCube, num); append_str(line, num);
    kryon_drawString(line, 10, 80, 2);
    line[0] = '\0'; append_str(line, "Score: "); uint_to_str(scoreCube, num); append_str(line, num);
    kryon_drawString(line, 10, 104, 2);
    kryon_delay(800);
}

static void runMultiCubeBench(void) {
    kryon_fillScreen(C_BLACK);
    drawHeader("4/5: Multi-Cube (9x)");
    if (!kryon_begin3D(160, 160)) {
        kryon_setTextColor(C_RED, C_BLACK);
        kryon_drawString("begin3D failed!", 10, 60, 2);
        kryon_delay(1200);
        return;
    }
    kryon_setCamera3D(0.0f, 0.0f, -4.8f, 0.0f, 0.0f, 0.0f, 60.0f);
    int32_t dx = (SW - 160) / 2, dy = 38 + (SH - 38 - 160) / 2;

    uint32_t start = kryon_millis();
    float a = 0.0f;
    for (int32_t f = 0; f < 150; f++) {
        kryon_clear3D(0x0841);
        a += 0.10f;
        for (int32_t cx = -1; cx <= 1; cx++) {
            for (int32_t cy = -1; cy <= 1; cy++) {
                drawSolidCube((float)cx * 1.25f, (float)cy * 1.25f, 0.0f, 0.42f,
                              a * 0.7f, a, a * 0.35f, -4.8f);
            }
        }
        kryon_end3D(dx, dy);
        kryon_delay(0);
    }
    uint32_t dur = kryon_millis() - start;
    if (dur == 0) dur = 1;
    fpsMulti = (1000u * 150u) / dur;
    scoreMulti = fpsMulti * 150u;

    char line[40], num[16];
    kryon_fillScreen(C_BLACK);
    drawHeader("4/5: Multi-Cube (9x)");
    kryon_setTextColor(C_WHITE, C_BLACK);
    line[0] = '\0'; append_str(line, "Avg FPS: "); uint_to_str(fpsMulti, num); append_str(line, num);
    kryon_drawString(line, 10, 80, 2);
    line[0] = '\0'; append_str(line, "Score: "); uint_to_str(scoreMulti, num); append_str(line, num);
    kryon_drawString(line, 10, 104, 2);
    kryon_delay(800);
}

// =========================================================================
// 5/5: Complex 3D Scene (Z-Sorted Trefoil Torus Knot + Orbiting Octahedrons)
// =========================================================================
#define KNOT_U 24
#define KNOT_V 8
#define KNOT_TOTAL_V (KNOT_U * KNOT_V)
#define TWO_PI_F 6.2831853f

typedef struct {
    float x0, y0, z0;
    float x1, y1, z1;
    float x2, y2, z2;
    float z;
    uint16_t c;
} Tri3D;

static float g_kX[KNOT_TOTAL_V], g_kY[KNOT_TOTAL_V], g_kZ[KNOT_TOTAL_V];
static float g_rX[KNOT_TOTAL_V], g_rY[KNOT_TOTAL_V], g_rZ[KNOT_TOTAL_V];
static float g_ringR[KNOT_U], g_ringG[KNOT_U], g_ringB[KNOT_U];
static Tri3D g_tris[420];

static const float OCT_VERTS[6][3] = {
    {0.0f, 1.0f, 0.0f}, {1.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 1.0f},
    {-1.0f, 0.0f, 0.0f}, {0.0f, 0.0f, -1.0f}, {0.0f, -1.0f, 0.0f}
};

static const uint8_t OCT_FACES[8][3] = {
    {0, 1, 2}, {0, 2, 3}, {0, 3, 4}, {0, 4, 1},
    {5, 2, 1}, {5, 3, 2}, {5, 4, 3}, {5, 1, 4}
};

static void sortTrisBackToFront(Tri3D* arr, int left, int right) {
    int i = left, j = right;
    float pivot = arr[(left + right) >> 1].z;
    while (i <= j) {
        while (arr[i].z > pivot) i++;
        while (arr[j].z < pivot) j--;
        if (i <= j) {
            Tri3D tmp = arr[i];
            arr[i] = arr[j];
            arr[j] = tmp;
            i++;
            j--;
        }
    }
    if (left < j) sortTrisBackToFront(arr, left, j);
    if (i < right) sortTrisBackToFront(arr, i, right);
}

static void runComplex3DBench(void) {
    kryon_fillScreen(C_BLACK);
    drawHeader("5/5: Complex 3D Scene");
    if (!kryon_begin3D(180, 180)) {
        kryon_setTextColor(C_RED, C_BLACK);
        kryon_drawString("begin3D failed!", 10, 60, 2);
        kryon_delay(1200);
        return;
    }
    float camZ = -5.6f;
    kryon_setCamera3D(0.0f, 0.0f, camZ, 0.0f, 0.0f, 0.0f, 58.0f);
    int32_t dx = (SW - 180) / 2;
    int32_t dy = 34 + (SH - 34 - 180) / 2;

    float prevNx = 0.0f, prevNy = 0.0f, prevNz = 1.0f;
    for (int i = 0; i < KNOT_U; i++) {
        float u = ((float)i / (float)KNOT_U) * TWO_PI_F;
        float u2 = u + 0.02f;
        float cx = 0.50f * (kryon_mathSin(u) + 2.0f * kryon_mathSin(2.0f * u));
        float cy = 0.50f * (kryon_mathCos(u) - 2.0f * kryon_mathCos(2.0f * u));
        float cz = -0.78f * kryon_mathSin(3.0f * u);

        float tx = 0.50f * (kryon_mathSin(u2) + 2.0f * kryon_mathSin(2.0f * u2)) - cx;
        float ty = 0.50f * (kryon_mathCos(u2) - 2.0f * kryon_mathCos(2.0f * u2)) - cy;
        float tz = -0.78f * kryon_mathSin(3.0f * u2) - cz;
        float tLen = kryon_mathSqrt(tx * tx + ty * ty + tz * tz);
        if (tLen == 0.0f) tLen = 1.0f;
        tx /= tLen; ty /= tLen; tz /= tLen;

        float nx, ny, nz;
        if (i == 0) {
            float ax = (tz > 0.9f || tz < -0.9f) ? 1.0f : 0.0f;
            float az = (ax == 1.0f) ? 0.0f : 1.0f;
            nx = ty * az; ny = tz * ax - tx * az; nz = -ty * ax;
        } else {
            float dot = prevNx * tx + prevNy * ty + prevNz * tz;
            nx = prevNx - dot * tx; ny = prevNy - dot * ty; nz = prevNz - dot * tz;
        }
        float nLen = kryon_mathSqrt(nx * nx + ny * ny + nz * nz);
        if (nLen == 0.0f) nLen = 1.0f;
        nx /= nLen; ny /= nLen; nz /= nLen;
        float bx = ty * nz - tz * ny, by = tz * nx - tx * nz, bz = tx * ny - ty * nx;
        prevNx = nx; prevNy = ny; prevNz = nz;

        for (int j = 0; j < KNOT_V; j++) {
            float v = ((float)j / (float)KNOT_V) * TWO_PI_F;
            float cv = kryon_mathCos(v), sv = kryon_mathSin(v);
            int idx = i * KNOT_V + j;
            g_kX[idx] = cx + 0.25f * (cv * nx + sv * bx);
            g_kY[idx] = cy + 0.25f * (cv * ny + sv * by);
            g_kZ[idx] = cz + 0.25f * (cv * nz + sv * bz);
        }
    }

    for (int ri = 0; ri < KNOT_U; ri++) {
        float ang = (float)ri * (TWO_PI_F / (float)KNOT_U);
        g_ringR[ri] = 128.0f + 127.0f * kryon_mathSin(ang);
        g_ringG[ri] = 128.0f + 127.0f * kryon_mathSin(ang + 2.0944f);
        g_ringB[ri] = 128.0f + 127.0f * kryon_mathSin(ang + 4.1888f);
    }

    const float lx = 0.45f, ly = -0.65f, lz = -0.60f;
    uint32_t start = kryon_millis();
    float a = 0.0f;

    for (int32_t f = 0; f < 60; f++) {
        a += 0.08f;
        float crx = kryon_mathCos(a * 0.65f), srx = kryon_mathSin(a * 0.65f);
        float cry = kryon_mathCos(a),         sry = kryon_mathSin(a);

        for (int vi = 0; vi < KNOT_TOTAL_V; vi++) {
            float x = g_kX[vi], y = g_kY[vi], z = g_kZ[vi];
            float y1 = y * crx - z * srx, z1 = y * srx + z * crx;
            g_rX[vi] = x * cry + z1 * sry;
            g_rY[vi] = y1;
            g_rZ[vi] = -x * sry + z1 * cry;
        }

        int triCount = 0;
        for (int ki = 0; ki < KNOT_U; ki++) {
            int kiNext = (ki + 1) % KNOT_U;
            float bR = g_ringR[ki], bG = g_ringG[ki], bB = g_ringB[ki];
            for (int kj = 0; kj < KNOT_V; kj++) {
                int kjNext = (kj + 1) % KNOT_V;
                int i00 = ki * KNOT_V + kj, i10 = kiNext * KNOT_V + kj;
                int i11 = kiNext * KNOT_V + kjNext, i01 = ki * KNOT_V + kjNext;

                float p00x = g_rX[i00], p00y = g_rY[i00], p00z = g_rZ[i00];
                float p10x = g_rX[i10], p10y = g_rY[i10], p10z = g_rZ[i10];
                float p11x = g_rX[i11], p11y = g_rY[i11], p11z = g_rZ[i11];
                float p01x = g_rX[i01], p01y = g_rY[i01], p01z = g_rZ[i01];

                float nx = (p10y - p00y) * (p11z - p00z) - (p10z - p00z) * (p11y - p00y);
                float ny = (p10z - p00z) * (p11x - p00x) - (p10x - p00x) * (p11z - p00z);
                float nz = (p10x - p00x) * (p11y - p00y) - (p10y - p00y) * (p11x - p00x);
                float vrx = -p00x, vry = -p00y, vrz = camZ - p00z;
                if (nx * vrx + ny * vry + nz * vrz <= 0.0f) continue;

                float nLen = kryon_mathSqrt(nx * nx + ny * ny + nz * nz);
                if (nLen < 1e-6f) continue;
                nx /= nLen; ny /= nLen; nz /= nLen;
                float ndotl = nx * lx + ny * ly + nz * lz;
                if (ndotl < 0.0f) ndotl = 0.0f;
                float shade = 0.22f + 0.78f * ndotl;

                int r = (int)(bR * shade), g = (int)(bG * shade), b = (int)(bB * shade);
                if (r > 255) r = 255;
                if (g > 255) g = 255;
                if (b > 255) b = 255;
                uint16_t col = (uint16_t)(((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3));
                float az = (p00z + p10z + p11z + p01z) * 0.25f;

                g_tris[triCount++] = (Tri3D){ p00x, p00y, p00z, p10x, p10y, p10z, p11x, p11y, p11z, az, col };
                g_tris[triCount++] = (Tri3D){ p00x, p00y, p00z, p11x, p11y, p11z, p01x, p01y, p01z, az, col };
            }
        }

        // 3 Orbiting 3D Octahedrons around the knot
        for (int oi = 0; oi < 3; oi++) {
            float oAng = a * 1.4f + (float)oi * 2.0944f;
            float ox = kryon_mathCos(oAng) * 2.15f;
            float oy = kryon_mathSin(oAng * 1.3f) * 0.85f;
            float oz = kryon_mathSin(oAng) * 2.15f;
            float ov[6][3];
            float oc = kryon_mathCos(a * 2.0f), os = kryon_mathSin(a * 2.0f);
            for (int ovi = 0; ovi < 6; ovi++) {
                float vx0 = OCT_VERTS[ovi][0] * 0.36f;
                float vy0 = OCT_VERTS[ovi][1] * 0.36f;
                float vz0 = OCT_VERTS[ovi][2] * 0.36f;
                ov[ovi][0] = ox + vx0 * oc - vz0 * os;
                ov[ovi][1] = oy + vy0;
                ov[ovi][2] = oz + vx0 * os + vz0 * oc;
            }
            for (int ofi = 0; ofi < 8; ofi++) {
                const float* v0 = ov[OCT_FACES[ofi][0]];
                const float* v1 = ov[OCT_FACES[ofi][1]];
                const float* v2 = ov[OCT_FACES[ofi][2]];
                float fnx = (v1[1] - v0[1]) * (v2[2] - v0[2]) - (v1[2] - v0[2]) * (v2[1] - v0[1]);
                float fny = (v1[2] - v0[2]) * (v2[0] - v0[0]) - (v1[0] - v0[0]) * (v2[2] - v0[2]);
                float fnz = (v1[0] - v0[0]) * (v2[1] - v0[1]) - (v1[1] - v0[1]) * (v2[0] - v0[0]);
                if (fnx * (-v0[0]) + fny * (-v0[1]) + fnz * (camZ - v0[2]) <= 0.0f) continue;
                float fl = kryon_mathSqrt(fnx * fnx + fny * fny + fnz * fnz);
                if (fl == 0.0f) fl = 1.0f;
                float fd = (fnx * lx + fny * ly + fnz * lz) / fl;
                if (fd < 0.0f) fd = 0.0f;
                float sh2 = 0.25f + 0.75f * fd;
                int cr = (int)(255.0f * sh2), cg = (int)(210.0f * sh2), cb = (int)(60.0f * sh2);
                uint16_t oCol = (uint16_t)(((cr & 0xF8) << 8) | ((cg & 0xFC) << 3) | (cb >> 3));
                g_tris[triCount++] = (Tri3D){
                    v0[0], v0[1], v0[2], v1[0], v1[1], v1[2], v2[0], v2[1], v2[2],
                    (v0[2] + v1[2] + v2[2]) / 3.0f, oCol
                };
            }
        }

        kryon_clear3D(0x0841);
        for (int ti = 0; ti < triCount; ti++) {
            const Tri3D* tr = &g_tris[ti];
            kryon_fillTriangle3D(tr->x0, tr->y0, tr->z0, tr->x1, tr->y1, tr->z1, tr->x2, tr->y2, tr->z2, tr->c);
        }
        kryon_end3D(dx, dy);
        kryon_delay(0);
    }

    uint32_t dur = kryon_millis() - start;
    if (dur == 0) dur = 1;
    fpsComplex = (1000u * 60u) / dur;
    scoreComplex = fpsComplex * 200u;

    char line[40], num[16];
    kryon_fillScreen(C_BLACK);
    drawHeader("5/5: Complex 3D Scene");
    kryon_setTextColor(C_WHITE, C_BLACK);
    line[0] = '\0'; append_str(line, "Avg FPS: "); uint_to_str(fpsComplex, num); append_str(line, num);
    kryon_drawString(line, 10, 80, 2);
    line[0] = '\0'; append_str(line, "Score: "); uint_to_str(scoreComplex, num); append_str(line, num);
    kryon_drawString(line, 10, 104, 2);
    kryon_delay(800);
}

static void drawMenu(void) {
    kryon_fillScreen(C_BLACK);
    drawHeader("KryonBench 3D (AOT)");

    int32_t bw = SW - 32;
    drawBtn(16, 34,  bw, 24, "RUN ALL BENCHMARKS",       C_BTN_GRN, C_WHITE);
    drawBtn(16, 62,  bw, 22, "1. FastMath FPU",          C_CARD,    C_CYAN);
    drawBtn(16, 88,  bw, 22, "2. 2D DMA Fill",           C_CARD,    C_GREEN);
    drawBtn(16, 114, bw, 22, "3. Solid 3D Cube",         C_CARD,    C_ORANGE);
    drawBtn(16, 140, bw, 22, "4. Multi-Cube (9x)",       C_CARD,    C_RED);
    drawBtn(16, 166, bw, 22, "5. Complex 3D (Knot+Orbs)",C_CARD,    0xF81F);
    drawBtn(16, 194, bw, 26, "VIEW RESULTS",             C_BTN_BLU, C_WHITE);
}

static void drawResults(void) {
    kryon_fillScreen(C_BLACK);
    drawHeader("AOT Benchmark Results");

    uint32_t total = scoreMath + score2D + scoreCube + scoreMulti + scoreComplex;
    char val[32], num[16];

    kryon_setTextColor(C_CYAN, C_BLACK);
    kryon_drawString("FastMath FPU:", 12, 38, 2);
    uint_to_str(scoreMath, val);
    kryon_drawString(val, 168, 38, 2);

    kryon_setTextColor(C_GREEN, C_BLACK);
    kryon_drawString("2D Graphics:", 12, 60, 2);
    uint_to_str(score2D, val);
    kryon_drawString(val, 168, 60, 2);

    kryon_setTextColor(C_ORANGE, C_BLACK);
    kryon_drawString("Solid 3D Cube:", 12, 82, 2);
    val[0] = '\0'; uint_to_str(scoreCube, num); append_str(val, num);
    append_str(val, " ("); uint_to_str(fpsCube, num); append_str(val, num); append_str(val, "fps)");
    kryon_drawString(val, 168, 82, 2);

    kryon_setTextColor(C_RED, C_BLACK);
    kryon_drawString("Multi-Cube 9x:", 12, 104, 2);
    val[0] = '\0'; uint_to_str(scoreMulti, num); append_str(val, num);
    append_str(val, " ("); uint_to_str(fpsMulti, num); append_str(val, num); append_str(val, "fps)");
    kryon_drawString(val, 168, 104, 2);

    kryon_setTextColor(0xF81F, C_BLACK);
    kryon_drawString("Complex 3D:", 12, 126, 2);
    val[0] = '\0'; uint_to_str(scoreComplex, num); append_str(val, num);
    append_str(val, " ("); uint_to_str(fpsComplex, num); append_str(val, num); append_str(val, "fps)");
    kryon_drawString(val, 168, 126, 2);

    kryon_drawFastHLine(12, 152, SW - 24, C_WHITE);

    kryon_setTextColor(C_YELLOW, C_BLACK);
    kryon_drawString("TOTAL SCORE:", 12, 160, 2);
    uint_to_str(total, val);
    kryon_drawString(val, 168, 160, 2);

    drawBtn(16, SH - 38, SW - 32, 28, "BACK TO MENU", C_BTN_BLU, C_WHITE);
}

int main(void) {
    SW = kryon_screenWidth();
    SH = kryon_screenHeight();
    if (SW <= 0) SW = 320;
    if (SH <= 0) SH = 240;

    int32_t uiState = ST_MENU;
    int32_t redraw = 1;
    int32_t wasTouched = 0;

    while (!kryon_shouldExit()) {
        if (redraw) {
            if (uiState == ST_MENU) drawMenu();
            else drawResults();
            redraw = 0;
        }

        int32_t tx = 0, ty = 0;
        int32_t touched = kryon_getTouch(&tx, &ty);
        int32_t tap = (touched && !wasTouched);
        wasTouched = touched;

        if (kryon_kbHasKey()) {
            int32_t k = kryon_kbGetKey();
            if (k == 'q' || k == 'Q' || k == 27) break;
        }

        if (tap) {
            int32_t bw = SW - 32;
            if (uiState == ST_MENU) {
                if (hit(tx, ty, 16, 34, bw, 24)) {
                    runMathBench(); run2DBench(); runSingleCubeBench(); runMultiCubeBench(); runComplex3DBench();
                    uiState = ST_RESULTS; redraw = 1;
                } else if (hit(tx, ty, 16, 62, bw, 22)) {
                    runMathBench(); redraw = 1;
                } else if (hit(tx, ty, 16, 88, bw, 22)) {
                    run2DBench(); redraw = 1;
                } else if (hit(tx, ty, 16, 114, bw, 22)) {
                    runSingleCubeBench(); redraw = 1;
                } else if (hit(tx, ty, 16, 140, bw, 22)) {
                    runMultiCubeBench(); redraw = 1;
                } else if (hit(tx, ty, 16, 166, bw, 22)) {
                    runComplex3DBench(); redraw = 1;
                } else if (hit(tx, ty, 16, 194, bw, 26)) {
                    uiState = ST_RESULTS; redraw = 1;
                }
            } else if (uiState == ST_RESULTS) {
                if (hit(tx, ty, 16, SH - 38, bw, 28)) {
                    uiState = ST_MENU; redraw = 1;
                }
            }
        }
        kryon_delay(20);
    }
    return 0;
}
