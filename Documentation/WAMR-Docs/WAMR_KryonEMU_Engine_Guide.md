# WAMR KryonEMU Engine Guide

Drive KryonOS's native console & J2ME emulator (`KryonEmuEngine`, supporting `"gb"` Game Boy DMG/CGB and `"j2me"` NanoJ2ME CLDC 1.1 / MIDP 2.0 `.jar` MIDlets) from `.wasm` or `.aot` apps.

---

## API Overview (`sdk/kryon_wasm.h`)

- **Core Discovery:** `kryon_emuGetCores(outBuf, maxLen)` (returns `"gb,j2me"`)
- **Lifecycle & Stepping:** `kryon_emuLoad(coreId, romPath)`, `kryon_emuLoadWithOptions(coreId, romPath, options)`, `kryon_emuLoadBuffer(coreId, buf, len)`, `kryon_emuLoadBufferWithOptions(coreId, buf, len, options)`, `kryon_emuUnload()`, `kryon_emuStart()`, `kryon_emuPause()`, `kryon_emuResume()`, `kryon_emuReset(hard)`, `kryon_emuStepFrame()`, `kryon_emuStepInstruction()`, `kryon_emuIsRunning()`, `kryon_emuIsPaused()`, `kryon_emuGetState()` (`0`=unloaded, `1`=loaded, `2`=running, `3`=paused, `4`=error)
- **Timing & Pacing:** `kryon_emuSetSpeed(speed)`, `kryon_emuGetSpeed()`, `kryon_emuSetFrameSkip(count)`, `kryon_emuSetTargetFPS(fps)`, `kryon_emuSetVSync(enable)`
- **Input & Touch:** `kryon_emuSetButton(btn, pressed)`, `kryon_emuSetInputMask(mask)`, `kryon_emuSetPointer(x, y, pressed)`
- **Video:** `kryon_emuSetViewport(x, y, w, h, mode)`, `kryon_emuSetRotation(deg)`, `kryon_emuScreenshot(path)`
- **Audio:** `kryon_emuSetVolume(vol)`, `kryon_emuGetVolume()`, `kryon_emuSetMute(mute)`, `kryon_emuIsMuted()`
- **Save States & SRAM:** `kryon_emuSaveState(slot)`, `kryon_emuLoadState(slot)`, `kryon_emuHasState(slot)`, `kryon_emuDeleteState(slot)`, `kryon_emuSaveSRAM()`, `kryon_emuLoadSRAM()`
- **Memory & Cheats:** `kryon_emuRead8(addr)`, `kryon_emuWrite8(addr, val)`, `kryon_emuAddCheat(code, desc)`, `kryon_emuRemoveCheat(code)`, `kryon_emuClearCheats()`

### J2ME Core (`"j2me"`) Notes
- Pass `"320x212"` (1:1 full-width crisp text), `"240x212"`, `"240x320"` (default if omitted), `"176x208"`, or `"128x160"` as `options` to `kryon_emuLoadWithOptions("j2me", path, options)`.
- Runs natively on ESP32-S3 with a 2 MB PSRAM Java heap (`NJ_MAX_HEAP=2097152`) and PSRAM-backed VM allocations.
- RMS RecordStore saves are persisted natively in `/sd/emu/j2me/rms/` (or LittleFS fallback).
- Touch input can be forwarded directly with `kryon_emuSetPointer(tx, ty, touched)`.

---

## Example: Native J2ME Launcher in WAMR

```c
#include "kryon_wasm.h"

int main(void) {
    if (!kryon_emuLoadWithOptions("j2me", "/sd/games/Snake_FULL.jar", "240x320")) {
        kryon_drawString("Failed to load .jar", 10, 10, 2);
        kryon_delay(2000);
        return 1;
    }

    kryon_emuSetViewport(0, 0, 320, 240, 1); // SCALE_ASPECT
    kryon_emuStart();

    while (!kryon_shouldExit() && kryon_emuIsRunning()) {
        int32_t tx = 0, ty = 0;
        int32_t touched = kryon_getTouch(&tx, &ty);
        kryon_emuSetPointer(tx, ty, touched);
        kryon_delay(16);
    }

    kryon_emuUnload();
    return 0;
}
```
