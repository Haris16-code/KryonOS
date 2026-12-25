#include "KryonEmuBindings.h"
#include "KryonEmuEngine.h"
#include <esp_heap_caps.h>

namespace KryonEmu {

// Helper to push constants onto the target object (at index -2)
static void pushEmuConstants(duk_context *ctx) {
    // Buttons
    duk_push_uint(ctx, EMU_BTN_UP);     duk_put_prop_string(ctx, -2, "BTN_UP");
    duk_push_uint(ctx, EMU_BTN_DOWN);   duk_put_prop_string(ctx, -2, "BTN_DOWN");
    duk_push_uint(ctx, EMU_BTN_LEFT);   duk_put_prop_string(ctx, -2, "BTN_LEFT");
    duk_push_uint(ctx, EMU_BTN_RIGHT);  duk_put_prop_string(ctx, -2, "BTN_RIGHT");
    duk_push_uint(ctx, EMU_BTN_A);      duk_put_prop_string(ctx, -2, "BTN_A");
    duk_push_uint(ctx, EMU_BTN_B);      duk_put_prop_string(ctx, -2, "BTN_B");
    duk_push_uint(ctx, EMU_BTN_X);      duk_put_prop_string(ctx, -2, "BTN_X");
    duk_push_uint(ctx, EMU_BTN_Y);      duk_put_prop_string(ctx, -2, "BTN_Y");
    duk_push_uint(ctx, EMU_BTN_L);      duk_put_prop_string(ctx, -2, "BTN_L");
    duk_push_uint(ctx, EMU_BTN_R);      duk_put_prop_string(ctx, -2, "BTN_R");
    duk_push_uint(ctx, EMU_BTN_START);  duk_put_prop_string(ctx, -2, "BTN_START");
    duk_push_uint(ctx, EMU_BTN_SELECT); duk_put_prop_string(ctx, -2, "BTN_SELECT");

    // Scale Modes
    duk_push_uint(ctx, SCALE_NEAREST); duk_put_prop_string(ctx, -2, "SCALE_NEAREST");
    duk_push_uint(ctx, SCALE_ASPECT);  duk_put_prop_string(ctx, -2, "SCALE_ASPECT");
    duk_push_uint(ctx, SCALE_INTEGER); duk_put_prop_string(ctx, -2, "SCALE_INTEGER");
    duk_push_uint(ctx, SCALE_STRETCH); duk_put_prop_string(ctx, -2, "SCALE_STRETCH");

    // Filter Modes
    duk_push_uint(ctx, FILTER_NONE);      duk_put_prop_string(ctx, -2, "FILTER_NONE");
    duk_push_uint(ctx, FILTER_SCANLINES); duk_put_prop_string(ctx, -2, "FILTER_SCANLINES");
    duk_push_uint(ctx, FILTER_LCD_GRID);  duk_put_prop_string(ctx, -2, "FILTER_LCD_GRID");
    duk_push_uint(ctx, FILTER_GHOSTING);  duk_put_prop_string(ctx, -2, "FILTER_GHOSTING");

    // Layer Masks
    duk_push_uint(ctx, LAYER_BG);      duk_put_prop_string(ctx, -2, "LAYER_BG");
    duk_push_uint(ctx, LAYER_WINDOW);  duk_put_prop_string(ctx, -2, "LAYER_WINDOW");
    duk_push_uint(ctx, LAYER_SPRITES); duk_put_prop_string(ctx, -2, "LAYER_SPRITES");
    duk_push_uint(ctx, LAYER_ALL);     duk_put_prop_string(ctx, -2, "LAYER_ALL");

    // Link Transports
    duk_push_uint(ctx, LINK_BLE);    duk_put_prop_string(ctx, -2, "LINK_BLE");
    duk_push_uint(ctx, LINK_UDP);    duk_put_prop_string(ctx, -2, "LINK_UDP");
    duk_push_uint(ctx, LINK_UART);   duk_put_prop_string(ctx, -2, "LINK_UART");
    duk_push_uint(ctx, LINK_ESPNOW); duk_put_prop_string(ctx, -2, "LINK_ESPNOW");
}

// 1. Core & ROM Lifecycle
duk_ret_t KryonEmuBindings::js_emu_getCores(duk_context *ctx) {
    auto cores = KryonEmuEngine::getInstance().getCores();
    duk_idx_t arr_idx = duk_push_array(ctx);
    for (size_t i = 0; i < cores.size(); ++i) {
        duk_push_string(ctx, cores[i]);
        duk_put_prop_index(ctx, arr_idx, (duk_uarridx_t)i);
    }
    return 1;
}

duk_ret_t KryonEmuBindings::js_emu_getCoreInfo(duk_context *ctx) {
    if (!duk_is_string(ctx, 0)) {
        duk_push_null(ctx);
        return 1;
    }
    const char* coreId = duk_get_string(ctx, 0);
    CoreInfo info;
    if (!KryonEmuEngine::getInstance().getCoreInfo(coreId, info)) {
        duk_push_null(ctx);
        return 1;
    }

    duk_push_object(ctx);
    duk_push_string(ctx, info.name);
    duk_put_prop_string(ctx, -2, "name");
    duk_push_string(ctx, info.version);
    duk_put_prop_string(ctx, -2, "version");

    duk_idx_t ext_arr = duk_push_array(ctx);
    for (int i = 0; info.supportedExtensions[i] != nullptr; ++i) {
        duk_push_string(ctx, info.supportedExtensions[i]);
        duk_put_prop_index(ctx, ext_arr, (duk_uarridx_t)i);
    }
    duk_put_prop_string(ctx, -2, "supportedExtensions");

    duk_push_uint(ctx, info.nativeWidth);
    duk_put_prop_string(ctx, -2, "nativeWidth");
    duk_push_uint(ctx, info.nativeHeight);
    duk_put_prop_string(ctx, -2, "nativeHeight");
    duk_push_number(ctx, (double)info.fps);
    duk_put_prop_string(ctx, -2, "fps");
    return 1;
}

duk_ret_t KryonEmuBindings::js_emu_load(duk_context *ctx) {
    if (!duk_is_string(ctx, 0) || !duk_is_string(ctx, 1)) {
        duk_push_boolean(ctx, false);
        return 1;
    }
    const char* core = duk_get_string(ctx, 0);
    const char* path = duk_get_string(ctx, 1);
    const char* opts = duk_is_string(ctx, 2) ? duk_get_string(ctx, 2) : nullptr;
    bool ok = KryonEmuEngine::getInstance().load(core, path, opts);
    duk_push_boolean(ctx, ok);
    return 1;
}

duk_ret_t KryonEmuBindings::js_emu_loadBuffer(duk_context *ctx) {
    if (!duk_is_string(ctx, 0)) {
        duk_push_boolean(ctx, false);
        return 1;
    }
    const char* core = duk_get_string(ctx, 0);
    duk_size_t bufLen = 0;
    void* ptr = duk_get_buffer_data(ctx, 1, &bufLen);
    if (!ptr || bufLen == 0) {
        duk_push_boolean(ctx, false);
        return 1;
    }
    const char* opts = duk_is_string(ctx, 2) ? duk_get_string(ctx, 2) : nullptr;
    bool ok = KryonEmuEngine::getInstance().loadBuffer(core, (const uint8_t*)ptr, bufLen, opts);
    duk_push_boolean(ctx, ok);
    return 1;
}

duk_ret_t KryonEmuBindings::js_emu_unload(duk_context *ctx) {
    KryonEmuEngine::getInstance().unload();
    return 0;
}

duk_ret_t KryonEmuBindings::js_emu_start(duk_context *ctx) {
    duk_push_boolean(ctx, KryonEmuEngine::getInstance().start());
    return 1;
}

duk_ret_t KryonEmuBindings::js_emu_pause(duk_context *ctx) {
    KryonEmuEngine::getInstance().pause();
    return 0;
}

duk_ret_t KryonEmuBindings::js_emu_resume(duk_context *ctx) {
    KryonEmuEngine::getInstance().resume();
    return 0;
}

duk_ret_t KryonEmuBindings::js_emu_reset(duk_context *ctx) {
    bool hard = duk_is_boolean(ctx, 0) ? duk_get_boolean(ctx, 0) : false;
    KryonEmuEngine::getInstance().reset(hard);
    return 0;
}

duk_ret_t KryonEmuBindings::js_emu_stepFrame(duk_context *ctx) {
    duk_push_boolean(ctx, KryonEmuEngine::getInstance().stepFrame());
    return 1;
}

duk_ret_t KryonEmuBindings::js_emu_stepInstruction(duk_context *ctx) {
    duk_push_boolean(ctx, KryonEmuEngine::getInstance().stepInstruction());
    return 1;
}

duk_ret_t KryonEmuBindings::js_emu_isRunning(duk_context *ctx) {
    duk_push_boolean(ctx, KryonEmuEngine::getInstance().isRunning());
    return 1;
}

duk_ret_t KryonEmuBindings::js_emu_isPaused(duk_context *ctx) {
    duk_push_boolean(ctx, KryonEmuEngine::getInstance().isPaused());
    return 1;
}

// 2. Timing & Frame Pacing
duk_ret_t KryonEmuBindings::js_emu_setSpeed(duk_context *ctx) {
    float speed = (float)duk_get_number(ctx, 0);
    KryonEmuEngine::getInstance().setSpeed(speed);
    return 0;
}

duk_ret_t KryonEmuBindings::js_emu_getSpeed(duk_context *ctx) {
    duk_push_number(ctx, (double)KryonEmuEngine::getInstance().getSpeed());
    return 1;
}

duk_ret_t KryonEmuBindings::js_emu_setFrameSkip(duk_context *ctx) {
    uint8_t skip = (uint8_t)duk_get_uint(ctx, 0);
    KryonEmuEngine::getInstance().setFrameSkip(skip);
    return 0;
}

duk_ret_t KryonEmuBindings::js_emu_setTargetFPS(duk_context *ctx) {
    float fps = (float)duk_get_number(ctx, 0);
    KryonEmuEngine::getInstance().setTargetFPS(fps);
    return 0;
}

duk_ret_t KryonEmuBindings::js_emu_setVSync(duk_context *ctx) {
    bool vsync = duk_get_boolean(ctx, 0);
    KryonEmuEngine::getInstance().setVSync(vsync);
    return 0;
}

// 3. Input & Controller Mapping
duk_ret_t KryonEmuBindings::js_emu_bindKey(duk_context *ctx) {
    BoardKey hwKey = (BoardKey)duk_get_int(ctx, 0);
    uint16_t btn = (uint16_t)duk_get_uint(ctx, 1);
    uint8_t port = duk_is_number(ctx, 2) ? (uint8_t)duk_get_uint(ctx, 2) : 0;
    KryonEmuEngine::getInstance().bindKey(hwKey, btn, port);
    return 0;
}

duk_ret_t KryonEmuBindings::js_emu_unbindKey(duk_context *ctx) {
    BoardKey hwKey = (BoardKey)duk_get_int(ctx, 0);
    KryonEmuEngine::getInstance().unbindKey(hwKey);
    return 0;
}

duk_ret_t KryonEmuBindings::js_emu_clearBindings(duk_context *ctx) {
    KryonEmuEngine::getInstance().clearBindings();
    return 0;
}

duk_ret_t KryonEmuBindings::js_emu_setButton(duk_context *ctx) {
    uint16_t btn = (uint16_t)duk_get_uint(ctx, 0);
    bool pressed = duk_get_boolean(ctx, 1);
    uint8_t port = duk_is_number(ctx, 2) ? (uint8_t)duk_get_uint(ctx, 2) : 0;
    KryonEmuEngine::getInstance().setButton(btn, pressed, port);
    return 0;
}

duk_ret_t KryonEmuBindings::js_emu_setInputMask(duk_context *ctx) {
    uint16_t mask = (uint16_t)duk_get_uint(ctx, 0);
    uint8_t port = duk_is_number(ctx, 1) ? (uint8_t)duk_get_uint(ctx, 1) : 0;
    KryonEmuEngine::getInstance().setInputMask(mask, port);
    return 0;
}

duk_ret_t KryonEmuBindings::js_emu_getInputMask(duk_context *ctx) {
    uint8_t port = duk_is_number(ctx, 0) ? (uint8_t)duk_get_uint(ctx, 0) : 0;
    duk_push_uint(ctx, KryonEmuEngine::getInstance().getInputMask(port));
    return 1;
}

duk_ret_t KryonEmuBindings::js_emu_setAnalog(duk_context *ctx) {
    uint8_t axis = (uint8_t)duk_get_uint(ctx, 0);
    float val = (float)duk_get_number(ctx, 1);
    uint8_t port = duk_is_number(ctx, 2) ? (uint8_t)duk_get_uint(ctx, 2) : 0;
    KryonEmuEngine::getInstance().setAnalog(axis, val, port);
    return 0;
}

duk_ret_t KryonEmuBindings::js_emu_setPointer(duk_context *ctx) {
    int x = duk_get_int(ctx, 0);
    int y = duk_get_int(ctx, 1);
    bool pressed = duk_get_boolean(ctx, 2);
    KryonEmuEngine::getInstance().setPointer(x, y, pressed);
    return 0;
}

duk_ret_t KryonEmuBindings::js_emu_setTurbo(duk_context *ctx) {
    uint16_t btn = (uint16_t)duk_get_uint(ctx, 0);
    uint8_t hz = (uint8_t)duk_get_uint(ctx, 1);
    uint8_t port = duk_is_number(ctx, 2) ? (uint8_t)duk_get_uint(ctx, 2) : 0;
    KryonEmuEngine::getInstance().setTurbo(btn, hz, port);
    return 0;
}

duk_ret_t KryonEmuBindings::js_emu_onRumble(duk_context *ctx) {
    // Callback registration for Rumble motor
    return 0;
}

// 4. Video, Display & Post-Processing
duk_ret_t KryonEmuBindings::js_emu_setViewport(duk_context *ctx) {
    int x = duk_get_int(ctx, 0);
    int y = duk_get_int(ctx, 1);
    int w = duk_get_int(ctx, 2);
    int h = duk_get_int(ctx, 3);
    ScaleMode mode = SCALE_ASPECT;
    if (duk_is_number(ctx, 4)) {
        mode = (ScaleMode)duk_get_int(ctx, 4);
    } else if (duk_is_string(ctx, 4)) {
        const char* sm = duk_get_string(ctx, 4);
        if (strcmp(sm, "nearest") == 0) mode = SCALE_NEAREST;
        else if (strcmp(sm, "aspect_fit") == 0) mode = SCALE_ASPECT;
        else if (strcmp(sm, "integer") == 0) mode = SCALE_INTEGER;
        else if (strcmp(sm, "stretch") == 0) mode = SCALE_STRETCH;
    }
    KryonEmuEngine::getInstance().setViewport(x, y, w, h, mode);
    return 0;
}

duk_ret_t KryonEmuBindings::js_emu_setRotation(duk_context *ctx) {
    uint16_t deg = (uint16_t)duk_get_uint(ctx, 0);
    KryonEmuEngine::getInstance().setRotation(deg);
    return 0;
}

duk_ret_t KryonEmuBindings::js_emu_setPalette(duk_context *ctx) {
    if (!duk_is_array(ctx, 0)) return 0;
    uint16_t colors[4];
    for (int i = 0; i < 4; ++i) {
        duk_get_prop_index(ctx, 0, i);
        colors[i] = (uint16_t)duk_get_uint(ctx, -1);
        duk_pop(ctx);
    }
    KryonEmuEngine::getInstance().setPalette(colors, 4);
    return 0;
}

duk_ret_t KryonEmuBindings::js_emu_setFilter(duk_context *ctx) {
    PostFilter filter = FILTER_NONE;
    if (duk_is_number(ctx, 0)) {
        filter = (PostFilter)duk_get_int(ctx, 0);
    } else if (duk_is_string(ctx, 0)) {
        const char* f = duk_get_string(ctx, 0);
        if (strcmp(f, "scanlines") == 0) filter = FILTER_SCANLINES;
        else if (strcmp(f, "lcd_grid") == 0) filter = FILTER_LCD_GRID;
        else if (strcmp(f, "ghosting") == 0) filter = FILTER_GHOSTING;
    }
    KryonEmuEngine::getInstance().setFilter(filter);
    return 0;
}

duk_ret_t KryonEmuBindings::js_emu_setBrightness(duk_context *ctx) {
    uint8_t pct = (uint8_t)duk_get_uint(ctx, 0);
    KryonEmuEngine::getInstance().setBrightness(pct);
    return 0;
}

duk_ret_t KryonEmuBindings::js_emu_setLayerMask(duk_context *ctx) {
    uint8_t mask = (uint8_t)duk_get_uint(ctx, 0);
    KryonEmuEngine::getInstance().setLayerMask(mask);
    return 0;
}

duk_ret_t KryonEmuBindings::js_emu_getFrameBuffer(duk_context *ctx) {
    uint16_t* fb = KryonEmuEngine::getInstance().getFrameBuffer();
    size_t sz = KryonEmuEngine::getInstance().getFrameBufferSize();
    if (!fb || sz == 0) {
        duk_push_null(ctx);
        return 1;
    }
    void* p = duk_push_fixed_buffer(ctx, sz);
    memcpy(p, fb, sz);
    duk_push_buffer_object(ctx, -1, 0, sz, DUK_BUFOBJ_UINT16ARRAY);
    return 1;
}

duk_ret_t KryonEmuBindings::js_emu_screenshot(duk_context *ctx) {
    if (!duk_is_string(ctx, 0)) {
        duk_push_boolean(ctx, false);
        return 1;
    }
    const char* path = duk_get_string(ctx, 0);
    duk_push_boolean(ctx, KryonEmuEngine::getInstance().screenshot(path));
    return 1;
}

duk_ret_t KryonEmuBindings::js_emu_onFrame(duk_context *ctx) {
    // Optional frame hook registration
    return 0;
}

// 5. Audio & APU Control
duk_ret_t KryonEmuBindings::js_emu_setVolume(duk_context *ctx) {
    uint8_t vol = (uint8_t)duk_get_uint(ctx, 0);
    KryonEmuEngine::getInstance().setVolume(vol);
    return 0;
}

duk_ret_t KryonEmuBindings::js_emu_getVolume(duk_context *ctx) {
    duk_push_uint(ctx, KryonEmuEngine::getInstance().getVolume());
    return 1;
}

duk_ret_t KryonEmuBindings::js_emu_setMute(duk_context *ctx) {
    bool mute = duk_get_boolean(ctx, 0);
    KryonEmuEngine::getInstance().setMute(mute);
    return 0;
}

duk_ret_t KryonEmuBindings::js_emu_setSampleRate(duk_context *ctx) {
    uint32_t hz = (uint32_t)duk_get_uint(ctx, 0);
    KryonEmuEngine::getInstance().setSampleRate(hz);
    return 0;
}

duk_ret_t KryonEmuBindings::js_emu_setAudioChannels(duk_context *ctx) {
    uint8_t mask = (uint8_t)duk_get_uint(ctx, 0);
    KryonEmuEngine::getInstance().setAudioChannels(mask);
    return 0;
}

duk_ret_t KryonEmuBindings::js_emu_getAudioBuffer(duk_context *ctx) {
    int16_t tempSamples[534 * 2];
    size_t count = KryonEmuEngine::getInstance().getAudioBuffer(tempSamples, 534);
    size_t byteLen = count * sizeof(int16_t) * 2;
    void* p = duk_push_fixed_buffer(ctx, byteLen);
    memcpy(p, tempSamples, byteLen);
    duk_push_buffer_object(ctx, -1, 0, byteLen, DUK_BUFOBJ_INT16ARRAY);
    return 1;
}

// 6. Save States, SRAM & Rewind
duk_ret_t KryonEmuBindings::js_emu_saveState(duk_context *ctx) {
    const char* slot = duk_is_string(ctx, 0) ? duk_get_string(ctx, 0) : "0";
    duk_push_boolean(ctx, KryonEmuEngine::getInstance().saveState(slot));
    return 1;
}

duk_ret_t KryonEmuBindings::js_emu_loadState(duk_context *ctx) {
    const char* slot = duk_is_string(ctx, 0) ? duk_get_string(ctx, 0) : "0";
    duk_push_boolean(ctx, KryonEmuEngine::getInstance().loadState(slot));
    return 1;
}

duk_ret_t KryonEmuBindings::js_emu_hasState(duk_context *ctx) {
    const char* slot = duk_is_string(ctx, 0) ? duk_get_string(ctx, 0) : "0";
    duk_push_boolean(ctx, KryonEmuEngine::getInstance().hasState(slot));
    return 1;
}

duk_ret_t KryonEmuBindings::js_emu_deleteState(duk_context *ctx) {
    const char* slot = duk_is_string(ctx, 0) ? duk_get_string(ctx, 0) : "0";
    duk_push_boolean(ctx, KryonEmuEngine::getInstance().deleteState(slot));
    return 1;
}

duk_ret_t KryonEmuBindings::js_emu_serializeState(duk_context *ctx) {
    size_t maxLen = 65536;
    uint8_t* temp = (uint8_t*)heap_caps_malloc(maxLen, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!temp) temp = (uint8_t*)malloc(maxLen);
    if (!temp) {
        duk_push_null(ctx);
        return 1;
    }

    size_t written = 0;
    bool ok = KryonEmuEngine::getInstance().serializeState(temp, maxLen, written);
    if (!ok || written == 0) {
        free(temp);
        duk_push_null(ctx);
        return 1;
    }

    void* p = duk_push_fixed_buffer(ctx, written);
    memcpy(p, temp, written);
    free(temp);
    duk_push_buffer_object(ctx, -1, 0, written, DUK_BUFOBJ_UINT8ARRAY);
    return 1;
}

duk_ret_t KryonEmuBindings::js_emu_unserializeState(duk_context *ctx) {
    duk_size_t len = 0;
    void* ptr = duk_get_buffer_data(ctx, 0, &len);
    if (!ptr || len == 0) {
        duk_push_boolean(ctx, false);
        return 1;
    }
    duk_push_boolean(ctx, KryonEmuEngine::getInstance().unserializeState((const uint8_t*)ptr, len));
    return 1;
}

duk_ret_t KryonEmuBindings::js_emu_saveSRAM(duk_context *ctx) {
    duk_push_boolean(ctx, KryonEmuEngine::getInstance().saveSRAM());
    return 1;
}

duk_ret_t KryonEmuBindings::js_emu_loadSRAM(duk_context *ctx) {
    duk_push_boolean(ctx, KryonEmuEngine::getInstance().loadSRAM());
    return 1;
}

duk_ret_t KryonEmuBindings::js_emu_enableRewind(duk_context *ctx) {
    uint16_t sec = (uint16_t)duk_get_uint(ctx, 0);
    uint32_t kb = duk_is_number(ctx, 1) ? (uint32_t)duk_get_uint(ctx, 1) : 2048;
    duk_push_boolean(ctx, KryonEmuEngine::getInstance().enableRewind(sec, kb));
    return 1;
}

duk_ret_t KryonEmuBindings::js_emu_rewind(duk_context *ctx) {
    uint16_t frames = (uint16_t)duk_get_uint(ctx, 0);
    duk_push_boolean(ctx, KryonEmuEngine::getInstance().rewind(frames));
    return 1;
}

// 7. Memory Bus, Cheats & Modding
duk_ret_t KryonEmuBindings::js_emu_read8(duk_context *ctx) {
    uint16_t addr = (uint16_t)duk_get_uint(ctx, 0);
    duk_push_uint(ctx, KryonEmuEngine::getInstance().read8(addr));
    return 1;
}

duk_ret_t KryonEmuBindings::js_emu_read16(duk_context *ctx) {
    uint16_t addr = (uint16_t)duk_get_uint(ctx, 0);
    duk_push_uint(ctx, KryonEmuEngine::getInstance().read16(addr));
    return 1;
}

duk_ret_t KryonEmuBindings::js_emu_read32(duk_context *ctx) {
    uint16_t addr = (uint16_t)duk_get_uint(ctx, 0);
    duk_push_uint(ctx, KryonEmuEngine::getInstance().read32(addr));
    return 1;
}

duk_ret_t KryonEmuBindings::js_emu_write8(duk_context *ctx) {
    uint16_t addr = (uint16_t)duk_get_uint(ctx, 0);
    uint8_t val = (uint8_t)duk_get_uint(ctx, 1);
    KryonEmuEngine::getInstance().write8(addr, val);
    return 0;
}

duk_ret_t KryonEmuBindings::js_emu_write16(duk_context *ctx) {
    uint16_t addr = (uint16_t)duk_get_uint(ctx, 0);
    uint16_t val = (uint16_t)duk_get_uint(ctx, 1);
    KryonEmuEngine::getInstance().write16(addr, val);
    return 0;
}

duk_ret_t KryonEmuBindings::js_emu_write32(duk_context *ctx) {
    uint16_t addr = (uint16_t)duk_get_uint(ctx, 0);
    uint32_t val = (uint32_t)duk_get_uint(ctx, 1);
    KryonEmuEngine::getInstance().write32(addr, val);
    return 0;
}

duk_ret_t KryonEmuBindings::js_emu_readRange(duk_context *ctx) {
    uint16_t addr = (uint16_t)duk_get_uint(ctx, 0);
    size_t len = (size_t)duk_get_uint(ctx, 1);
    if (len == 0 || len > 65536) {
        duk_push_null(ctx);
        return 1;
    }

    void* p = duk_push_fixed_buffer(ctx, len);
    KryonEmuEngine::getInstance().readRange(addr, (uint8_t*)p, len);
    duk_push_buffer_object(ctx, -1, 0, len, DUK_BUFOBJ_UINT8ARRAY);
    return 1;
}

duk_ret_t KryonEmuBindings::js_emu_writeRange(duk_context *ctx) {
    uint16_t addr = (uint16_t)duk_get_uint(ctx, 0);
    duk_size_t len = 0;
    void* p = duk_get_buffer_data(ctx, 1, &len);
    if (!p || len == 0) {
        duk_push_boolean(ctx, false);
        return 1;
    }
    duk_push_boolean(ctx, KryonEmuEngine::getInstance().writeRange(addr, (const uint8_t*)p, len));
    return 1;
}

duk_ret_t KryonEmuBindings::js_emu_searchMemory(duk_context *ctx) {
    uint32_t val = (uint32_t)duk_get_uint(ctx, 0);
    uint8_t width = duk_is_number(ctx, 1) ? (uint8_t)duk_get_uint(ctx, 1) : 1;
    const char* mode = duk_is_string(ctx, 2) ? duk_get_string(ctx, 2) : "exact";

    auto results = KryonEmuEngine::getInstance().searchMemory(val, width, mode);
    duk_idx_t arr = duk_push_array(ctx);
    for (size_t i = 0; i < results.size(); ++i) {
        duk_push_uint(ctx, results[i]);
        duk_put_prop_index(ctx, arr, (duk_uarridx_t)i);
    }
    return 1;
}

duk_ret_t KryonEmuBindings::js_emu_addCheat(duk_context *ctx) {
    const char* code = duk_get_string(ctx, 0);
    const char* desc = duk_is_string(ctx, 1) ? duk_get_string(ctx, 1) : "";
    duk_push_boolean(ctx, KryonEmuEngine::getInstance().addCheat(code, desc));
    return 1;
}

duk_ret_t KryonEmuBindings::js_emu_removeCheat(duk_context *ctx) {
    const char* code = duk_get_string(ctx, 0);
    duk_push_boolean(ctx, KryonEmuEngine::getInstance().removeCheat(code));
    return 1;
}

duk_ret_t KryonEmuBindings::js_emu_toggleCheat(duk_context *ctx) {
    const char* code = duk_get_string(ctx, 0);
    bool enabled = duk_get_boolean(ctx, 1);
    duk_push_boolean(ctx, KryonEmuEngine::getInstance().toggleCheat(code, enabled));
    return 1;
}

duk_ret_t KryonEmuBindings::js_emu_clearCheats(duk_context *ctx) {
    KryonEmuEngine::getInstance().clearCheats();
    return 0;
}

duk_ret_t KryonEmuBindings::js_emu_watchMemory(duk_context *ctx) {
    return 0;
}

duk_ret_t KryonEmuBindings::js_emu_unwatchMemory(duk_context *ctx) {
    return 0;
}

// 8. Link Cable / Multiplayer Networking
duk_ret_t KryonEmuBindings::js_emu_linkStart(duk_context *ctx) {
    LinkTransport t = LINK_BLE;
    if (duk_is_string(ctx, 0)) {
        const char* s = duk_get_string(ctx, 0);
        if (strcmp(s, "udp") == 0) t = LINK_UDP;
        else if (strcmp(s, "uart") == 0) t = LINK_UART;
        else if (strcmp(s, "espnow") == 0) t = LINK_ESPNOW;
    }
    const char* peer = duk_is_string(ctx, 1) ? duk_get_string(ctx, 1) : "";
    duk_push_boolean(ctx, KryonEmuEngine::getInstance().linkStart(t, peer));
    return 1;
}

duk_ret_t KryonEmuBindings::js_emu_linkStop(duk_context *ctx) {
    KryonEmuEngine::getInstance().linkStop();
    return 0;
}

duk_ret_t KryonEmuBindings::js_emu_linkStatus(duk_context *ctx) {
    bool connected = false;
    LinkTransport transport = LINK_BLE;
    uint32_t latencyMs = 0, sent = 0, recv = 0;
    KryonEmuEngine::getInstance().linkStatus(connected, transport, latencyMs, sent, recv);

    duk_push_object(ctx);
    duk_push_boolean(ctx, connected); duk_put_prop_string(ctx, -2, "connected");
    duk_push_uint(ctx, (uint32_t)transport); duk_put_prop_string(ctx, -2, "transport");
    duk_push_uint(ctx, latencyMs); duk_put_prop_string(ctx, -2, "latencyMs");
    duk_push_uint(ctx, sent); duk_put_prop_string(ctx, -2, "bytesSent");
    duk_push_uint(ctx, recv); duk_put_prop_string(ctx, -2, "bytesReceived");
    return 1;
}

duk_ret_t KryonEmuBindings::js_emu_onLinkByte(duk_context *ctx) {
    return 0;
}

// 9. Cartridge Hardware, RTC & Diagnostics
duk_ret_t KryonEmuBindings::js_emu_getRomInfo(duk_context *ctx) {
    RomInfo info = KryonEmuEngine::getInstance().getRomInfo();
    duk_push_object(ctx);
    duk_push_string(ctx, info.title); duk_put_prop_string(ctx, -2, "title");
    duk_push_string(ctx, info.region); duk_put_prop_string(ctx, -2, "region");
    duk_push_string(ctx, info.mapper); duk_put_prop_string(ctx, -2, "mapper");
    duk_push_uint(ctx, info.romSizeKB); duk_put_prop_string(ctx, -2, "romSizeKB");
    duk_push_uint(ctx, info.ramSizeKB); duk_put_prop_string(ctx, -2, "ramSizeKB");
    duk_push_boolean(ctx, info.hasBattery); duk_put_prop_string(ctx, -2, "hasBattery");
    duk_push_boolean(ctx, info.hasRtc); duk_put_prop_string(ctx, -2, "hasRtc");
    duk_push_uint(ctx, info.crc32); duk_put_prop_string(ctx, -2, "crc32");
    duk_push_string(ctx, info.sha1); duk_put_prop_string(ctx, -2, "sha1");
    return 1;
}

duk_ret_t KryonEmuBindings::js_emu_setRTC(duk_context *ctx) {
    uint32_t ts = (uint32_t)duk_get_uint(ctx, 0);
    KryonEmuEngine::getInstance().setRTC(ts);
    return 0;
}

duk_ret_t KryonEmuBindings::js_emu_setLightSensor(duk_context *ctx) {
    uint16_t lux = (uint16_t)duk_get_uint(ctx, 0);
    KryonEmuEngine::getInstance().setLightSensor(lux);
    return 0;
}

duk_ret_t KryonEmuBindings::js_emu_getRegisters(duk_context *ctx) {
    CpuRegisters r = KryonEmuEngine::getInstance().getRegisters();
    duk_push_object(ctx);
    duk_push_uint(ctx, r.a); duk_put_prop_string(ctx, -2, "A");
    duk_push_uint(ctx, r.f); duk_put_prop_string(ctx, -2, "F");
    duk_push_uint(ctx, r.bc); duk_put_prop_string(ctx, -2, "BC");
    duk_push_uint(ctx, r.de); duk_put_prop_string(ctx, -2, "DE");
    duk_push_uint(ctx, r.hl); duk_put_prop_string(ctx, -2, "HL");
    duk_push_uint(ctx, r.sp); duk_put_prop_string(ctx, -2, "SP");
    duk_push_uint(ctx, r.pc); duk_put_prop_string(ctx, -2, "PC");

    duk_push_object(ctx);
    duk_push_boolean(ctx, r.flagZ); duk_put_prop_string(ctx, -2, "Z");
    duk_push_boolean(ctx, r.flagN); duk_put_prop_string(ctx, -2, "N");
    duk_push_boolean(ctx, r.flagH); duk_put_prop_string(ctx, -2, "H");
    duk_push_boolean(ctx, r.flagC); duk_put_prop_string(ctx, -2, "C");
    duk_put_prop_string(ctx, -2, "flags");
    return 1;
}

duk_ret_t KryonEmuBindings::js_emu_getStats(duk_context *ctx) {
    EmuStats s = KryonEmuEngine::getInstance().getStats();
    duk_push_object(ctx);
    duk_push_number(ctx, (double)s.fps); duk_put_prop_string(ctx, -2, "fps");
    duk_push_number(ctx, (double)s.coreFps); duk_put_prop_string(ctx, -2, "coreFps");
    duk_push_uint(ctx, s.frameTimeUs); duk_put_prop_string(ctx, -2, "frameTimeUs");
    duk_push_uint(ctx, s.dmaTimeUs); duk_put_prop_string(ctx, -2, "dmaTimeUs");
    duk_push_uint(ctx, s.cpuLoadPercent); duk_put_prop_string(ctx, -2, "cpuLoadPercent");
    duk_push_uint(ctx, s.psramUsedKB); duk_put_prop_string(ctx, -2, "psramUsedKB");
    duk_push_uint(ctx, s.freePsramKB); duk_put_prop_string(ctx, -2, "freePsramKB");
    return 1;
}

duk_ret_t KryonEmuBindings::js_emu_onError(duk_context *ctx) {
    return 0;
}

// Register both global `KryonEmu` and `System.emu`
void KryonEmuBindings::registerBindings(duk_context *ctx) {
    // 1. Create methods and constants map
    auto bindMethods = [](duk_context* c) {
        // Lifecycle
        duk_push_c_function(c, js_emu_getCores, 0); duk_put_prop_string(c, -2, "getCores");
        duk_push_c_function(c, js_emu_getCoreInfo, 1); duk_put_prop_string(c, -2, "getCoreInfo");
        duk_push_c_function(c, js_emu_load, 3); duk_put_prop_string(c, -2, "load");
        duk_push_c_function(c, js_emu_loadBuffer, 3); duk_put_prop_string(c, -2, "loadBuffer");
        duk_push_c_function(c, js_emu_unload, 0); duk_put_prop_string(c, -2, "unload");
        duk_push_c_function(c, js_emu_start, 0); duk_put_prop_string(c, -2, "start");
        duk_push_c_function(c, js_emu_pause, 0); duk_put_prop_string(c, -2, "pause");
        duk_push_c_function(c, js_emu_resume, 0); duk_put_prop_string(c, -2, "resume");
        duk_push_c_function(c, js_emu_reset, 1); duk_put_prop_string(c, -2, "reset");
        duk_push_c_function(c, js_emu_stepFrame, 0); duk_put_prop_string(c, -2, "stepFrame");
        duk_push_c_function(c, js_emu_stepInstruction, 0); duk_put_prop_string(c, -2, "stepInstruction");
        duk_push_c_function(c, js_emu_isRunning, 0); duk_put_prop_string(c, -2, "isRunning");
        duk_push_c_function(c, js_emu_isPaused, 0); duk_put_prop_string(c, -2, "isPaused");

        // Timing & Speed
        duk_push_c_function(c, js_emu_setSpeed, 1); duk_put_prop_string(c, -2, "setSpeed");
        duk_push_c_function(c, js_emu_getSpeed, 0); duk_put_prop_string(c, -2, "getSpeed");
        duk_push_c_function(c, js_emu_setFrameSkip, 1); duk_put_prop_string(c, -2, "setFrameSkip");
        duk_push_c_function(c, js_emu_setTargetFPS, 1); duk_put_prop_string(c, -2, "setTargetFPS");
        duk_push_c_function(c, js_emu_setVSync, 1); duk_put_prop_string(c, -2, "setVSync");

        // Input
        duk_push_c_function(c, js_emu_bindKey, 3); duk_put_prop_string(c, -2, "bindKey");
        duk_push_c_function(c, js_emu_unbindKey, 1); duk_put_prop_string(c, -2, "unbindKey");
        duk_push_c_function(c, js_emu_clearBindings, 0); duk_put_prop_string(c, -2, "clearBindings");
        duk_push_c_function(c, js_emu_setButton, 3); duk_put_prop_string(c, -2, "setButton");
        duk_push_c_function(c, js_emu_setInputMask, 2); duk_put_prop_string(c, -2, "setInputMask");
        duk_push_c_function(c, js_emu_getInputMask, 1); duk_put_prop_string(c, -2, "getInputMask");
        duk_push_c_function(c, js_emu_setAnalog, 3); duk_put_prop_string(c, -2, "setAnalog");
        duk_push_c_function(c, js_emu_setPointer, 3); duk_put_prop_string(c, -2, "setPointer");
        duk_push_c_function(c, js_emu_setTurbo, 3); duk_put_prop_string(c, -2, "setTurbo");
        duk_push_c_function(c, js_emu_onRumble, 1); duk_put_prop_string(c, -2, "onRumble");

        // Video
        duk_push_c_function(c, js_emu_setViewport, 5); duk_put_prop_string(c, -2, "setViewport");
        duk_push_c_function(c, js_emu_setRotation, 1); duk_put_prop_string(c, -2, "setRotation");
        duk_push_c_function(c, js_emu_setPalette, 1); duk_put_prop_string(c, -2, "setPalette");
        duk_push_c_function(c, js_emu_setFilter, 1); duk_put_prop_string(c, -2, "setFilter");
        duk_push_c_function(c, js_emu_setBrightness, 1); duk_put_prop_string(c, -2, "setBrightness");
        duk_push_c_function(c, js_emu_setLayerMask, 1); duk_put_prop_string(c, -2, "setLayerMask");
        duk_push_c_function(c, js_emu_getFrameBuffer, 0); duk_put_prop_string(c, -2, "getFrameBuffer");
        duk_push_c_function(c, js_emu_screenshot, 1); duk_put_prop_string(c, -2, "screenshot");
        duk_push_c_function(c, js_emu_onFrame, 1); duk_put_prop_string(c, -2, "onFrame");

        // Audio
        duk_push_c_function(c, js_emu_setVolume, 1); duk_put_prop_string(c, -2, "setVolume");
        duk_push_c_function(c, js_emu_getVolume, 0); duk_put_prop_string(c, -2, "getVolume");
        duk_push_c_function(c, js_emu_setMute, 1); duk_put_prop_string(c, -2, "setMute");
        duk_push_c_function(c, js_emu_setSampleRate, 1); duk_put_prop_string(c, -2, "setSampleRate");
        duk_push_c_function(c, js_emu_setAudioChannels, 1); duk_put_prop_string(c, -2, "setAudioChannels");
        duk_push_c_function(c, js_emu_getAudioBuffer, 0); duk_put_prop_string(c, -2, "getAudioBuffer");

        // Save States & SRAM
        duk_push_c_function(c, js_emu_saveState, 1); duk_put_prop_string(c, -2, "saveState");
        duk_push_c_function(c, js_emu_loadState, 1); duk_put_prop_string(c, -2, "loadState");
        duk_push_c_function(c, js_emu_hasState, 1); duk_put_prop_string(c, -2, "hasState");
        duk_push_c_function(c, js_emu_deleteState, 1); duk_put_prop_string(c, -2, "deleteState");
        duk_push_c_function(c, js_emu_serializeState, 0); duk_put_prop_string(c, -2, "serializeState");
        duk_push_c_function(c, js_emu_unserializeState, 1); duk_put_prop_string(c, -2, "unserializeState");
        duk_push_c_function(c, js_emu_saveSRAM, 0); duk_put_prop_string(c, -2, "saveSRAM");
        duk_push_c_function(c, js_emu_loadSRAM, 0); duk_put_prop_string(c, -2, "loadSRAM");
        duk_push_c_function(c, js_emu_enableRewind, 2); duk_put_prop_string(c, -2, "enableRewind");
        duk_push_c_function(c, js_emu_rewind, 1); duk_put_prop_string(c, -2, "rewind");

        // Memory Bus & Cheats
        duk_push_c_function(c, js_emu_read8, 1); duk_put_prop_string(c, -2, "read8");
        duk_push_c_function(c, js_emu_read16, 1); duk_put_prop_string(c, -2, "read16");
        duk_push_c_function(c, js_emu_read32, 1); duk_put_prop_string(c, -2, "read32");
        duk_push_c_function(c, js_emu_write8, 2); duk_put_prop_string(c, -2, "write8");
        duk_push_c_function(c, js_emu_write16, 2); duk_put_prop_string(c, -2, "write16");
        duk_push_c_function(c, js_emu_write32, 2); duk_put_prop_string(c, -2, "write32");
        duk_push_c_function(c, js_emu_readRange, 2); duk_put_prop_string(c, -2, "readRange");
        duk_push_c_function(c, js_emu_writeRange, 2); duk_put_prop_string(c, -2, "writeRange");
        duk_push_c_function(c, js_emu_searchMemory, 3); duk_put_prop_string(c, -2, "searchMemory");
        duk_push_c_function(c, js_emu_addCheat, 2); duk_put_prop_string(c, -2, "addCheat");
        duk_push_c_function(c, js_emu_removeCheat, 1); duk_put_prop_string(c, -2, "removeCheat");
        duk_push_c_function(c, js_emu_toggleCheat, 2); duk_put_prop_string(c, -2, "toggleCheat");
        duk_push_c_function(c, js_emu_clearCheats, 0); duk_put_prop_string(c, -2, "clearCheats");
        duk_push_c_function(c, js_emu_watchMemory, 3); duk_put_prop_string(c, -2, "watchMemory");
        duk_push_c_function(c, js_emu_unwatchMemory, 1); duk_put_prop_string(c, -2, "unwatchMemory");

        // Link Cable
        duk_push_c_function(c, js_emu_linkStart, 2); duk_put_prop_string(c, -2, "linkStart");
        duk_push_c_function(c, js_emu_linkStop, 0); duk_put_prop_string(c, -2, "linkStop");
        duk_push_c_function(c, js_emu_linkStatus, 0); duk_put_prop_string(c, -2, "linkStatus");
        duk_push_c_function(c, js_emu_onLinkByte, 1); duk_put_prop_string(c, -2, "onLinkByte");

        // Cart Diagnostics
        duk_push_c_function(c, js_emu_getRomInfo, 0); duk_put_prop_string(c, -2, "getRomInfo");
        duk_push_c_function(c, js_emu_setRTC, 1); duk_put_prop_string(c, -2, "setRTC");
        duk_push_c_function(c, js_emu_setLightSensor, 1); duk_put_prop_string(c, -2, "setLightSensor");
        duk_push_c_function(c, js_emu_getRegisters, 0); duk_put_prop_string(c, -2, "getRegisters");
        duk_push_c_function(c, js_emu_getStats, 0); duk_put_prop_string(c, -2, "getStats");
        duk_push_c_function(c, js_emu_onError, 1); duk_put_prop_string(c, -2, "onError");

        // Constants
        pushEmuConstants(c);
    };

    // 1. Create global KryonEmu object
    duk_push_global_object(ctx);
    duk_push_object(ctx); // KryonEmu
    bindMethods(ctx);
    duk_put_prop_string(ctx, -2, "KryonEmu");

    // 2. Also register under System.emu for consistency
    duk_get_prop_string(ctx, -1, "System");
    if (duk_is_object(ctx, -1)) {
        duk_push_object(ctx); // System.emu
        bindMethods(ctx);
        duk_put_prop_string(ctx, -2, "emu");
    }
    duk_pop(ctx); // pop System

    duk_pop(ctx); // pop global object
}

} // namespace KryonEmu
