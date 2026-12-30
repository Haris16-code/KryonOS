#include "WAMRBindings.h"
#include "../../BindingBridge.h"
#include "../../../Hal/Graphics/DisplayLock.h"
#include "../../../Hal/Graphics/ImageRenderer.h"
#include "../../../Hal/Graphics/Kryon3DEngine.h"
#include "../../../Kernel/Services/NotificationManager.h"
#include <esp_heap_caps.h>
#include <math.h>
#include <vector>
#include <algorithm>

static TFT_eSprite* s_wamrSprite = nullptr;
static bool s_wamrUseSprite = false;

// Kryon3D State for WAMR (backed by shared Kryon3DEngine + Core-0 pipelined SPI push)
static TFT_eSprite* s_3dSprite = nullptr;
static int s_3dW = 0, s_3dH = 0;
static uint16_t* s_3dBackBuf = nullptr;
static size_t s_3dBackBufBytes = 0;
static volatile bool s_3dPushBusy = false;
static volatile int32_t s_3dPushX = 0, s_3dPushY = 0;
static TaskHandle_t s_3dPushTask = nullptr;

static void waitWamr3dIdle() {
    DisplayLock::holdForApp();
    int guard = 500;
    while (s_3dPushBusy && guard-- > 0) {
        vTaskDelay(pdMS_TO_TICKS(1));
    }
}

void WAMRBindings::waitForDisplay() {
    waitWamr3dIdle();
}

static void wamr3dPushTaskFn(void* param) {
    (void)param;
    while (true) {
        ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
        TFT_eSPI* tft = WAMRBindings::getTFT();
        if (tft && s_3dBackBuf && s_3dW > 0 && s_3dH > 0) {
            bool oldSwap = tft->getSwapBytes();
            tft->setSwapBytes(false);
            tft->startWrite();
            tft->pushImage(s_3dPushX, s_3dPushY, s_3dW, s_3dH, s_3dBackBuf);
            tft->endWrite();
            tft->setSwapBytes(oldSwap);
        }
        s_3dPushBusy = false;
    }
}

TFT_eSprite* WAMRBindings::getActiveSprite() {
    return (s_wamrUseSprite && s_wamrSprite) ? s_wamrSprite : nullptr;
}

void wamr_display_cleanup() {
    waitWamr3dIdle();
    Kryon3D::Kryon3DEngine::getInstance().releaseTarget();
    s_wamrUseSprite = false;
    ImageRenderer::setTargetSprite(nullptr);
    if (s_wamrSprite) {
        s_wamrSprite->deleteSprite();
        delete s_wamrSprite;
        s_wamrSprite = nullptr;
    }
    if (s_3dSprite) {
        s_3dSprite->deleteSprite();
        delete s_3dSprite;
        s_3dSprite = nullptr;
    }
    if (s_3dBackBuf) {
        heap_caps_free(s_3dBackBuf);
        s_3dBackBuf = nullptr;
        s_3dBackBufBytes = 0;
    }
    s_3dW = 0;
    s_3dH = 0;
}

// Helper: draw to active sprite or TFT (waiting for Core-0 3D SPI push to finish before touching TFT). "top" is the first
// row: near the top of the screen it is also drawn into the shadow sprite, so that it comes back after a notification.
#define DRAW_TARGET(top, fn_spr, fn_tft) do { \
    if (s_wamrUseSprite && s_wamrSprite) { s_wamrSprite->fn_spr; } \
    else if (WAMRBindings::getTFT()) { \
        waitWamr3dIdle(); \
        WAMRBindings::getTFT()->fn_tft; \
        if (TFT_eSprite* shadow = NotificationManager::shadowFrom(top)) shadow->fn_spr; \
    } \
} while(0)

// ============================================================================
// Sprites (Double Buffering)
// ============================================================================
static int32_t w_createSprite(wasm_exec_env_t env, int32_t w, int32_t h) {
    (void)env;
    TFT_eSPI* tft = WAMRBindings::getTFT();
    if (!tft || w <= 0 || h <= 0) return 0;

    if (s_wamrSprite) {
        s_wamrSprite->deleteSprite();
        delete s_wamrSprite;
        s_wamrSprite = nullptr;
    }
    s_wamrSprite = new TFT_eSprite(tft);
    void* ptr = nullptr;
    if (psramFound() || ESP.getMaxAllocHeap() > (uint32_t)(w * h * 2 + 10000)) {
        s_wamrSprite->setColorDepth(16);
        ptr = s_wamrSprite->createSprite(w, h);
    }
    if (!ptr) {
        s_wamrSprite->setColorDepth(8);
        ptr = s_wamrSprite->createSprite(w, h);
    }
    if (!ptr) {
        Serial.printf("[WAMRDisplay] createSprite(%d, %d) FAILED!\n", (int)w, (int)h);
        delete s_wamrSprite;
        s_wamrSprite = nullptr;
        return 0;
    }
    Serial.printf("[WAMRDisplay] createSprite(%d, %d) OK (depth=%d)\n", (int)w, (int)h, (int)s_wamrSprite->getColorDepth());
    s_wamrSprite->fillSprite(0);
    return 1;
}

static void w_deleteSprite(wasm_exec_env_t env) {
    (void)env;
    s_wamrUseSprite = false;
    ImageRenderer::setTargetSprite(nullptr);
    if (s_wamrSprite) {
        s_wamrSprite->deleteSprite();
        delete s_wamrSprite;
        s_wamrSprite = nullptr;
    }
}

static void w_bindSprite(wasm_exec_env_t env, int32_t enable) {
    (void)env;
    s_wamrUseSprite = (enable != 0) && (s_wamrSprite != nullptr);
    ImageRenderer::setTargetSprite(s_wamrUseSprite ? s_wamrSprite : nullptr);
}

static void w_pushSprite(wasm_exec_env_t env, int32_t x, int32_t y) {
    (void)env;
    TFT_eSPI* tft = WAMRBindings::getTFT();
    if (s_wamrSprite && tft) {
        waitWamr3dIdle();
        NotificationManager::compositeAndPush(tft, s_wamrSprite, x, y);
    }
}

// ============================================================================
// Drawing Primitives & Text
// ============================================================================
static void w_fillScreen(wasm_exec_env_t env, uint32_t c) { (void)env; DRAW_TARGET(0, fillSprite((uint16_t)c), fillScreen((uint16_t)c)); }
static void w_fillRect(wasm_exec_env_t env, int32_t x, int32_t y, int32_t w, int32_t h, uint32_t c) { (void)env; limitCoordinates(x, y, w, h); DRAW_TARGET(y, fillRect(x, y, w, h, (uint16_t)c), fillRect(x, y, w, h, (uint16_t)c)); }
static void w_drawRect(wasm_exec_env_t env, int32_t x, int32_t y, int32_t w, int32_t h, uint32_t c) { (void)env; limitCoordinates(x, y, w, h); DRAW_TARGET(y, drawRect(x, y, w, h, (uint16_t)c), drawRect(x, y, w, h, (uint16_t)c)); }
static void w_drawFastVLine(wasm_exec_env_t env, int32_t x, int32_t y, int32_t h, uint32_t c) { (void)env; limitCoordinates(x, y, h); DRAW_TARGET(y, drawFastVLine(x, y, h, (uint16_t)c), drawFastVLine(x, y, h, (uint16_t)c)); }
static void w_drawFastHLine(wasm_exec_env_t env, int32_t x, int32_t y, int32_t w, uint32_t c) { (void)env; limitCoordinates(x, y, w); DRAW_TARGET(y, drawFastHLine(x, y, w, (uint16_t)c), drawFastHLine(x, y, w, (uint16_t)c)); }
static void w_drawLine(wasm_exec_env_t env, int32_t x0, int32_t y0, int32_t x1, int32_t y1, uint32_t c) { (void)env; limitCoordinates(x0, y0, x1, y1); DRAW_TARGET(min(y0, y1), drawLine(x0, y0, x1, y1, (uint16_t)c), drawLine(x0, y0, x1, y1, (uint16_t)c)); }
static void w_drawPixel(wasm_exec_env_t env, int32_t x, int32_t y, uint32_t c) { (void)env; limitCoordinates(x, y); DRAW_TARGET(y, drawPixel(x, y, (uint16_t)c), drawPixel(x, y, (uint16_t)c)); }
static void w_drawCircle(wasm_exec_env_t env, int32_t x, int32_t y, int32_t r, uint32_t c) { (void)env; limitCoordinates(x, y, r); DRAW_TARGET(y - r, drawCircle(x, y, r, (uint16_t)c), drawCircle(x, y, r, (uint16_t)c)); }
static void w_fillCircle(wasm_exec_env_t env, int32_t x, int32_t y, int32_t r, uint32_t c) { (void)env; limitCoordinates(x, y, r); DRAW_TARGET(y - r, fillCircle(x, y, r, (uint16_t)c), fillCircle(x, y, r, (uint16_t)c)); }
static void w_drawTriangle(wasm_exec_env_t env, int32_t x0, int32_t y0, int32_t x1, int32_t y1, int32_t x2, int32_t y2, uint32_t c) { (void)env; limitCoordinates(x0, y0, x1, y1, x2, y2); DRAW_TARGET(min(y0, min(y1, y2)), drawTriangle(x0, y0, x1, y1, x2, y2, (uint16_t)c), drawTriangle(x0, y0, x1, y1, x2, y2, (uint16_t)c)); }
static void w_fillTriangle(wasm_exec_env_t env, int32_t x0, int32_t y0, int32_t x1, int32_t y1, int32_t x2, int32_t y2, uint32_t c) { (void)env; limitCoordinates(x0, y0, x1, y1, x2, y2); DRAW_TARGET(min(y0, min(y1, y2)), fillTriangle(x0, y0, x1, y1, x2, y2, (uint16_t)c), fillTriangle(x0, y0, x1, y1, x2, y2, (uint16_t)c)); }
static void w_drawRoundRect(wasm_exec_env_t env, int32_t x, int32_t y, int32_t w, int32_t h, int32_t r, uint32_t c) { (void)env; limitCoordinates(x, y, w, h, r); DRAW_TARGET(y, drawRoundRect(x, y, w, h, r, (uint16_t)c), drawRoundRect(x, y, w, h, r, (uint16_t)c)); }
static void w_fillRoundRect(wasm_exec_env_t env, int32_t x, int32_t y, int32_t w, int32_t h, int32_t r, uint32_t c) { (void)env; limitCoordinates(x, y, w, h, r); DRAW_TARGET(y, fillRoundRect(x, y, w, h, r, (uint16_t)c), fillRoundRect(x, y, w, h, r, (uint16_t)c)); }

static void w_drawString(wasm_exec_env_t env, uint32_t str_off, int32_t x, int32_t y, int32_t font) {
    const char* text = wamr_get_str(env, str_off);
    if (!text) return;
    limitCoordinates(x, y);
    DRAW_TARGET(y, drawString(text, x, y, font), drawString(text, x, y, font));
}
static void w_setTextColor(wasm_exec_env_t env, uint32_t fg, uint32_t bg) { (void)env; DRAW_TARGET(0, setTextColor((uint16_t)fg, (uint16_t)bg), setTextColor((uint16_t)fg, (uint16_t)bg)); }
static void w_setTextSize(wasm_exec_env_t env, int32_t s) { (void)env; DRAW_TARGET(0, setTextSize((uint8_t)s), setTextSize((uint8_t)s)); }

static uint32_t w_color565(wasm_exec_env_t env, int32_t r, int32_t g, int32_t b) {
    (void)env;
    return ((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3);
}
static int32_t w_screenWidth(wasm_exec_env_t env)  { (void)env; return WAMRBindings::getTFT() ? WAMRBindings::getTFT()->width() : 0; }
static int32_t w_screenHeight(wasm_exec_env_t env) { (void)env; return WAMRBindings::getTFT() ? WAMRBindings::getTFT()->height() : 0; }

// ============================================================================
// Images (ImageRenderer with Sandbox Path Check)
// ============================================================================
static int32_t w_drawImage(wasm_exec_env_t env, uint32_t path_off, int32_t x, int32_t y, int32_t scale) {
    const char* raw = wamr_get_str(env, path_off);
    String path;
    if (!raw || !WAMRBindings::checkSandboxPath(raw, path)) return 0;
    return ImageRenderer::drawImage(path.c_str(), x, y, (uint8_t)(scale > 0 ? scale : 1)) ? 1 : 0;
}
static int32_t w_drawPNG(wasm_exec_env_t env, uint32_t path_off, int32_t x, int32_t y, int32_t alpha) {
    const char* raw = wamr_get_str(env, path_off);
    String path;
    if (!raw || !WAMRBindings::checkSandboxPath(raw, path)) return 0;
    return ImageRenderer::drawPNG(path.c_str(), x, y, alpha != 0) ? 1 : 0;
}
static int32_t w_drawJPG(wasm_exec_env_t env, uint32_t path_off, int32_t x, int32_t y, int32_t scale) {
    const char* raw = wamr_get_str(env, path_off);
    String path;
    if (!raw || !WAMRBindings::checkSandboxPath(raw, path)) return 0;
    return ImageRenderer::drawJPG(path.c_str(), x, y, (uint8_t)(scale > 0 ? scale : 1)) ? 1 : 0;
}
static int32_t w_drawBMP(wasm_exec_env_t env, uint32_t path_off, int32_t x, int32_t y) {
    const char* raw = wamr_get_str(env, path_off);
    String path;
    if (!raw || !WAMRBindings::checkSandboxPath(raw, path)) return 0;
    return ImageRenderer::drawBMP(path.c_str(), x, y) ? 1 : 0;
}
static int32_t w_getImageInfo(wasm_exec_env_t env, uint32_t path_off, uint32_t out_w, uint32_t out_h) {
    const char* raw = wamr_get_str(env, path_off);
    String path;
    if (!raw || !WAMRBindings::checkSandboxPath(raw, path)) return 0;
    ImageInfo info;
    if (!ImageRenderer::getImageInfo(path.c_str(), info) || !info.valid) return 0;
    int32_t* pw = (int32_t*)wamr_get_ptr(env, out_w, sizeof(int32_t));
    int32_t* ph = (int32_t*)wamr_get_ptr(env, out_h, sizeof(int32_t));
    if (pw) *pw = info.width;
    if (ph) *ph = info.height;
    return 1;
}

// ============================================================================
// Kryon3D (Lightweight Software 3D Pipeline for WAMR)
// ============================================================================
static int32_t w_3d_begin(wasm_exec_env_t env, int32_t w, int32_t h) {
    (void)env;
    TFT_eSPI* tft = WAMRBindings::getTFT();
    if (!tft || w <= 0 || h <= 0) return 0;
    waitWamr3dIdle();
    if (s_3dSprite) {
        s_3dSprite->deleteSprite();
        delete s_3dSprite;
        s_3dSprite = nullptr;
    }
    if (s_3dBackBuf) {
        heap_caps_free(s_3dBackBuf);
        s_3dBackBuf = nullptr;
        s_3dBackBufBytes = 0;
    }
    s_3dSprite = new TFT_eSprite(tft);
    s_3dSprite->setColorDepth(16);
    if (!s_3dSprite->createSprite(w, h)) {
        delete s_3dSprite;
        s_3dSprite = nullptr;
        return 0;
    }
    s_3dW = w; s_3dH = h;
    size_t need = (size_t)w * (size_t)h * sizeof(uint16_t);
    s_3dBackBuf = (uint16_t*)heap_caps_malloc(need, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (s_3dBackBuf) {
        s_3dBackBufBytes = need;
        if (!s_3dPushTask) {
            xTaskCreatePinnedToCore(wamr3dPushTaskFn, "wamr3dPush", 4096, nullptr, 1, &s_3dPushTask, 0);
        }
    }
    s_3dSprite->fillSprite(0);
    Kryon3D::Kryon3DEngine::getInstance().setTarget(s_3dSprite, w, h);
    return 1;
}

static void w_3d_clear(wasm_exec_env_t env, uint32_t c) {
    (void)env;
    if (s_3dSprite) s_3dSprite->fillSprite((uint16_t)c);
    Kryon3D::Kryon3DEngine::getInstance().clearZBuffer();
}

static void w_3d_end(wasm_exec_env_t env, int32_t x, int32_t y) {
    (void)env;
    TFT_eSPI* tft = WAMRBindings::getTFT();
    if (!s_3dSprite || !tft) return;

    uint16_t* ptr = (uint16_t*)s_3dSprite->getPointer();
    if (s_3dPushTask && s_3dBackBuf && ptr && s_3dBackBufBytes >= (size_t)s_3dW * (size_t)s_3dH * 2u) {
        waitWamr3dIdle();
        memcpy(s_3dBackBuf, ptr, (size_t)s_3dW * (size_t)s_3dH * 2u);
        NotificationManager::compositeInto(s_3dBackBuf, x, y, s_3dW, s_3dH);
        s_3dPushX = x;
        s_3dPushY = y;
        s_3dPushBusy = true;
        xTaskNotifyGive(s_3dPushTask);
        return;
    }

    NotificationManager::compositeAndPush(tft, s_3dSprite, x, y);
}

static void w_3d_setCamera(wasm_exec_env_t env, float px, float py, float pz, float tx, float ty, float tz, float fov) {
    (void)env;
    Kryon3D::Kryon3DEngine::getInstance().setCamera(px, py, pz, tx, ty, tz, fov);
}

static void w_3d_setLight(wasm_exec_env_t env, float dx, float dy, float dz, float amb, float diff) {
    (void)env;
    Kryon3D::Kryon3DEngine::getInstance().setLight(dx, dy, dz, amb, diff);
}

static void w_3d_setFog(wasm_exec_env_t env, int32_t en, uint32_t col, float nearZ, float farZ) {
    (void)env;
    Kryon3D::Kryon3DEngine::getInstance().setFog(en != 0, (uint16_t)col, nearZ, farZ);
}

static void w_3d_drawLine(wasm_exec_env_t env, float x0, float y0, float z0, float x1, float y1, float z1, uint32_t c) {
    (void)env;
    Kryon3D::Kryon3DEngine::getInstance().drawLine3D(x0, y0, z0, x1, y1, z1, (uint16_t)c);
}

static void w_3d_fillTriangle(wasm_exec_env_t env,
                              float x0, float y0, float z0,
                              float x1, float y1, float z1,
                              float x2, float y2, float z2, uint32_t c) {
    (void)env;
    Kryon3D::Kryon3DEngine::getInstance().fillTriangle3D(x0, y0, z0, x1, y1, z1, x2, y2, z2, (uint16_t)c);
}

static void w_3d_drawTriangle(wasm_exec_env_t env,
                              float x0, float y0, float z0,
                              float x1, float y1, float z1,
                              float x2, float y2, float z2, uint32_t c) {
    (void)env;
    Kryon3D::Kryon3DEngine::getInstance().drawTriangle3D(x0, y0, z0, x1, y1, z1, x2, y2, z2, (uint16_t)c);
}

static void w_3d_drawCube(wasm_exec_env_t env, float cx, float cy, float cz, float size, float rx, float ry, float rz, uint32_t c) {
    (void)env;
    Kryon3D::Kryon3DEngine::getInstance().drawCube3D(cx, cy, cz, size, size, size, rx, ry, rz, (uint16_t)c);
}

static void w_3d_drawBillboard(wasm_exec_env_t env, float x, float y, float z, float radius, uint32_t c) {
    (void)env;
    Kryon3D::Kryon3DEngine::getInstance().drawBillboard3D(x, y, z, radius, (uint16_t)c);
}

static int32_t w_3d_enableZBuffer(wasm_exec_env_t env, int32_t en) {
    (void)env; return Kryon3D::Kryon3DEngine::getInstance().enableZBuffer(en != 0) ? 1 : 0;
}
static void w_3d_setClipPlanes(wasm_exec_env_t env, float nearZ, float farZ) {
    (void)env; Kryon3D::Kryon3DEngine::getInstance().setClipPlanes(nearZ, farZ);
}
static int32_t w_3d_loadTexture(wasm_exec_env_t env, uint32_t path_off) {
    const char* raw = wamr_get_str(env, path_off);
    String p;
    if (!raw || !WAMRBindings::checkSandboxPath(raw, p)) return -1;
    return Kryon3D::Kryon3DEngine::getInstance().loadTexture(p.c_str());
}
static int32_t w_3d_createTexture(wasm_exec_env_t env, int32_t w, int32_t h, uint32_t buf_off) {
    if (w <= 0 || h <= 0) return -1;
    const uint16_t* px = (const uint16_t*)wamr_get_ptr(env, buf_off, (uint32_t)w * (uint32_t)h * 2u);
    return px ? Kryon3D::Kryon3DEngine::getInstance().createTexture(w, h, px) : -1;
}
static void w_3d_freeTexture(wasm_exec_env_t env, int32_t id) {
    (void)env; Kryon3D::Kryon3DEngine::getInstance().freeTexture(id);
}
static void w_3d_bindTexture(wasm_exec_env_t env, int32_t id, int32_t transKey) {
    (void)env; Kryon3D::Kryon3DEngine::getInstance().bindTexture(id, transKey);
}
static void w_3d_fillTexTriangle(wasm_exec_env_t env,
                                 float x0, float y0, float z0, float u0, float v0,
                                 float x1, float y1, float z1, float u1, float v1,
                                 float x2, float y2, float z2, float u2, float v2) {
    (void)env;
    Kryon3D::Kryon3DEngine::getInstance().fillTexturedTriangle3D(x0,y0,z0,u0,v0, x1,y1,z1,u1,v1, x2,y2,z2,u2,v2);
}
static void w_3d_drawTexCube(wasm_exec_env_t env, float cx, float cy, float cz,
                             float sx, float sy, float sz, float rx, float ry, float rz,
                             int32_t texId, int32_t faceMask) {
    (void)env;
    Kryon3D::Kryon3DEngine::getInstance().drawTexturedCube3D(cx,cy,cz, sx,sy,sz, rx,ry,rz, texId, (uint8_t)faceMask);
}
static void w_3d_setShadingMode(wasm_exec_env_t env, int32_t mode) {
    (void)env; Kryon3D::Kryon3DEngine::getInstance().setShadingMode(mode);
}
static void w_3d_setPointLight(wasm_exec_env_t env, int32_t idx, float x, float y, float z,
                               uint32_t col, float radius, float intensity) {
    (void)env; Kryon3D::Kryon3DEngine::getInstance().setPointLight(idx, x, y, z, (uint16_t)col, radius, intensity);
}
static int32_t w_3d_createMesh(wasm_exec_env_t env, uint32_t v_off, int32_t vCnt,
                               uint32_t uv_off, uint32_t i_off, int32_t iCnt, int32_t frames) {
    if (vCnt <= 0 || iCnt < 3 || frames <= 0) return -1;
    const float* verts = (const float*)wamr_get_ptr(env, v_off, (uint32_t)frames * (uint32_t)vCnt * 12u);
    const float* uvs = uv_off ? (const float*)wamr_get_ptr(env, uv_off, (uint32_t)vCnt * 8u) : nullptr;
    const uint16_t* idxs = (const uint16_t*)wamr_get_ptr(env, i_off, (uint32_t)iCnt * 2u);
    if (!verts || !idxs) return -1;
    return Kryon3D::Kryon3DEngine::getInstance().createMesh(verts, vCnt, uvs, idxs, iCnt, frames);
}
static void w_3d_drawModel(wasm_exec_env_t env, int32_t meshId, float x, float y, float z,
                           float rx, float ry, float rz, float scale, int32_t texId,
                           int32_t fA, int32_t fB, float lerp) {
    (void)env;
    Kryon3D::Kryon3DEngine::getInstance().drawModel(meshId, x,y,z, rx,ry,rz, scale, texId, fA, fB, lerp);
}
static void w_3d_freeMesh(wasm_exec_env_t env, int32_t id) {
    (void)env; Kryon3D::Kryon3DEngine::getInstance().freeMesh(id);
}
static void w_3d_drawSkybox(wasm_exec_env_t env, int32_t texId) {
    (void)env; Kryon3D::Kryon3DEngine::getInstance().drawSkybox(texId);
}
static void w_3d_drawSkyGradient(wasm_exec_env_t env, uint32_t topC, uint32_t midC, uint32_t botC) {
    (void)env; Kryon3D::Kryon3DEngine::getInstance().drawSkyGradient((uint16_t)topC, (uint16_t)midC, (uint16_t)botC);
}
static float w_3d_raycastAABB(wasm_exec_env_t env, float ox, float oy, float oz, float dx, float dy, float dz,
                              float minX, float minY, float minZ, float maxX, float maxY, float maxZ) {
    (void)env;
    return Kryon3D::Kryon3DEngine::getInstance().raycastAABB(ox,oy,oz, dx,dy,dz, minX,minY,minZ, maxX,maxY,maxZ);
}

static int32_t w_3d_getWidth(wasm_exec_env_t env)  { (void)env; return s_3dW; }
static int32_t w_3d_getHeight(wasm_exec_env_t env) { (void)env; return s_3dH; }

static NativeSymbol g_display_natives[] = {
    // Sprites
    { "createSprite", (void*)w_createSprite, "(ii)i", nullptr },
    { "deleteSprite", (void*)w_deleteSprite, "()",    nullptr },
    { "bindSprite",   (void*)w_bindSprite,   "(i)",   nullptr },
    { "pushSprite",   (void*)w_pushSprite,   "(ii)",  nullptr },
    // Drawing
    { "fillScreen",    (void*)w_fillScreen,    "(i)",        nullptr },
    { "clear",         (void*)w_fillScreen,    "(i)",        nullptr },
    { "fillRect",      (void*)w_fillRect,      "(iiiii)",    nullptr },
    { "drawRect",      (void*)w_drawRect,      "(iiiii)",    nullptr },
    { "drawFastVLine", (void*)w_drawFastVLine, "(iiii)",     nullptr },
    { "drawFastHLine", (void*)w_drawFastHLine, "(iiii)",     nullptr },
    { "drawLine",      (void*)w_drawLine,      "(iiiii)",    nullptr },
    { "drawPixel",     (void*)w_drawPixel,     "(iii)",      nullptr },
    { "drawCircle",    (void*)w_drawCircle,    "(iiii)",     nullptr },
    { "fillCircle",    (void*)w_fillCircle,    "(iiii)",     nullptr },
    { "drawTriangle",  (void*)w_drawTriangle,  "(iiiiiii)",  nullptr },
    { "fillTriangle",  (void*)w_fillTriangle,  "(iiiiiii)",  nullptr },
    { "drawRoundRect", (void*)w_drawRoundRect, "(iiiiii)",   nullptr },
    { "fillRoundRect", (void*)w_fillRoundRect, "(iiiiii)",   nullptr },
    { "drawString",    (void*)w_drawString,    "(iiii)",     nullptr },
    { "setTextColor",  (void*)w_setTextColor,  "(ii)",       nullptr },
    { "setTextSize",   (void*)w_setTextSize,   "(i)",        nullptr },
    { "color565",      (void*)w_color565,      "(iii)i",     nullptr },
    { "screenWidth",   (void*)w_screenWidth,   "()i",        nullptr },
    { "screenHeight",  (void*)w_screenHeight,  "()i",        nullptr },
    // Images
    { "drawImage",    (void*)w_drawImage,    "(iiii)i", nullptr },
    { "drawPNG",      (void*)w_drawPNG,      "(iiii)i", nullptr },
    { "drawJPG",      (void*)w_drawJPG,      "(iiii)i", nullptr },
    { "drawBMP",      (void*)w_drawBMP,      "(iii)i",  nullptr },
    { "getImageInfo", (void*)w_getImageInfo, "(iii)i",  nullptr },
    // Kryon3D
    { "begin3D",        (void*)w_3d_begin,        "(ii)i",         nullptr },
    { "clear3D",        (void*)w_3d_clear,        "(i)",           nullptr },
    { "end3D",          (void*)w_3d_end,          "(ii)",          nullptr },
    { "setCamera3D",    (void*)w_3d_setCamera,    "(fffffff)",     nullptr },
    { "setLight3D",     (void*)w_3d_setLight,     "(fffff)",       nullptr },
    { "setFog3D",       (void*)w_3d_setFog,       "(iiff)",        nullptr },
    { "drawLine3D",      (void*)w_3d_drawLine,      "(ffffffi)",     nullptr },
    { "drawTriangle3D",  (void*)w_3d_drawTriangle,  "(fffffffffi)",  nullptr },
    { "fillTriangle3D",  (void*)w_3d_fillTriangle,  "(fffffffffi)",  nullptr },
    { "drawCube3D",      (void*)w_3d_drawCube,      "(fffffffi)",    nullptr },
    { "drawBillboard3D", (void*)w_3d_drawBillboard, "(ffffi)",       nullptr },
    { "getWidth3D",             (void*)w_3d_getWidth,         "()i",                nullptr },
    { "getHeight3D",            (void*)w_3d_getHeight,        "()i",                nullptr },
    { "enableZBuffer3D",        (void*)w_3d_enableZBuffer,    "(i)i",               nullptr },
    { "setClipPlanes3D",        (void*)w_3d_setClipPlanes,    "(ff)",               nullptr },
    { "loadTexture3D",          (void*)w_3d_loadTexture,      "(i)i",               nullptr },
    { "createTexture3D",        (void*)w_3d_createTexture,    "(iii)i",             nullptr },
    { "freeTexture3D",          (void*)w_3d_freeTexture,      "(i)",                nullptr },
    { "bindTexture3D",          (void*)w_3d_bindTexture,      "(ii)",               nullptr },
    { "fillTexturedTriangle3D", (void*)w_3d_fillTexTriangle,  "(fffffffffffffff)",  nullptr },
    { "drawTexturedCube3D",     (void*)w_3d_drawTexCube,      "(fffffffffii)",      nullptr },
    { "setShadingMode3D",       (void*)w_3d_setShadingMode,   "(i)",                nullptr },
    { "setPointLight3D",        (void*)w_3d_setPointLight,    "(ifffiff)",          nullptr },
    { "createMesh3D",           (void*)w_3d_createMesh,       "(iiiiii)i",          nullptr },
    { "drawModel3D",            (void*)w_3d_drawModel,        "(ifffffffiiif)",     nullptr },
    { "freeMesh3D",             (void*)w_3d_freeMesh,         "(i)",                nullptr },
    { "drawSkybox3D",           (void*)w_3d_drawSkybox,       "(i)",                nullptr },
    { "drawSkyGradient3D",      (void*)w_3d_drawSkyGradient,  "(iii)",              nullptr },
    { "raycastAABB3D",          (void*)w_3d_raycastAABB,      "(ffffffffffff)f",    nullptr },
};

void WAMRBindings::registerDisplaySymbols() {
    wasm_runtime_register_natives("kryon", g_display_natives, sizeof(g_display_natives) / sizeof(NativeSymbol));
}
