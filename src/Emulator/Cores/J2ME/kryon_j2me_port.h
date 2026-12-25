#ifndef KRYON_J2ME_PORT_H
#define KRYON_J2ME_PORT_H

#include <Arduino.h>
#include <TFT_eSPI.h>
#include <stdint.h>
#include <stddef.h>
#include "../../KryonEmuTypes.h"

#ifdef __cplusplus
extern "C" {
#endif
#include "nj2me/nj.h"
#ifdef __cplusplus
}
#endif

namespace KryonEmu {

struct KryonJ2meContext {
    TFT_eSPI* tft;
    uint16_t* stripBuf;   // 320x16 internal SRAM strip buffer
    uint16_t* fb;         // PSRAM RGB565 framebuffer (fbW * fbH)
    int fbW;
    int fbH;

    // Viewport & scaling (owned/updated by KryonEmuEngine)
    int vpX, vpY, vpW, vpH;
    ScaleMode scaleMode;
    uint8_t brightness;

    // Lifecycle & state
    volatile EmuState* statePtr;
    volatile bool stopReq;
    volatile uint16_t* joypadMaskPtr;
    uint16_t prevJoyMask;
    bool wasPointerDown;

    // Thread-safe event queue
    nj_event queue[64];
    int qh, qt;
    SemaphoreHandle_t qMux;

    // Audio
    bool muted;
    uint8_t volume;

    // Computed display rect (for pointer mapping)
    int dispX, dispY, dispW, dispH;
};

void kryon_j2me_init_ctx(KryonJ2meContext* ctx, TFT_eSPI* tft, uint16_t* stripBuf,
                         int fbW, int fbH, volatile EmuState* statePtr,
                         volatile uint16_t* joypadMaskPtr);
void kryon_j2me_free_ctx(KryonJ2meContext* ctx);
void kryon_j2me_push_key(KryonJ2meContext* ctx, uint8_t njKey, bool pressed);
void kryon_j2me_push_pointer(KryonJ2meContext* ctx, int screenX, int screenY, bool pressed);
int  kryon_j2me_run(KryonJ2meContext* ctx, const uint8_t* jarData, size_t jarSize, const char* rmsDir);

} // namespace KryonEmu

#endif // KRYON_J2ME_PORT_H
