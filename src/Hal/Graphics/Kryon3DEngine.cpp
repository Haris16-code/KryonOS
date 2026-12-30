#include "Kryon3DEngine.h"
#include <esp_heap_caps.h>
#include "../../FileSystem/SDCard.h"
#include <LittleFS.h>
#include <PNGdec.h>
#include <math.h>
#include <string.h>

namespace Kryon3D {

static void* psramAlloc(size_t n) {
    if (n == 0) n = 4;
    void* p = heap_caps_malloc(n, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    return p ? p : heap_caps_malloc(n, MALLOC_CAP_8BIT);
}

static void psramFree(void* p) {
    if (p) heap_caps_free(p);
}

static inline uint16_t toSpriteColor(uint16_t col, bool swap) {
    return swap ? (uint16_t)((col >> 8) | (col << 8)) : col;
}

static uint16_t rgb565Blend(uint16_t c, float f) {
    if (f <= 0.0f) return 0;
    if (f >= 1.0f) return c;
    int r = (int)(((c >> 11) & 0x1F) * f);
    int g = (int)(((c >> 5) & 0x3F) * f);
    int b = (int)((c & 0x1F) * f);
    if (r > 31) r = 31;
    if (g > 63) g = 63;
    if (b > 31) b = 31;
    return (uint16_t)((r << 11) | (g << 5) | b);
}

static uint16_t rgb565Lerp(uint16_t a, uint16_t b, float t) {
    if (t <= 0.0f) return a;
    if (t >= 1.0f) return b;
    int ra = (a >> 11) & 0x1F, ga = (a >> 5) & 0x3F, ba = a & 0x1F;
    int rb = (b >> 11) & 0x1F, gb = (b >> 5) & 0x3F, bb = b & 0x1F;
    int r = ra + (int)((rb - ra) * t);
    int g = ga + (int)((gb - ga) * t);
    int bl = ba + (int)((bb - ba) * t);
    return (uint16_t)((r << 11) | (g << 5) | bl);
}

Kryon3DEngine* Kryon3DEngine::s_instance = nullptr;

Kryon3DEngine& Kryon3DEngine::getInstance() {
    if (!s_instance) s_instance = new Kryon3DEngine();
    return *s_instance;
}

void Kryon3DEngine::release() {
    delete s_instance;
    s_instance = nullptr;
}

Kryon3DEngine::Kryon3DEngine()
    : m_sprite(nullptr), m_fb(nullptr), m_w(0), m_h(0),
      m_zbuf(nullptr), m_zbufEnabled(false),
      m_camX(0), m_camY(0), m_camZ(5),
      m_tgtX(0), m_tgtY(0), m_tgtZ(0),
      m_fov(60.0f), m_nearZ(0.1f), m_farZ(200.0f),
      m_fx(0), m_fy(0), m_fz(-1),
      m_rx(1), m_ry(0), m_rz(0),
      m_ux(0), m_uy(1), m_uz(0),
      m_fovScale(150.0f),
      m_lDirX(0.4f), m_lDirY(0.8f), m_lDirZ(0.4f),
      m_lAmb(0.35f), m_lDiff(0.65f), m_shadingMode(0),
      m_fogEnabled(false), m_fogCol(0), m_fogNear(5.0f), m_fogFar(30.0f),
      m_boundTexId(-1), m_transKey(-1) {
    memset(m_pointLights, 0, sizeof(m_pointLights));
    memset(m_textures, 0, sizeof(m_textures));
    memset(m_meshes, 0, sizeof(m_meshes));
    updateCameraBasis();
}

Kryon3DEngine::~Kryon3DEngine() {
    releaseTarget();
    for (int i = 0; i < MAX_TEXTURES; ++i) freeTexture(i);
    for (int i = 0; i < MAX_MESHES; ++i) freeMesh(i);
}

void Kryon3DEngine::setTarget(TFT_eSprite* sprite, int width, int height) {
    bool sizeChanged = (width != m_w || height != m_h);
    m_sprite = sprite;
    m_w = width;
    m_h = height;
    m_fb = sprite ? (uint16_t*)sprite->getPointer() : nullptr;
    if (sizeChanged && m_zbuf) {
        psramFree(m_zbuf);
        m_zbuf = nullptr;
        if (m_zbufEnabled) enableZBuffer(true);
    }
    updateCameraBasis();
}

void Kryon3DEngine::releaseTarget() {
    m_sprite = nullptr;
    m_fb = nullptr;
    if (m_zbuf) {
        psramFree(m_zbuf);
        m_zbuf = nullptr;
    }
    m_w = 0;
    m_h = 0;
}

bool Kryon3DEngine::enableZBuffer(bool enable) {
    m_zbufEnabled = enable;
    if (!enable) {
        if (m_zbuf) { psramFree(m_zbuf); m_zbuf = nullptr; }
        return true;
    }
    if (m_w <= 0 || m_h <= 0) return true;
    if (!m_zbuf) {
        m_zbuf = (uint16_t*)psramAlloc((size_t)m_w * (size_t)m_h * sizeof(uint16_t));
        if (!m_zbuf) {
            m_zbufEnabled = false;
            return false;
        }
    }
    clearZBuffer();
    return true;
}

void Kryon3DEngine::clearZBuffer() {
    if (m_zbuf && m_w > 0 && m_h > 0) {
        memset(m_zbuf, 0, (size_t)m_w * (size_t)m_h * sizeof(uint16_t));
    }
}

void Kryon3DEngine::setClipPlanes(float nearZ, float farZ) {
    m_nearZ = nearZ > 0.02f ? nearZ : 0.02f;
    m_farZ = farZ > m_nearZ + 1.0f ? farZ : m_nearZ + 1.0f;
}

void Kryon3DEngine::setCamera(float px, float py, float pz, float tx, float ty, float tz, float fov) {
    m_camX = px; m_camY = py; m_camZ = pz;
    m_tgtX = tx; m_tgtY = ty; m_tgtZ = tz;
    m_fov = (fov > 5.0f && fov < 170.0f) ? fov : 60.0f;
    updateCameraBasis();
}

void Kryon3DEngine::updateCameraBasis() {
    float fx = m_tgtX - m_camX, fy = m_tgtY - m_camY, fz = m_tgtZ - m_camZ;
    float fl = sqrtf(fx * fx + fy * fy + fz * fz);
    if (fl < 1e-5f) { fx = 0; fy = 0; fz = -1; fl = 1; }
    m_fx = fx / fl; m_fy = fy / fl; m_fz = fz / fl;

    // Right = normalize(forward x up(0,1,0)) = (-fz, 0, fx)
    float rx = -m_fz, ry = 0.0f, rz = m_fx;
    float rl = sqrtf(rx * rx + rz * rz);
    if (rl < 1e-5f) { m_rx = 1.0f; m_ry = 0.0f; m_rz = 0.0f; }
    else { m_rx = rx / rl; m_ry = 0.0f; m_rz = rz / rl; }

    // Up = right x forward
    m_ux = m_ry * m_fz - m_rz * m_fy;
    m_uy = m_rz * m_fx - m_rx * m_fz;
    m_uz = m_rx * m_fy - m_ry * m_fx;

    float halfRad = (m_fov * 0.5f) * 0.0174532925f;
    float t = tanf(halfRad);
    int h = m_h > 0 ? m_h : 240;
    m_fovScale = (h * 0.5f) / (t > 1e-4f ? t : 0.577f);
}

void Kryon3DEngine::setLight(float dx, float dy, float dz, float ambient, float diffuse) {
    float len = sqrtf(dx * dx + dy * dy + dz * dz);
    if (len > 1e-5f) { dx /= len; dy /= len; dz /= len; }
    else { dx = 0; dy = 1; dz = 0; }
    m_lDirX = dx; m_lDirY = dy; m_lDirZ = dz;
    m_lAmb = ambient;
    m_lDiff = diffuse;
}

void Kryon3DEngine::setFog(bool enable, uint16_t color, float nearZ, float farZ) {
    m_fogEnabled = enable;
    m_fogCol = color;
    m_fogNear = nearZ;
    m_fogFar = farZ > nearZ + 0.1f ? farZ : nearZ + 0.1f;
}

void Kryon3DEngine::setPointLight(int idx, float x, float y, float z, uint16_t color, float radius, float intensity) {
    if (idx < 0 || idx >= 4) return;
    m_pointLights[idx].enabled = (intensity > 0.0f && radius > 0.01f);
    m_pointLights[idx].x = x;
    m_pointLights[idx].y = y;
    m_pointLights[idx].z = z;
    m_pointLights[idx].color = color;
    m_pointLights[idx].radius = radius;
    m_pointLights[idx].intensity = intensity;
}

void Kryon3DEngine::worldToView(float wx, float wy, float wz, float& vx, float& vy, float& vz) const {
    float dx = wx - m_camX, dy = wy - m_camY, dz = wz - m_camZ;
    vx = dx * m_rx + dy * m_ry + dz * m_rz;
    vy = dx * m_ux + dy * m_uy + dz * m_uz;
    vz = dx * m_fx + dy * m_fy + dz * m_fz; // +Z is forward into screen
}

bool Kryon3DEngine::projectView(float vx, float vy, float vz, float& sx, float& sy) const {
    if (vz < m_nearZ) return false;
    float invZ = m_fovScale / vz;
    sx = (m_w * 0.5f) + vx * invZ;
    sy = (m_h * 0.5f) - vy * invZ;
    return true;
}

float Kryon3DEngine::computeShade(float wx, float wy, float wz, float nx, float ny, float nz) const {
    float dot = nx * m_lDirX + ny * m_lDirY + nz * m_lDirZ;
    if (dot < 0.0f) dot = 0.0f;
    float shade = m_lAmb + m_lDiff * dot;

    for (int i = 0; i < 4; ++i) {
        if (!m_pointLights[i].enabled) continue;
        float lx = m_pointLights[i].x - wx;
        float ly = m_pointLights[i].y - wy;
        float lz = m_pointLights[i].z - wz;
        float d2 = lx * lx + ly * ly + lz * lz;
        float r2 = m_pointLights[i].radius * m_pointLights[i].radius;
        if (d2 < r2 && d2 > 1e-5f) {
            float d = sqrtf(d2);
            float ndotl = (nx * lx + ny * ly + nz * lz) / d;
            if (ndotl > 0.0f) {
                float att = 1.0f - (d / m_pointLights[i].radius);
                shade += m_pointLights[i].intensity * att * ndotl;
            }
        }
    }
    if (shade > 1.2f) shade = 1.2f;
    return shade;
}

uint16_t Kryon3DEngine::shadeAndFogColor(uint16_t col, float shade, float depth) const {
    uint16_t out = rgb565Blend(col, shade);
    if (m_fogEnabled && depth > m_fogNear) {
        float t = (depth - m_fogNear) / (m_fogFar - m_fogNear);
        out = rgb565Lerp(out, m_fogCol, t);
    }
    return out;
}

int Kryon3DEngine::clipTriNear(const ViewVert in[3], ViewVert out[4]) const {
    bool inside[3];
    int inCount = 0;
    for (int i = 0; i < 3; ++i) {
        inside[i] = (in[i].vz >= m_nearZ);
        if (inside[i]) inCount++;
    }
    if (inCount == 0) return 0;
    if (inCount == 3) {
        out[0] = in[0]; out[1] = in[1]; out[2] = in[2];
        return 3;
    }
    int nOut = 0;
    for (int i = 0; i < 3; ++i) {
        int j = (i + 1) % 3;
        const ViewVert& a = in[i];
        const ViewVert& b = in[j];
        if (inside[i]) {
            out[nOut++] = a;
            if (!inside[j]) {
                float t = (m_nearZ - a.vz) / (b.vz - a.vz);
                ViewVert c;
                c.vx = a.vx + (b.vx - a.vx) * t;
                c.vy = a.vy + (b.vy - a.vy) * t;
                c.vz = m_nearZ;
                c.u = a.u + (b.u - a.u) * t;
                c.v = a.v + (b.v - a.v) * t;
                c.shade = a.shade + (b.shade - a.shade) * t;
                out[nOut++] = c;
            }
        } else if (inside[j]) {
            float t = (m_nearZ - a.vz) / (b.vz - a.vz);
            ViewVert c;
            c.vx = a.vx + (b.vx - a.vx) * t;
            c.vy = a.vy + (b.vy - a.vy) * t;
            c.vz = m_nearZ;
            c.u = a.u + (b.u - a.u) * t;
            c.v = a.v + (b.v - a.v) * t;
            c.shade = a.shade + (b.shade - a.shade) * t;
            out[nOut++] = c;
        }
    }
    return nOut;
}

void Kryon3DEngine::rasterizeTri(const ViewVert& v0, const ViewVert& v1, const ViewVert& v2,
                                 uint16_t flatColor, const Texture3D* tex, int32_t transKey) {
    if (!m_fb || m_w <= 0 || m_h <= 0) return;
    float sx[3], sy[3], invZ[3], uOverZ[3], vOverZ[3], sOverZ[3];
    const ViewVert* vv[3] = { &v0, &v1, &v2 };
    for (int i = 0; i < 3; ++i) {
        if (!projectView(vv[i]->vx, vv[i]->vy, vv[i]->vz, sx[i], sy[i])) return;
        invZ[i] = 1.0f / vv[i]->vz;
        uOverZ[i] = vv[i]->u * invZ[i];
        vOverZ[i] = vv[i]->v * invZ[i];
        sOverZ[i] = vv[i]->shade * invZ[i];
    }

    // Sort vertices by Y ascending (p0 <= p1 <= p2)
    int idx[3] = { 0, 1, 2 };
    if (sy[idx[0]] > sy[idx[1]]) { int t = idx[0]; idx[0] = idx[1]; idx[1] = t; }
    if (sy[idx[1]] > sy[idx[2]]) { int t = idx[1]; idx[1] = idx[2]; idx[2] = t; }
    if (sy[idx[0]] > sy[idx[1]]) { int t = idx[0]; idx[0] = idx[1]; idx[1] = t; }

    int i0 = idx[0], i1 = idx[1], i2 = idx[2];
    int y0 = (int)ceilf(sy[i0]);
    int y2 = (int)floorf(sy[i2]);
    if (y0 < 0) y0 = 0;
    if (y2 >= m_h) y2 = m_h - 1;
    if (y0 > y2) return;

    float dy02 = sy[i2] - sy[i0];
    if (dy02 < 1e-4f) return;

    bool useZ = (m_zbufEnabled && m_zbuf != nullptr);
    bool swap = (m_sprite && !m_sprite->getSwapBytes());
    bool fastFlat = (!tex && m_shadingMode == 0 && !m_fogEnabled);
    uint16_t preCol = fastFlat ? toSpriteColor(rgb565Blend(flatColor, vv[0]->shade), swap) : 0;
    float izScale = 65535.0f * m_nearZ * 65536.0f; // 16.16 fixed-point scale for iz -> uint16_t (larger = closer)

    for (int y = y0; y <= y2; ++y) {
        float yf = (float)y;
        float t02 = (yf - sy[i0]) / dy02;
        float xa = sx[i0] + (sx[i2] - sx[i0]) * t02;
        float iza = invZ[i0] + (invZ[i2] - invZ[i0]) * t02;
        float uza = uOverZ[i0] + (uOverZ[i2] - uOverZ[i0]) * t02;
        float vza = vOverZ[i0] + (vOverZ[i2] - vOverZ[i0]) * t02;
        float sza = sOverZ[i0] + (sOverZ[i2] - sOverZ[i0]) * t02;

        float xb, izb, uzb, vzb, szb;
        if (yf < sy[i1]) {
            float dy01 = sy[i1] - sy[i0];
            float t01 = (dy01 > 1e-4f) ? ((yf - sy[i0]) / dy01) : 0.0f;
            xb  = sx[i0] + (sx[i1] - sx[i0]) * t01;
            izb = invZ[i0] + (invZ[i1] - invZ[i0]) * t01;
            uzb = uOverZ[i0] + (uOverZ[i1] - uOverZ[i0]) * t01;
            vzb = vOverZ[i0] + (vOverZ[i1] - vOverZ[i0]) * t01;
            szb = sOverZ[i0] + (sOverZ[i1] - sOverZ[i0]) * t01;
        } else {
            float dy12 = sy[i2] - sy[i1];
            float t12 = (dy12 > 1e-4f) ? ((yf - sy[i1]) / dy12) : 0.0f;
            xb  = sx[i1] + (sx[i2] - sx[i1]) * t12;
            izb = invZ[i1] + (invZ[i2] - invZ[i1]) * t12;
            uzb = uOverZ[i1] + (uOverZ[i2] - uOverZ[i1]) * t12;
            vzb = vOverZ[i1] + (vOverZ[i2] - vOverZ[i1]) * t12;
            szb = sOverZ[i1] + (sOverZ[i2] - sOverZ[i1]) * t12;
        }

        if (xa > xb) {
            float tf;
            tf = xa; xa = xb; xb = tf;
            tf = iza; iza = izb; izb = tf;
            tf = uza; uza = uzb; uzb = tf;
            tf = vza; vza = vzb; vzb = tf;
            tf = sza; sza = szb; szb = tf;
        }

        int xStart = (int)ceilf(xa);
        int xEnd   = (int)floorf(xb);
        if (xStart < 0) xStart = 0;
        if (xEnd >= m_w) xEnd = m_w - 1;
        if (xStart > xEnd) continue;

        float span = xb - xa;
        float invSpan = (span > 1e-4f) ? (1.0f / span) : 0.0f;
        float diz = (izb - iza) * invSpan;
        float duz = (uzb - uza) * invSpan;
        float dvz = (vzb - vza) * invSpan;
        float dsz = (szb - sza) * invSpan;

        float pre = (float)xStart - xa;
        float iz = iza + diz * pre;
        float uz = uza + duz * pre;
        float vz = vza + dvz * pre;
        float sz = sza + dsz * pre;

        uint16_t* rowFb = &m_fb[y * m_w];
        uint16_t* rowZb = useZ ? &m_zbuf[y * m_w] : nullptr;

        if (fastFlat) {
            if (!useZ) {
                for (int x = xStart; x <= xEnd; ++x) rowFb[x] = preCol;
            } else {
                int32_t izFix = (int32_t)(iz * izScale);
                int32_t dizFix = (int32_t)(diz * izScale);
                for (int x = xStart; x <= xEnd; ++x) {
                    uint16_t z16 = (uint16_t)((uint32_t)izFix >> 16);
                    if (z16 > rowZb[x]) {
                        rowFb[x] = preCol;
                        rowZb[x] = z16;
                    }
                    izFix += dizFix;
                }
            }
        } else {
            int32_t izFix = (int32_t)(iz * izScale);
            int32_t dizFix = (int32_t)(diz * izScale);
            for (int x = xStart; x <= xEnd; ++x) {
                uint16_t z16 = (uint16_t)((uint32_t)izFix >> 16);
                if (!useZ || z16 > rowZb[x]) {
                    float depth = (iz > 1e-5f) ? (1.0f / iz) : m_farZ;
                    uint16_t col = flatColor;
                    if (tex && tex->pixels) {
                        float u = uz * depth;
                        float v = vz * depth;
                        int tx = (int)(u * tex->width) % tex->width;
                        int ty = (int)(v * tex->height) % tex->height;
                        if (tx < 0) tx += tex->width;
                        if (ty < 0) ty += tex->height;
                        col = tex->pixels[ty * tex->width + tx];
                        if (transKey >= 0 && col == (uint16_t)transKey) {
                            iz += diz; uz += duz; vz += dvz; sz += dsz;
                            izFix += dizFix;
                            continue;
                        }
                    }
                    float sh = (m_shadingMode == 1) ? (sz * depth) : vv[0]->shade;
                    rowFb[x] = toSpriteColor(shadeAndFogColor(col, sh, depth), swap);
                    if (useZ) rowZb[x] = z16;
                }
                iz += diz; uz += duz; vz += dvz; sz += dsz;
                izFix += dizFix;
            }
        }
    }
}

void Kryon3DEngine::drawLine3D(float x0, float y0, float z0, float x1, float y1, float z1, uint16_t color) {
    if (!m_sprite) return;
    float vx0, vy0, vz0, vx1, vy1, vz1;
    worldToView(x0, y0, z0, vx0, vy0, vz0);
    worldToView(x1, y1, z1, vx1, vy1, vz1);
    if (vz0 < m_nearZ && vz1 < m_nearZ) return;
    if (vz0 < m_nearZ) {
        float t = (m_nearZ - vz0) / (vz1 - vz0);
        vx0 += (vx1 - vx0) * t; vy0 += (vy1 - vy0) * t; vz0 = m_nearZ;
    } else if (vz1 < m_nearZ) {
        float t = (m_nearZ - vz1) / (vz0 - vz1);
        vx1 += (vx0 - vx1) * t; vy1 += (vy0 - vy1) * t; vz1 = m_nearZ;
    }
    float sx0, sy0, sx1, sy1;
    if (projectView(vx0, vy0, vz0, sx0, sy0) && projectView(vx1, vy1, vz1, sx1, sy1)) {
        m_sprite->drawLine((int)sx0, (int)sy0, (int)sx1, (int)sy1, color);
    }
}

void Kryon3DEngine::drawTriangle3D(float x0, float y0, float z0, float x1, float y1, float z1,
                                   float x2, float y2, float z2, uint16_t color) {
    drawLine3D(x0, y0, z0, x1, y1, z1, color);
    drawLine3D(x1, y1, z1, x2, y2, z2, color);
    drawLine3D(x2, y2, z2, x0, y0, z0, color);
}

void Kryon3DEngine::fillTriangle3D(float x0, float y0, float z0, float x1, float y1, float z1,
                                   float x2, float y2, float z2, uint16_t color) {
    float ux = x1 - x0, uy = y1 - y0, uz = z1 - z0;
    float wx = x2 - x0, wy = y2 - y0, wz = z2 - z0;
    float nx = uy * wz - uz * wy;
    float ny = uz * wx - ux * wz;
    float nz = ux * wy - uy * wx;
    float nl = sqrtf(nx * nx + ny * ny + nz * nz);
    if (nl > 1e-6f) { nx /= nl; ny /= nl; nz /= nl; }
    float sh = computeShade((x0 + x1 + x2) / 3.0f, (y0 + y1 + y2) / 3.0f, (z0 + z1 + z2) / 3.0f, nx, ny, nz);

    ViewVert in[3], out[4];
    worldToView(x0, y0, z0, in[0].vx, in[0].vy, in[0].vz); in[0].u = 0; in[0].v = 0; in[0].shade = sh;
    worldToView(x1, y1, z1, in[1].vx, in[1].vy, in[1].vz); in[1].u = 0; in[1].v = 0; in[1].shade = sh;
    worldToView(x2, y2, z2, in[2].vx, in[2].vy, in[2].vz); in[2].u = 0; in[2].v = 0; in[2].shade = sh;

    int n = clipTriNear(in, out);
    if (n >= 3) rasterizeTri(out[0], out[1], out[2], color, nullptr, -1);
    if (n == 4) rasterizeTri(out[0], out[2], out[3], color, nullptr, -1);
}

void Kryon3DEngine::fillTexturedTriangle3D(float x0, float y0, float z0, float u0, float v0,
                                           float x1, float y1, float z1, float u1, float v1,
                                           float x2, float y2, float z2, float u2, float v2) {
    const Texture3D* tex = (m_boundTexId >= 0 && m_boundTexId < MAX_TEXTURES && m_textures[m_boundTexId].used)
                           ? &m_textures[m_boundTexId] : nullptr;
    float ux = x1 - x0, uy = y1 - y0, uz = z1 - z0;
    float wx = x2 - x0, wy = y2 - y0, wz = z2 - z0;
    float nx = uy * wz - uz * wy;
    float ny = uz * wx - ux * wz;
    float nz = ux * wy - uy * wx;
    float nl = sqrtf(nx * nx + ny * ny + nz * nz);
    if (nl > 1e-6f) { nx /= nl; ny /= nl; nz /= nl; }

    ViewVert in[3], out[4];
    worldToView(x0, y0, z0, in[0].vx, in[0].vy, in[0].vz); in[0].u = u0; in[0].v = v0;
    worldToView(x1, y1, z1, in[1].vx, in[1].vy, in[1].vz); in[1].u = u1; in[1].v = v1;
    worldToView(x2, y2, z2, in[2].vx, in[2].vy, in[2].vz); in[2].u = u2; in[2].v = v2;
    if (m_shadingMode == 1) {
        in[0].shade = computeShade(x0, y0, z0, nx, ny, nz);
        in[1].shade = computeShade(x1, y1, z1, nx, ny, nz);
        in[2].shade = computeShade(x2, y2, z2, nx, ny, nz);
    } else {
        float sh = computeShade((x0 + x1 + x2) / 3.0f, (y0 + y1 + y2) / 3.0f, (z0 + z1 + z2) / 3.0f, nx, ny, nz);
        in[0].shade = in[1].shade = in[2].shade = sh;
    }

    int n = clipTriNear(in, out);
    if (n >= 3) rasterizeTri(out[0], out[1], out[2], 0xFFFF, tex, m_transKey);
    if (n == 4) rasterizeTri(out[0], out[2], out[3], 0xFFFF, tex, m_transKey);
}

static void rotXYZ(float& x, float& y, float& z, float rx, float ry, float rz) {
    if (rx != 0.0f) {
        float c = cosf(rx), s = sinf(rx), ny = y * c - z * s, nz = y * s + z * c;
        y = ny; z = nz;
    }
    if (ry != 0.0f) {
        float c = cosf(ry), s = sinf(ry), nx = x * c + z * s, nz = -x * s + z * c;
        x = nx; z = nz;
    }
    if (rz != 0.0f) {
        float c = cosf(rz), s = sinf(rz), nx = x * c - y * s, ny = x * s + y * c;
        x = nx; y = ny;
    }
}

void Kryon3DEngine::drawCube3D(float cx, float cy, float cz, float sx, float sy, float sz,
                               float rx, float ry, float rz, uint16_t color, uint8_t faceMask) {
    float hx = sx * 0.5f, hy = sy * 0.5f, hz = sz * 0.5f;
    float v[8][3] = {
        {-hx,-hy,-hz}, { hx,-hy,-hz}, { hx, hy,-hz}, {-hx, hy,-hz},
        {-hx,-hy, hz}, { hx,-hy, hz}, { hx, hy, hz}, {-hx, hy, hz}
    };
    for (int i = 0; i < 8; ++i) {
        rotXYZ(v[i][0], v[i][1], v[i][2], rx, ry, rz);
        v[i][0] += cx; v[i][1] += cy; v[i][2] += cz;
    }
    static const int faces[6][4] = {
        {0,3,2,1}, {5,6,7,4}, {4,7,3,0}, {1,2,6,5}, {3,7,6,2}, {4,0,1,5}
    };
    for (int f = 0; f < 6; ++f) {
        if (!(faceMask & (1 << f))) continue;
        const int* q = faces[f];
        const float* p0 = v[q[0]], *p1 = v[q[1]], *p2 = v[q[2]];
        float ax = p1[0] - p0[0], ay = p1[1] - p0[1], az = p1[2] - p0[2];
        float bx = p2[0] - p0[0], by = p2[1] - p0[1], bz = p2[2] - p0[2];
        float nx = ay * bz - az * by, ny = az * bx - ax * bz, nz = ax * by - ay * bx;
        if (nx * (m_camX - p0[0]) + ny * (m_camY - p0[1]) + nz * (m_camZ - p0[2]) <= 0.0f) continue;
        fillTriangle3D(p0[0],p0[1],p0[2], p1[0],p1[1],p1[2], p2[0],p2[1],p2[2], color);
        fillTriangle3D(p0[0],p0[1],p0[2], p2[0],p2[1],p2[2], v[q[3]][0],v[q[3]][1],v[q[3]][2], color);
    }
}

void Kryon3DEngine::drawTexturedCube3D(float cx, float cy, float cz, float sx, float sy, float sz,
                                       float rx, float ry, float rz, int texId, uint8_t faceMask) {
    int prevTex = m_boundTexId;
    m_boundTexId = texId;
    float hx = sx * 0.5f, hy = sy * 0.5f, hz = sz * 0.5f;
    float v[8][3] = {
        {-hx,-hy,-hz}, { hx,-hy,-hz}, { hx, hy,-hz}, {-hx, hy,-hz},
        {-hx,-hy, hz}, { hx,-hy, hz}, { hx, hy, hz}, {-hx, hy, hz}
    };
    for (int i = 0; i < 8; ++i) {
        rotXYZ(v[i][0], v[i][1], v[i][2], rx, ry, rz);
        v[i][0] += cx; v[i][1] += cy; v[i][2] += cz;
    }
    static const int faces[6][4] = {
        {0,3,2,1}, {5,6,7,4}, {4,7,3,0}, {1,2,6,5}, {3,7,6,2}, {4,0,1,5}
    };
    for (int f = 0; f < 6; ++f) {
        if (!(faceMask & (1 << f))) continue;
        const int* q = faces[f];
        const float* p0 = v[q[0]], *p1 = v[q[1]], *p2 = v[q[2]];
        float ax = p1[0] - p0[0], ay = p1[1] - p0[1], az = p1[2] - p0[2];
        float bx = p2[0] - p0[0], by = p2[1] - p0[1], bz = p2[2] - p0[2];
        float nx = ay * bz - az * by, ny = az * bx - ax * bz, nz = ax * by - ay * bx;
        if (nx * (m_camX - p0[0]) + ny * (m_camY - p0[1]) + nz * (m_camZ - p0[2]) <= 0.0f) continue;
        fillTexturedTriangle3D(p0[0],p0[1],p0[2], 0,1,
                               p1[0],p1[1],p1[2], 1,1,
                               p2[0],p2[1],p2[2], 1,0);
        fillTexturedTriangle3D(p0[0],p0[1],p0[2], 0,1,
                               p2[0],p2[1],p2[2], 1,0,
                               v[q[3]][0],v[q[3]][1],v[q[3]][2], 0,0);
    }
    m_boundTexId = prevTex;
}

void Kryon3DEngine::drawBillboard3D(float x, float y, float z, float radius, uint16_t color) {
    if (!m_sprite) return;
    float vx, vy, vz, sx, sy;
    worldToView(x, y, z, vx, vy, vz);
    if (!projectView(vx, vy, vz, sx, sy)) return;
    int r = (int)((radius * m_fovScale) / vz);
    if (r < 1) r = 1;
    m_sprite->fillCircle((int)sx, (int)sy, r, shadeAndFogColor(color, 1.0f, vz));
}

#include <new>

// PNGdec callback context (allocated on-demand in PSRAM so zero Internal DRAM is consumed at boot)
static PNG* s_png = nullptr;
static uint16_t* s_pngDst = nullptr;
static int s_pngW = 0;
static int s_pngLineCb(PNGDRAW* pDraw) {
    if (!s_png || !s_pngDst) return 0;
    // ESP32-S3 PIE SIMD (s3_rgb565) requires 16-byte aligned pDest and rounds count up to 8 pixels
    alignas(16) uint16_t lineBuf[520];
    int w = pDraw->iWidth;
    if (w <= 0 || w > 512) return 0;
    s_png->getLineAsRGB565(pDraw, lineBuf, PNG_RGB565_LITTLE_ENDIAN, 0xFFFFFFFF);
    memcpy(&s_pngDst[pDraw->y * s_pngW], lineBuf, (size_t)w * sizeof(uint16_t));
    return 1;
}

int Kryon3DEngine::loadTexture(const char* path) {
    if (!path || !path[0]) return -1;
    File f = (SD_CARD.cardType() != CARD_NONE && strncmp(path, "/sd/", 4) == 0)
             ? SD_CARD.open(path + 3, "r") : LittleFS.open(path, "r");
    if (!f && SD_CARD.cardType() != CARD_NONE) f = SD_CARD.open(path, "r");
    if (!f) return -1;

    size_t sz = f.size();
    if (sz == 0 || sz > 512 * 1024) { f.close(); return -1; }
    uint8_t* raw = (uint8_t*)psramAlloc(sz);
    if (!raw) { f.close(); return -1; }
    f.read(raw, sz);
    f.close();

    int id = -1;
    if (sz >= 8 && raw[0] == 0x89 && raw[1] == 'P' && raw[2] == 'N' && raw[3] == 'G') {
        void* pngMem = psramAlloc(sizeof(PNG));
        if (pngMem) {
            s_png = new (pngMem) PNG();
            if (s_png->openRAM(raw, (int)sz, s_pngLineCb) == PNG_SUCCESS) {
                int w = s_png->getWidth();
                int h = s_png->getHeight();
                if (w > 0 && h > 0 && w <= 512 && h <= 512) {
                    // +32B pad prevents PNGdec ESP32-S3 SIMD (s3_rgb565) tail overruns on unaligned widths
                    uint16_t* px = (uint16_t*)psramAlloc((size_t)w * (size_t)h * 2u + 32u);
                    if (px) {
                        s_pngDst = px; s_pngW = w;
                        s_png->decode(nullptr, 0);
                        s_pngDst = nullptr;
                        id = createTexture(w, h, px);
                        psramFree(px);
                    }
                }
                s_png->close();
            }
            s_png->~PNG();
            s_png = nullptr;
            psramFree(pngMem);
        }
    }
    psramFree(raw);
    return id;
}

int Kryon3DEngine::createTexture(int w, int h, const uint16_t* rgb565) {
    if (w <= 0 || h <= 0 || !rgb565) return -1;
    for (int i = 0; i < MAX_TEXTURES; ++i) {
        if (!m_textures[i].used) {
            size_t bytes = (size_t)w * (size_t)h * sizeof(uint16_t);
            uint16_t* px = (uint16_t*)psramAlloc(bytes);
            if (!px) return -1;
            memcpy(px, rgb565, bytes);
            m_textures[i].used = true;
            m_textures[i].width = w;
            m_textures[i].height = h;
            m_textures[i].pixels = px;
            return i;
        }
    }
    return -1;
}

void Kryon3DEngine::freeTexture(int texId) {
    if (texId < 0 || texId >= MAX_TEXTURES || !m_textures[texId].used) return;
    psramFree(m_textures[texId].pixels);
    m_textures[texId].pixels = nullptr;
    m_textures[texId].used = false;
    if (m_boundTexId == texId) m_boundTexId = -1;
}

void Kryon3DEngine::bindTexture(int texId, int32_t transparentKey) {
    m_boundTexId = (texId >= 0 && texId < MAX_TEXTURES && m_textures[texId].used) ? texId : -1;
    m_transKey = transparentKey;
}

int Kryon3DEngine::createMesh(const float* verts, int vertCount, const float* uvs,
                              const uint16_t* indices, int idxCount, int frameCount) {
    if (!verts || vertCount <= 0 || !indices || idxCount < 3 || frameCount <= 0) return -1;
    for (int i = 0; i < MAX_MESHES; ++i) {
        if (!m_meshes[i].used) {
            size_t vBytes = (size_t)frameCount * (size_t)vertCount * 3u * sizeof(float);
            size_t iBytes = (size_t)idxCount * sizeof(uint16_t);
            float* vBuf = (float*)psramAlloc(vBytes);
            uint16_t* iBuf = (uint16_t*)psramAlloc(iBytes);
            float* uBuf = uvs ? (float*)psramAlloc((size_t)vertCount * 2u * sizeof(float)) : nullptr;
            if (!vBuf || !iBuf || (uvs && !uBuf)) {
                psramFree(vBuf); psramFree(iBuf); psramFree(uBuf);
                return -1;
            }
            memcpy(vBuf, verts, vBytes);
            memcpy(iBuf, indices, iBytes);
            if (uBuf) memcpy(uBuf, uvs, (size_t)vertCount * 2u * sizeof(float));
            m_meshes[i].used = true;
            m_meshes[i].vertCount = vertCount;
            m_meshes[i].idxCount = idxCount;
            m_meshes[i].frameCount = frameCount;
            m_meshes[i].verts = vBuf;
            m_meshes[i].uvs = uBuf;
            m_meshes[i].indices = iBuf;
            return i;
        }
    }
    return -1;
}

void Kryon3DEngine::drawModel(int meshId, float x, float y, float z, float rx, float ry, float rz,
                              float scale, int texId, int frameA, int frameB, float lerp) {
    if (meshId < 0 || meshId >= MAX_MESHES || !m_meshes[meshId].used) return;
    const Mesh3D& m = m_meshes[meshId];
    if (frameA < 0) frameA = 0;
    if (frameA >= m.frameCount) frameA = m.frameCount - 1;
    if (frameB < 0) frameB = frameA;
    if (frameB >= m.frameCount) frameB = m.frameCount - 1;
    if (lerp < 0.0f) lerp = 0.0f;
    if (lerp > 1.0f) lerp = 1.0f;

    const float* fa = m.verts + (size_t)frameA * (size_t)m.vertCount * 3u;
    const float* fb = m.verts + (size_t)frameB * (size_t)m.vertCount * 3u;
    int prevTex = m_boundTexId;
    if (texId >= 0) m_boundTexId = texId;

    for (int t = 0; t + 2 < m.idxCount; t += 3) {
        uint16_t i0 = m.indices[t], i1 = m.indices[t + 1], i2 = m.indices[t + 2];
        if (i0 >= m.vertCount || i1 >= m.vertCount || i2 >= m.vertCount) continue;

        float p[3][3];
        uint16_t ii[3] = { i0, i1, i2 };
        for (int k = 0; k < 3; ++k) {
            int vi = ii[k] * 3;
            float vx = (fa[vi]     + (fb[vi]     - fa[vi])     * lerp) * scale;
            float vy = (fa[vi + 1] + (fb[vi + 1] - fa[vi + 1]) * lerp) * scale;
            float vz = (fa[vi + 2] + (fb[vi + 2] - fa[vi + 2]) * lerp) * scale;
            rotXYZ(vx, vy, vz, rx, ry, rz);
            p[k][0] = vx + x; p[k][1] = vy + y; p[k][2] = vz + z;
        }
        if (texId >= 0 && m.uvs) {
            fillTexturedTriangle3D(p[0][0], p[0][1], p[0][2], m.uvs[i0*2], m.uvs[i0*2+1],
                                   p[1][0], p[1][1], p[1][2], m.uvs[i1*2], m.uvs[i1*2+1],
                                   p[2][0], p[2][1], p[2][2], m.uvs[i2*2], m.uvs[i2*2+1]);
        } else {
            fillTriangle3D(p[0][0], p[0][1], p[0][2],
                           p[1][0], p[1][1], p[1][2],
                           p[2][0], p[2][1], p[2][2], 0xFFFF);
        }
    }
    m_boundTexId = prevTex;
}

void Kryon3DEngine::freeMesh(int meshId) {
    if (meshId < 0 || meshId >= MAX_MESHES || !m_meshes[meshId].used) return;
    psramFree(m_meshes[meshId].verts);
    psramFree(m_meshes[meshId].uvs);
    psramFree(m_meshes[meshId].indices);
    memset(&m_meshes[meshId], 0, sizeof(Mesh3D));
}

void Kryon3DEngine::drawSkyGradient(uint16_t topCol, uint16_t midCol, uint16_t botCol) {
    if (!m_fb || m_w <= 0 || m_h <= 0) return;
    bool swap = (m_sprite && !m_sprite->getSwapBytes());
    int half = m_h / 2;
    for (int y = 0; y < m_h; ++y) {
        uint16_t col = (y < half)
                       ? rgb565Lerp(topCol, midCol, (float)y / (float)(half > 0 ? half : 1))
                       : rgb565Lerp(midCol, botCol, (float)(y - half) / (float)(m_h - half > 0 ? m_h - half : 1));
        col = toSpriteColor(col, swap);
        uint16_t* row = &m_fb[y * m_w];
        for (int x = 0; x < m_w; ++x) row[x] = col;
    }
}

void Kryon3DEngine::drawSkybox(int texId) {
    if (!m_fb || m_w <= 0 || m_h <= 0 || texId < 0 || texId >= MAX_TEXTURES || !m_textures[texId].used) return;
    bool swap = (m_sprite && !m_sprite->getSwapBytes());
    const Texture3D& tex = m_textures[texId];
    float yaw = atan2f(m_fx, -m_fz); // [-pi, pi]
    float uOff = (yaw / 6.2831853f) + 0.5f;
    for (int y = 0; y < m_h; ++y) {
        int ty = (y * tex.height) / m_h;
        const uint16_t* trow = &tex.pixels[ty * tex.width];
        uint16_t* row = &m_fb[y * m_w];
        for (int x = 0; x < m_w; ++x) {
            float u = uOff + ((float)x / (float)m_w) * 0.25f;
            int tx = ((int)(u * tex.width)) % tex.width;
            if (tx < 0) tx += tex.width;
            row[x] = toSpriteColor(trow[tx], swap);
        }
    }
}

float Kryon3DEngine::raycastAABB(float ox, float oy, float oz, float dx, float dy, float dz,
                                 float minX, float minY, float minZ, float maxX, float maxY, float maxZ) {
    float tmin = 0.0f, tmax = m_farZ;
    float o[3] = { ox, oy, oz }, d[3] = { dx, dy, dz };
    float bmin[3] = { minX, minY, minZ }, bmax[3] = { maxX, maxY, maxZ };
    for (int i = 0; i < 3; ++i) {
        if (fabsf(d[i]) < 1e-6f) {
            if (o[i] < bmin[i] || o[i] > bmax[i]) return -1.0f;
        } else {
            float invD = 1.0f / d[i];
            float t1 = (bmin[i] - o[i]) * invD;
            float t2 = (bmax[i] - o[i]) * invD;
            if (t1 > t2) { float tmp = t1; t1 = t2; t2 = tmp; }
            if (t1 > tmin) tmin = t1;
            if (t2 < tmax) tmax = t2;
            if (tmin > tmax) return -1.0f;
        }
    }
    return tmin;
}

} // namespace Kryon3D
