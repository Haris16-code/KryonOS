#include "kryon_j2me_port.h"
#include <esp_heap_caps.h>
#include "../../../FileSystem/SDCard.h"
#include "../../../Hal/Graphics/DisplayLock.h"
#include <LittleFS.h>
#include <string.h>
#include <stdio.h>

extern "C" {
void* kryon_j2me_psram_malloc(size_t n) {
    if (n == 0) n = 1;
    void* p = heap_caps_malloc(n, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    return p ? p : heap_caps_malloc(n, MALLOC_CAP_8BIT);
}
void* kryon_j2me_psram_calloc(size_t count, size_t size) {
    size_t tot = count * size;
    if (tot == 0) tot = 1;
    void* p = heap_caps_calloc(1, tot, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    return p ? p : heap_caps_calloc(1, tot, MALLOC_CAP_8BIT);
}
void* kryon_j2me_psram_realloc(void* ptr, size_t n) {
    void* p = heap_caps_realloc(ptr, n, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    return p ? p : heap_caps_realloc(ptr, n, MALLOC_CAP_8BIT);
}
void kryon_j2me_psram_free(void* ptr) {
    if (ptr) heap_caps_free(ptr);
}
}

namespace KryonEmu {

struct J2meRmsFile {
    char path[128];
    uint8_t* buf;
    nj_u4 cap;
    nj_u4 size;
    bool dirty;
};

static void q_push(KryonJ2meContext* ctx, const nj_event* ev) {
    if (!ctx || !ctx->qMux) return;
    if (xSemaphoreTake(ctx->qMux, pdMS_TO_TICKS(10)) == pdTRUE) {
        int next = (ctx->qt + 1) & 63;
        if (next != ctx->qh) {
            ctx->queue[ctx->qt] = *ev;
            ctx->qt = next;
        }
        xSemaphoreGive(ctx->qMux);
    }
}

static void q_push_key(KryonJ2meContext* ctx, nj_u1 type, nj_u1 key) {
    nj_event ev;
    memset(&ev, 0, sizeof(ev));
    ev.type = type;
    ev.key = key;
    q_push(ctx, &ev);
}

static void compute_disp_rect(KryonJ2meContext* ctx) {
    int vw = ctx->vpW > 0 ? ctx->vpW : 320;
    int vh = ctx->vpH > 0 ? ctx->vpH : 240;
    int dw = vw;
    int dh = vh;

    if (ctx->scaleMode == SCALE_ASPECT) {
        // Fit fbW x fbH inside vw x vh preserving aspect ratio
        if (ctx->fbW * vh > ctx->fbH * vw) {
            dw = vw;
            dh = (ctx->fbH * vw) / (ctx->fbW > 0 ? ctx->fbW : 1);
        } else {
            dh = vh;
            dw = (ctx->fbW * vh) / (ctx->fbH > 0 ? ctx->fbH : 1);
        }
    } else if (ctx->scaleMode == SCALE_NEAREST || ctx->scaleMode == SCALE_INTEGER) {
        if (ctx->fbW <= vw && ctx->fbH <= vh) {
            dw = ctx->fbW;
            dh = ctx->fbH;
        } else {
            // Fit aspect if larger than viewport
            if (ctx->fbW * vh > ctx->fbH * vw) {
                dw = vw;
                dh = (ctx->fbH * vw) / (ctx->fbW > 0 ? ctx->fbW : 1);
            } else {
                dh = vh;
                dw = (ctx->fbW * vh) / (ctx->fbH > 0 ? ctx->fbH : 1);
            }
        }
    }
    if (dw < 1) dw = 1;
    if (dh < 1) dh = 1;
    if (dw > 320) dw = 320;
    if (dh > 240) dh = 240;

    ctx->dispW = dw;
    ctx->dispH = dh;
    ctx->dispX = ctx->vpX + (vw - dw) / 2;
    ctx->dispY = ctx->vpY + (vh - dh) / 2;
}

static nj_u4 j2me_millis(void* ud) {
    (void)ud;
    return (nj_u4)millis();
}

static void* j2me_alloc(void* ud, nj_size n) {
    (void)ud;
    if (n == 0) n = 16;
    size_t total = (size_t)n + 16u + sizeof(void*);
    void* raw = heap_caps_malloc(total, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!raw) raw = heap_caps_malloc(total, MALLOC_CAP_8BIT);
    if (!raw) return nullptr;
    uintptr_t aligned = ((uintptr_t)raw + sizeof(void*) + 15u) & ~(uintptr_t)15u;
    ((void**)aligned)[-1] = raw;
    return (void*)aligned;
}

static void j2me_free(void* ud, void* p) {
    (void)ud;
    if (!p) return;
    void* raw = ((void**)p)[-1];
    heap_caps_free(raw);
}

static void j2me_idle(void* ud) {
    KryonJ2meContext* ctx = (KryonJ2meContext*)ud;
    if (!ctx) return;
    while (*ctx->statePtr == EMU_STATE_PAUSED && !ctx->stopReq) {
        vTaskDelay(pdMS_TO_TICKS(15));
    }
    vTaskDelay(pdMS_TO_TICKS(1));
}

static void j2me_sleep_ms(void* ud, nj_u4 ms) {
    KryonJ2meContext* ctx = (KryonJ2meContext*)ud;
    if (!ctx) return;
    if (ctx->stopReq) return;
    nj_u4 rem = ms;
    while (rem > 0 && !ctx->stopReq) {
        if (*ctx->statePtr == EMU_STATE_PAUSED) {
            vTaskDelay(pdMS_TO_TICKS(15));
            continue;
        }
        nj_u4 chunk = rem > 20 ? 20 : rem;
        vTaskDelay(pdMS_TO_TICKS(chunk));
        rem -= chunk;
    }
}

static int j2me_display_init(void* ud, int* w, int* h, int* stride, void** pixels) {
    KryonJ2meContext* ctx = (KryonJ2meContext*)ud;
    *w = ctx->fbW;
    *h = ctx->fbH;
    *stride = ctx->fbW * 2;
    *pixels = ctx->fb;
    compute_disp_rect(ctx);
    if (ctx->tft && DisplayLock::takeForGame(1000)) {
        ctx->tft->fillRect(ctx->vpX, ctx->vpY, ctx->vpW, ctx->vpH, TFT_BLACK);
        DisplayLock::giveFromGame();
    }
    return NJ_PIXFMT_RGB565;
}

static void j2me_display_present(void* ud, int rx, int ry, int rw, int rh) {
    KryonJ2meContext* ctx = (KryonJ2meContext*)ud;
    if (!ctx || !ctx->tft || !ctx->fb || !ctx->stripBuf || ctx->stopReq) return;
    if (*ctx->statePtr == EMU_STATE_PAUSED) return;
    if (!DisplayLock::takeForGame()) return;

    compute_disp_rect(ctx);
    (void)rx; (void)ry; (void)rw; (void)rh;

    const int dstW = ctx->dispW;
    const int dstH = ctx->dispH;
    const int startX = ctx->dispX;
    const int startY = ctx->dispY;
    const int STRIP_LINES = 16;
    const uint32_t stepXFixed = ((uint32_t)ctx->fbW << 16) / (uint32_t)dstW;

    bool oldSwap = ctx->tft->getSwapBytes();
    ctx->tft->setSwapBytes(true);

    for (int stripY = 0; stripY < dstH; stripY += STRIP_LINES) {
        int lines = (stripY + STRIP_LINES <= dstH) ? STRIP_LINES : (dstH - stripY);
        int prevSrcY = -1;
        for (int sy = 0; sy < lines; ++sy) {
            int dy = stripY + sy;
            int srcY = (dy * ctx->fbH) / dstH;
            uint16_t* dstRow = &ctx->stripBuf[sy * dstW];
            if (srcY == prevSrcY && sy > 0) {
                memcpy(dstRow, &ctx->stripBuf[(sy - 1) * dstW], dstW * sizeof(uint16_t));
                continue;
            }
            prevSrcY = srcY;
            const uint16_t* srcRow = &ctx->fb[srcY * ctx->fbW];
            if (dstW == ctx->fbW) {
                memcpy(dstRow, srcRow, dstW * sizeof(uint16_t));
            } else {
                uint32_t sxFixed = 0;
                for (int dx = 0; dx < dstW; ++dx) {
                    dstRow[dx] = srcRow[sxFixed >> 16];
                    sxFixed += stepXFixed;
                }
            }
        }
        ctx->tft->pushImage(startX, startY + stripY, dstW, lines, ctx->stripBuf);
    }

    ctx->tft->setSwapBytes(oldSwap);
    DisplayLock::giveFromGame();
}

static void sync_joypad_events(KryonJ2meContext* ctx) {
    if (!ctx->joypadMaskPtr) return;
    uint16_t cur = *ctx->joypadMaskPtr;
    uint16_t diff = cur ^ ctx->prevJoyMask;
    if (!diff) return;

    struct BtnMap { uint16_t mask; uint8_t key; };
    static const BtnMap map[] = {
        { EMU_BTN_UP,     NJ_KEY_UP },
        { EMU_BTN_DOWN,   NJ_KEY_DOWN },
        { EMU_BTN_LEFT,   NJ_KEY_LEFT },
        { EMU_BTN_RIGHT,  NJ_KEY_RIGHT },
        { EMU_BTN_A,      NJ_KEY_FIRE },
        { EMU_BTN_B,      NJ_KEY_SOFT_RIGHT },
        { EMU_BTN_SELECT, NJ_KEY_SOFT_LEFT },
        { EMU_BTN_START,  NJ_KEY_FIRE },
        { EMU_BTN_X,      NJ_KEY_1 },
        { EMU_BTN_Y,      NJ_KEY_3 },
        { EMU_BTN_L,      NJ_KEY_7 },
        { EMU_BTN_R,      NJ_KEY_9 },
    };
    for (size_t i = 0; i < sizeof(map) / sizeof(map[0]); ++i) {
        if (diff & map[i].mask) {
            bool down = (cur & map[i].mask) != 0;
            q_push_key(ctx, down ? NJ_EV_KEY_DOWN : NJ_EV_KEY_UP, map[i].key);
        }
    }
    ctx->prevJoyMask = cur;
}

static int j2me_input_poll(void* ud, nj_event* ev) {
    KryonJ2meContext* ctx = (KryonJ2meContext*)ud;
    if (!ctx) return 0;

    if (ctx->stopReq) {
        memset(ev, 0, sizeof(*ev));
        ev->type = NJ_EV_QUIT;
        return 1;
    }

    sync_joypad_events(ctx);

    int got = 0;
    if (ctx->qMux && xSemaphoreTake(ctx->qMux, pdMS_TO_TICKS(5)) == pdTRUE) {
        if (ctx->qh != ctx->qt) {
            *ev = ctx->queue[ctx->qh];
            ctx->qh = (ctx->qh + 1) & 63;
            got = 1;
        }
        xSemaphoreGive(ctx->qMux);
    }
    return got;
}

static void build_rms_path(const char* name, char* out, size_t maxLen, bool* useSd) {
    *useSd = (SD_CARD.cardType() != CARD_NONE);
    snprintf(out, maxLen, *useSd ? "/emu/j2me/rms/" : "/j2me_rms/");
    size_t p = strlen(out);
    for (size_t i = 0; name && name[i] && p < maxLen - 1; ++i) {
        char c = name[i];
        if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
            (c >= '0' && c <= '9') || c == '.' || c == '_' || c == '-') {
            out[p++] = c;
        } else {
            out[p++] = '_';
        }
    }
    out[p] = '\0';
}

static int j2me_file_open(void* ud, const char* name, const char* mode, nj_file* out) {
    (void)ud;
    char path[128];
    bool useSd = false;
    build_rms_path(name, path, sizeof(path), &useSd);
    fs::FS& fs = useSd ? (fs::FS&)SD : (fs::FS&)LittleFS;

    if (useSd && !SD_CARD.exists("/emu/j2me/rms")) {
        SD_CARD.mkdir("/emu");
        SD_CARD.mkdir("/emu/j2me");
        SD_CARD.mkdir("/emu/j2me/rms");
    } else if (!useSd && !LittleFS.exists("/j2me_rms")) {
        LittleFS.mkdir("/j2me_rms");
    }

    bool isWrite = (mode && (mode[0] == 'w' || mode[0] == 'a'));
    bool exists = fs.exists(path);
    if (!isWrite && !exists) return NJ_ERR;

    J2meRmsFile* rf = (J2meRmsFile*)j2me_alloc(nullptr, sizeof(J2meRmsFile));
    if (!rf) return NJ_ERR;
    memset(rf, 0, sizeof(J2meRmsFile));
    strncpy(rf->path, path, sizeof(rf->path) - 1);
    rf->cap = 65536;
    rf->buf = (uint8_t*)j2me_alloc(nullptr, rf->cap);
    if (!rf->buf) { j2me_free(nullptr, rf); return NJ_ERR; }

    if (exists && (!mode || mode[0] != 'w')) {
        File f = fs.open(path, "r");
        if (f) {
            size_t r = f.read(rf->buf, rf->cap);
            rf->size = (nj_u4)r;
            f.close();
        }
    }
    out->handle = rf;
    out->size = rf->size;
    out->pos = (mode && mode[0] == 'a') ? rf->size : 0;
    return NJ_OK;
}

static nj_s4 j2me_file_read(void* ud, nj_file* f, void* buf, nj_u4 n) {
    (void)ud;
    J2meRmsFile* rf = (J2meRmsFile*)f->handle;
    if (!rf || f->pos >= rf->size) return 0;
    nj_u4 avail = rf->size - f->pos;
    if (n > avail) n = avail;
    memcpy(buf, rf->buf + f->pos, n);
    f->pos += n;
    return (nj_s4)n;
}

static nj_s4 j2me_file_write(void* ud, nj_file* f, const void* buf, nj_u4 n) {
    (void)ud;
    J2meRmsFile* rf = (J2meRmsFile*)f->handle;
    if (!rf || f->pos + n > rf->cap) return -1;
    memcpy(rf->buf + f->pos, buf, n);
    f->pos += n;
    if (f->pos > rf->size) rf->size = f->pos;
    rf->dirty = true;
    return (nj_s4)n;
}

static int j2me_file_seek(void* ud, nj_file* f, nj_u4 pos) {
    (void)ud;
    J2meRmsFile* rf = (J2meRmsFile*)f->handle;
    if (!rf || pos > rf->size) return NJ_ERR;
    f->pos = pos;
    return NJ_OK;
}

static void j2me_file_close(void* ud, nj_file* f) {
    (void)ud;
    J2meRmsFile* rf = (J2meRmsFile*)f->handle;
    if (!rf) return;
    if (rf->dirty) {
        bool useSd = (SD_CARD.cardType() != CARD_NONE);
        fs::FS& fs = useSd ? (fs::FS&)SD : (fs::FS&)LittleFS;
        File file = fs.open(rf->path, "w");
        if (file) {
            file.write(rf->buf, rf->size);
            file.close();
        }
    }
    j2me_free(nullptr, rf->buf);
    j2me_free(nullptr, rf);
    f->handle = nullptr;
}

static int j2me_file_remove(void* ud, const char* name) {
    (void)ud;
    char path[128];
    bool useSd = false;
    build_rms_path(name, path, sizeof(path), &useSd);
    fs::FS& fs = useSd ? (fs::FS&)SD : (fs::FS&)LittleFS;
    return fs.remove(path) ? NJ_OK : NJ_ERR;
}

static int j2me_file_exists(void* ud, const char* name) {
    (void)ud;
    char path[128];
    bool useSd = false;
    build_rms_path(name, path, sizeof(path), &useSd);
    fs::FS& fs = useSd ? (fs::FS&)SD : (fs::FS&)LittleFS;
    return fs.exists(path) ? 1 : 0;
}

static void j2me_log(void* ud, int level, const char* msg) {
    (void)ud;
    if (level <= 1 && msg) {
        Serial.printf("[KryonJ2ME] %s\n", msg);
    }
}

void kryon_j2me_init_ctx(KryonJ2meContext* ctx, TFT_eSPI* tft, uint16_t* stripBuf,
                         int fbW, int fbH, volatile EmuState* statePtr,
                         volatile uint16_t* joypadMaskPtr) {
    memset(ctx, 0, sizeof(*ctx));
    ctx->tft = tft;
    ctx->stripBuf = stripBuf;
    ctx->fbW = fbW > 0 ? fbW : 240;
    ctx->fbH = fbH > 0 ? fbH : 320;
    ctx->vpX = 0; ctx->vpY = 0; ctx->vpW = 320; ctx->vpH = 240;
    ctx->scaleMode = SCALE_ASPECT;
    ctx->brightness = 100;
    ctx->statePtr = statePtr;
    ctx->joypadMaskPtr = joypadMaskPtr;
    ctx->volume = 80;
    ctx->qMux = xSemaphoreCreateMutex();
    ctx->fb = (uint16_t*)j2me_alloc(nullptr, (size_t)ctx->fbW * (size_t)ctx->fbH * 2u);
    if (ctx->fb) memset(ctx->fb, 0, (size_t)ctx->fbW * (size_t)ctx->fbH * 2u);
    compute_disp_rect(ctx);
}

void kryon_j2me_free_ctx(KryonJ2meContext* ctx) {
    if (!ctx) return;
    if (ctx->fb) {
        j2me_free(nullptr, ctx->fb);
        ctx->fb = nullptr;
    }
    if (ctx->qMux) {
        vSemaphoreDelete(ctx->qMux);
        ctx->qMux = nullptr;
    }
}

void kryon_j2me_push_key(KryonJ2meContext* ctx, uint8_t njKey, bool pressed) {
    if (!ctx) return;
    q_push_key(ctx, pressed ? NJ_EV_KEY_DOWN : NJ_EV_KEY_UP, njKey);
}

void kryon_j2me_push_pointer(KryonJ2meContext* ctx, int screenX, int screenY, bool pressed) {
    if (!ctx || ctx->dispW <= 0 || ctx->dispH <= 0) return;
    int lx = ((screenX - ctx->dispX) * ctx->fbW) / ctx->dispW;
    int ly = ((screenY - ctx->dispY) * ctx->fbH) / ctx->dispH;
    if (lx < 0) lx = 0;
    if (lx >= ctx->fbW) lx = ctx->fbW - 1;
    if (ly < 0) ly = 0;
    if (ly >= ctx->fbH) ly = ctx->fbH - 1;

    nj_event ev;
    memset(&ev, 0, sizeof(ev));
    if (pressed && !ctx->wasPointerDown) {
        ev.type = NJ_EV_POINTER_DOWN;
        ctx->wasPointerDown = true;
    } else if (pressed && ctx->wasPointerDown) {
        ev.type = NJ_EV_POINTER_MOVE;
    } else if (!pressed && ctx->wasPointerDown) {
        ev.type = NJ_EV_POINTER_UP;
        ctx->wasPointerDown = false;
    } else {
        return;
    }
    ev.x = (nj_s2)lx;
    ev.y = (nj_s2)ly;
    q_push(ctx, &ev);
}

int kryon_j2me_run(KryonJ2meContext* ctx, const uint8_t* jarData, size_t jarSize, const char* rmsDir) {
    if (!ctx || !ctx->fb || !jarData || jarSize == 0) return -1;

    nj_port port;
    memset(&port, 0, sizeof(port));
    port.name = "kryon_emu";
    port.ud = ctx;
    port.user = ctx;
    port.rms_dir = rmsDir;
    port.millis = j2me_millis;
    port.display_init = j2me_display_init;
    port.display_present = j2me_display_present;
    port.input_poll = j2me_input_poll;
    port.alloc = j2me_alloc;
    port.free = j2me_free;
    port.idle = j2me_idle;
    port.sleep_ms = j2me_sleep_ms;
    port.file_open = j2me_file_open;
    port.file_read = j2me_file_read;
    port.file_write = j2me_file_write;
    port.file_seek = j2me_file_seek;
    port.file_close = j2me_file_close;
    port.file_remove = j2me_file_remove;
    port.file_exists = j2me_file_exists;
    port.log = j2me_log;

    nj_run_opts opts;
    memset(&opts, 0, sizeof(opts));
    opts.jar_data = jarData;
    opts.jar_size = (nj_u4)jarSize;

    size_t largestPsram = heap_caps_get_largest_free_block(MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    size_t heapBytes = NJ_MAX_HEAP;
    if (largestPsram > 1024u * 1024u) {
        size_t avail = largestPsram - 768u * 1024u;
        if (avail > 3670016u) avail = 3670016u; // cap at 3.5 MB
        heapBytes = avail & ~(size_t)15u;
    }
    Serial.printf("[KryonJ2ME] Allocating Java heap=%u KB (largest PSRAM=%u KB)\n",
                  (unsigned)(heapBytes / 1024u), (unsigned)(largestPsram / 1024u));
    opts.heap_bytes = (nj_size)heapBytes;

    return nj_run(&port, &opts);
}

} // namespace KryonEmu
