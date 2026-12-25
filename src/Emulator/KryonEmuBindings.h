#ifndef KRYON_EMU_BINDINGS_H
#define KRYON_EMU_BINDINGS_H

#include "../Runtime/duktape.h"

namespace KryonEmu {

class KryonEmuBindings {
public:
    static void registerBindings(duk_context *ctx);

    // 1. Core & ROM Lifecycle
    static duk_ret_t js_emu_getCores(duk_context *ctx);
    static duk_ret_t js_emu_getCoreInfo(duk_context *ctx);
    static duk_ret_t js_emu_load(duk_context *ctx);
    static duk_ret_t js_emu_loadBuffer(duk_context *ctx);
    static duk_ret_t js_emu_unload(duk_context *ctx);
    static duk_ret_t js_emu_start(duk_context *ctx);
    static duk_ret_t js_emu_pause(duk_context *ctx);
    static duk_ret_t js_emu_resume(duk_context *ctx);
    static duk_ret_t js_emu_reset(duk_context *ctx);
    static duk_ret_t js_emu_stepFrame(duk_context *ctx);
    static duk_ret_t js_emu_stepInstruction(duk_context *ctx);
    static duk_ret_t js_emu_isRunning(duk_context *ctx);
    static duk_ret_t js_emu_isPaused(duk_context *ctx);

    // 2. Timing & Frame Pacing
    static duk_ret_t js_emu_setSpeed(duk_context *ctx);
    static duk_ret_t js_emu_getSpeed(duk_context *ctx);
    static duk_ret_t js_emu_setFrameSkip(duk_context *ctx);
    static duk_ret_t js_emu_setTargetFPS(duk_context *ctx);
    static duk_ret_t js_emu_setVSync(duk_context *ctx);

    // 3. Input & Controller Mapping
    static duk_ret_t js_emu_bindKey(duk_context *ctx);
    static duk_ret_t js_emu_unbindKey(duk_context *ctx);
    static duk_ret_t js_emu_clearBindings(duk_context *ctx);
    static duk_ret_t js_emu_setButton(duk_context *ctx);
    static duk_ret_t js_emu_setInputMask(duk_context *ctx);
    static duk_ret_t js_emu_getInputMask(duk_context *ctx);
    static duk_ret_t js_emu_setAnalog(duk_context *ctx);
    static duk_ret_t js_emu_setPointer(duk_context *ctx);
    static duk_ret_t js_emu_setTurbo(duk_context *ctx);
    static duk_ret_t js_emu_onRumble(duk_context *ctx);

    // 4. Video, Display & Post-Processing
    static duk_ret_t js_emu_setViewport(duk_context *ctx);
    static duk_ret_t js_emu_setRotation(duk_context *ctx);
    static duk_ret_t js_emu_setPalette(duk_context *ctx);
    static duk_ret_t js_emu_setFilter(duk_context *ctx);
    static duk_ret_t js_emu_setBrightness(duk_context *ctx);
    static duk_ret_t js_emu_setLayerMask(duk_context *ctx);
    static duk_ret_t js_emu_getFrameBuffer(duk_context *ctx);
    static duk_ret_t js_emu_screenshot(duk_context *ctx);
    static duk_ret_t js_emu_onFrame(duk_context *ctx);

    // 5. Audio & APU Control
    static duk_ret_t js_emu_setVolume(duk_context *ctx);
    static duk_ret_t js_emu_getVolume(duk_context *ctx);
    static duk_ret_t js_emu_setMute(duk_context *ctx);
    static duk_ret_t js_emu_setSampleRate(duk_context *ctx);
    static duk_ret_t js_emu_setAudioChannels(duk_context *ctx);
    static duk_ret_t js_emu_getAudioBuffer(duk_context *ctx);

    // 6. Save States, SRAM & Rewind
    static duk_ret_t js_emu_saveState(duk_context *ctx);
    static duk_ret_t js_emu_loadState(duk_context *ctx);
    static duk_ret_t js_emu_hasState(duk_context *ctx);
    static duk_ret_t js_emu_deleteState(duk_context *ctx);
    static duk_ret_t js_emu_serializeState(duk_context *ctx);
    static duk_ret_t js_emu_unserializeState(duk_context *ctx);
    static duk_ret_t js_emu_saveSRAM(duk_context *ctx);
    static duk_ret_t js_emu_loadSRAM(duk_context *ctx);
    static duk_ret_t js_emu_enableRewind(duk_context *ctx);
    static duk_ret_t js_emu_rewind(duk_context *ctx);

    // 7. Memory Bus, Cheats & Modding
    static duk_ret_t js_emu_read8(duk_context *ctx);
    static duk_ret_t js_emu_read16(duk_context *ctx);
    static duk_ret_t js_emu_read32(duk_context *ctx);
    static duk_ret_t js_emu_write8(duk_context *ctx);
    static duk_ret_t js_emu_write16(duk_context *ctx);
    static duk_ret_t js_emu_write32(duk_context *ctx);
    static duk_ret_t js_emu_readRange(duk_context *ctx);
    static duk_ret_t js_emu_writeRange(duk_context *ctx);
    static duk_ret_t js_emu_searchMemory(duk_context *ctx);
    static duk_ret_t js_emu_addCheat(duk_context *ctx);
    static duk_ret_t js_emu_removeCheat(duk_context *ctx);
    static duk_ret_t js_emu_toggleCheat(duk_context *ctx);
    static duk_ret_t js_emu_clearCheats(duk_context *ctx);
    static duk_ret_t js_emu_watchMemory(duk_context *ctx);
    static duk_ret_t js_emu_unwatchMemory(duk_context *ctx);

    // 8. Link Cable / Multiplayer Networking
    static duk_ret_t js_emu_linkStart(duk_context *ctx);
    static duk_ret_t js_emu_linkStop(duk_context *ctx);
    static duk_ret_t js_emu_linkStatus(duk_context *ctx);
    static duk_ret_t js_emu_onLinkByte(duk_context *ctx);

    // 9. Cartridge Hardware, RTC & Diagnostics
    static duk_ret_t js_emu_getRomInfo(duk_context *ctx);
    static duk_ret_t js_emu_setRTC(duk_context *ctx);
    static duk_ret_t js_emu_setLightSensor(duk_context *ctx);
    static duk_ret_t js_emu_getRegisters(duk_context *ctx);
    static duk_ret_t js_emu_getStats(duk_context *ctx);
    static duk_ret_t js_emu_onError(duk_context *ctx);
};

} // namespace KryonEmu

#endif // KRYON_EMU_BINDINGS_H
