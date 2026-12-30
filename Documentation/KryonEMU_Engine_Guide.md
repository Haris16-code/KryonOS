# KryonEMU Engine - Native Retro Console Emulation Guide

Welcome to the **KryonEMU Engine Guide** for KryonOS. KryonEMU is a high-performance native C++ retro gaming and console emulation subsystem integrated into KryonOS firmware and exposed to JavaScript via the global `KryonEmu` (and `System.emu`) namespace.

---

## 1. Architecture & Capabilities

KryonEMU is designed specifically for embedded microcontrollers (ESP32 and ESP32-S3), leveraging hardware features to run classic consoles at full speed:

- **Hardware Acceleration**: Executes CPU, PPU, and APU emulation natively in C++ with zero JavaScript interpreter overhead during frame execution.
- **Game Boy (DMG/CGB) Core (`"gb"`)**: Fully supported out-of-the-box with accurate SM83 opcode execution, scanline-based PPU rendering, and MBC1/2/3/5 cartridge banking.
- **J2ME MIDP 2.0 / CLDC 1.1 Core (`"j2me"`)**: Native `nano_j2me` Java ME runtime running `.jar` MIDlets directly in Xtensa machine code with PSRAM Java heap, RMS RecordStore persistence (`/sd/emu/j2me/rms/`), touch/pointer input (`setPointer`), and configurable screen presets (`"240x320"`, `"320x212"`, `"240x212"`, `"176x208"`, `"128x160"`).
- **Synchronized 4-Channel Audio**: Synthesizes 16-bit stereo PCM audio (Square 1, Square 2, Wave, and Noise channels) at 32 kHz.
- **Battery-Backed Save RAM (.sav)**: Automatically saves cartridge SRAM to LittleFS or SD card when battery-backed carts are unloaded.
- **Instant Save States**: Full machine state serialization into fast multi-slot state files (`.state`) or in-memory `Uint8Array` buffers.
- **Zero-Latency Controls**: Direct physical keybindings mapped from hardware keys (`BoardKey`) to emulated joypad buttons in C++, plus full support for virtual touchscreen buttons.
- **Display Scaling & Post-Processing**: Includes `"nearest"`, `"aspect_fit"`, `"integer"`, and `"stretch"` scaling modes, with optional CRT scanline, LCD grid, or ghosting shaders.

---

## 2. API Reference

All methods are accessible under the global `KryonEmu` object or via `System.emu`.

### 2.1 Core & ROM Lifecycle

#### `KryonEmu.getCores()`
- **Returns:** `Array<String>` - Available compiled native core names (e.g. `["gb", "j2me"]`).

#### `KryonEmu.getCoreInfo(core)`
- **Parameters:** `core` (String) - e.g. `"gb"` or `"j2me"`.
- **Returns:** `Object` - `{ name, version, supportedExtensions, nativeWidth, nativeHeight, fps }`.

#### `KryonEmu.load(core, romPath, [options])`
- **Parameters:**
  - `core` (String): Target core (`"gb"` or `"j2me"`).
  - `romPath` (String): Absolute path to ROM / `.jar` file on `/sd/` or LittleFS.
  - `options` (String, optional): Core-specific configuration flags. For `"j2me"`, pass virtual screen dimensions such as `"240x320"` (default), `"320x212"`, `"240x212"`, `"176x208"`, or `"128x160"`.
- **Returns:** `Boolean` - `true` if ROM / MIDlet was loaded and parsed successfully.

#### `KryonEmu.loadBuffer(core, arrayBuffer, [options])`
- **Parameters:**
  - `core` (String): Target core.
  - `arrayBuffer` (ArrayBuffer or Uint8Array): In-memory ROM image.
- **Returns:** `Boolean`.

#### `KryonEmu.unload()`
- **Description:** Halts emulation, automatically flushes battery-backed SRAM to `.sav`, and frees PSRAM memory.

#### `KryonEmu.start()`
- **Description:** Launches the background FreeRTOS emulation worker task on Core 1.
- **Returns:** `Boolean` - `false` if no game is loaded, or if there is too little internal memory for the task. WiFi and Bluetooth take a lot of it.

#### `KryonEmu.pause()` / `KryonEmu.resume()`
- **Description:** Halts or resumes CPU/PPU execution while keeping the display glass frame intact.

#### `KryonEmu.reset(hardReset)`
- **Parameters:** `hardReset` (Boolean) - `false` for soft CPU reset, `true` for full cold boot.

#### `KryonEmu.stepFrame()`
- **Returns:** `Boolean` - Executes exactly one video frame (~70,224 cycles) and blits output to the display.

#### `KryonEmu.stepInstruction()`
- **Returns:** `Boolean` - Executes a single CPU opcode (for debuggers).

#### `KryonEmu.isRunning()` / `KryonEmu.isPaused()`
- **Returns:** `Boolean`.

---

### 2.2 Timing, Speed & Frame Pacing

#### `KryonEmu.setSpeed(multiplier)`
- **Parameters:** `multiplier` (Number) - `1.0` (normal 60 FPS), `2.0` (2x fast-forward), `0.5` (slow-motion), or `0` (uncapped).

#### `KryonEmu.getSpeed()`
- **Returns:** `Number` - Current speed multiplier.

#### `KryonEmu.setFrameSkip(count)`
- **Parameters:** `count` (Integer) - Number of PPU scanline renders to skip per emulated frame.

#### `KryonEmu.setTargetFPS(fps)`
- **Parameters:** `fps` (Number) - Overrides target refresh rate (default `59.73`).

#### `KryonEmu.setVSync(enabled)`
- **Parameters:** `enabled` (Boolean) - Enables/disables display synchronization.

---

### 2.3 Input & Controller Mapping

#### Built-In Button Constants
```javascript
KryonEmu.BTN_UP      // 0x0001
KryonEmu.BTN_DOWN    // 0x0002
KryonEmu.BTN_LEFT    // 0x0004
KryonEmu.BTN_RIGHT   // 0x0008
KryonEmu.BTN_A       // 0x0010
KryonEmu.BTN_B       // 0x0020
KryonEmu.BTN_SELECT  // 0x0040
KryonEmu.BTN_START   // 0x0080
KryonEmu.BTN_X       // 0x0100
KryonEmu.BTN_Y       // 0x0200
KryonEmu.BTN_L       // 0x0400
KryonEmu.BTN_R       // 0x0800
```

#### Default In-Game Controls

| Input Device | Action / Game Boy Key | Physical Key / Input Gesture |
| :--- | :--- | :--- |
| **Physical Keyboard** | **D-Pad Up / Down** | `W` / `S` or Arrow Up / Arrow Down (also T-Deck Alt `1` / `4`) |
| | **D-Pad Left / Right** | `A` / `D` or Arrow Left / Arrow Right (also T-Deck Alt `*` / `5`) |
| | **Button A** | `K`, `L`, `X`, `I`, or `O` |
| | **Button B** | `J`, `H`, `Z`, `B`, or `U` |
| | **START** | `Enter` / `Return` or `N` |
| | **SELECT** | `Space`, `Tab`, `C`, or `V` |
| | **Quick Menu** | `Esc`, `Backspace`, `Q`, or `M` |
| | **Fast-Forward (2x)** | `F` |
| | **Palette Cycle** | `P` |
| **LilyGO Trackball** | **D-Pad Direction** | Roll Trackball Up, Down, Left, Right (dominant-axis filtered) |
| | **Button A (Zero-Latency)** | Hold or Click Trackball center button down (direct GPIO) |
| **Touchscreen** | **Virtual D-Pad** | Tap / hold left third of screen (`X < 110px`) |
| | **Virtual Button A** | Tap / hold upper-right zone (`X > 210px`, `Y: 28–135px`) |
| | **Virtual Button B** | Tap / hold lower-right zone (`X > 210px`, `Y ≥ 135px`) |
| | **SELECT / START** | Bottom-center (`Y > 175px`: left=Select, right=Start) or tap center screen for Start |
| | **Quick Menu** | Tap top-center header bar (`X: 110–210px`, `Y ≤ 26px`) |
| | **Exit Game** | Tap top-right `[ X ]` button (`X ≥ 280px`, `Y ≤ 28px`) |

#### `KryonEmu.bindKey(hwKeyCode, emuButton, [port=0])`
- **Description:** Directly maps a physical hardware key (from `BoardKey`) to an emulated button.

#### `KryonEmu.unbindKey(hwKeyCode)` / `KryonEmu.clearBindings()`
- **Description:** Removes hardware button bindings.

#### `KryonEmu.setButton(emuButton, pressed, [port=0])`
- **Description:** Programmatically triggers virtual buttons (for touchscreens or companion apps).

#### `KryonEmu.setInputMask(bitmask, [port=0])`
- **Parameters:** `bitmask` (Integer) - Composite button bitmask (e.g. `KryonEmu.BTN_A | KryonEmu.BTN_RIGHT`).

#### `KryonEmu.getInputMask([port=0])`
- **Returns:** `Integer` - Currently active joypad bitmask.

#### `KryonEmu.setPointer(x, y, pressed)`
- **Parameters:** `x` (Integer), `y` (Integer), `pressed` (Boolean) - Forwards screen touch/pointer coordinates into pointer-capable cores such as `"j2me"`.

#### `KryonEmu.setTurbo(emuButton, hz, [port=0])`
- **Description:** Configures native C++ auto-fire toggling at `hz` presses per second (e.g. 10 Hz).

---

### 2.4 Video, Display & Post-Processing

#### Scale Modes
```javascript
KryonEmu.SCALE_NEAREST  // 0 - Nearest neighbor
KryonEmu.SCALE_ASPECT   // 1 - Aspect-fit (centered with black bars)
KryonEmu.SCALE_INTEGER  // 2 - 1x or 2x integer scaling
KryonEmu.SCALE_STRETCH  // 3 - Stretched to fill full viewport
```

#### `KryonEmu.setViewport(x, y, width, height, scaleMode)`
- **Parameters:**
  - `x`, `y`, `width`, `height`: Destination display bounds.
  - `scaleMode`: Mode string (`"aspect_fit"`, `"stretch"`, `"integer"`) or constant.

#### `KryonEmu.setPalette(colorsArray)`
- **Parameters:** `colorsArray` (Array of 4 RGB565 Integers) - Custom Game Boy DMG palette:
  - `[0]`: Lightest (white/cream)
  - `[1]`: Light gray / light green
  - `[2]`: Dark gray / dark green
  - `[3]`: Darkest (black/navy)

#### `KryonEmu.setFilter(filterType)`
- **Parameters:** `filterType` - `"none"`, `"scanlines"`, `"lcd_grid"`, `"ghosting"`.

#### `KryonEmu.setBrightness(percent)`
- **Parameters:** `percent` (0 to 200, default 100).

#### `KryonEmu.getFrameBuffer()`
- **Returns:** `Uint16Array` - Direct memory view into the active 160x144 RGB565 framebuffer.

#### `KryonEmu.screenshot(filePath)`
- **Parameters:** `filePath` (String) - Path where a 24-bit uncompressed `.bmp` file is saved.

---

### 2.5 Audio & APU Control

#### `KryonEmu.setVolume(percent)`
- **Parameters:** `percent` (0 to 100).

#### `KryonEmu.setMute(muted)`
- **Parameters:** `muted` (Boolean).

#### `KryonEmu.setAudioChannels(channelMask)`
- **Parameters:** `channelMask` (Integer) - Bitmask of enabled APU channels:
  - `0x01`: Channel 1 (Pulse 1)
  - `0x02`: Channel 2 (Pulse 2)
  - `0x04`: Channel 3 (Custom Wave)
  - `0x08`: Channel 4 (White Noise)

#### `KryonEmu.getAudioBuffer()`
- **Returns:** `Int16Array` - Recent 16-bit stereo PCM audio samples.

> [!NOTE]
> **Hardware I2S Audio Streaming**:
> On supported hardware (such as LilyGO T-Deck Plus), raw 32,768 Hz 16-bit audio is streamed directly to the on-board I2S DAC / Class-D amplifier (`AudioEngine::writeRaw`). The audio pipeline automatically performs stereo-to-mono downmixing with digital makeup gain and duplicates the mono audio across both I2S channel slots, guaranteeing full volume on single-speaker devices regardless of game panning or hardware channel strapping. Furthermore, blocking I2S writes pace the emulation loop to the hardware DAC clock (~59.7 FPS) for stutter-free audio and video.

---

### 2.6 Save States, SRAM & Rewind

#### `KryonEmu.saveState(slotOrPath)` / `KryonEmu.loadState(slotOrPath)`
- **Parameters:** `slotOrPath` (String) - Slot index `"0"`–`"9"` or custom file path.
- **Returns:** `Boolean`.

#### `KryonEmu.hasState(slotOrPath)` / `KryonEmu.deleteState(slotOrPath)`
- **Returns:** `Boolean`.

#### `KryonEmu.serializeState()`
- **Returns:** `Uint8Array` - Serialized machine state for syncing over BLE or WiFi.

#### `KryonEmu.unserializeState(uint8Array)`
- **Parameters:** `uint8Array` (Uint8Array) - Restores full machine state from memory.

#### `KryonEmu.saveSRAM()` / `KryonEmu.loadSRAM()`
- **Description:** Explicitly writes or reads battery-backed cartridge save files (`.sav`).

---

### 2.7 Memory Bus, Cheats & Modding

#### `KryonEmu.read8(addr)` / `KryonEmu.write8(addr, value)`
- Reads or writes an unsigned 8-bit byte on the console memory bus.

#### `KryonEmu.readRange(addr, length)` / `KryonEmu.writeRange(addr, uint8Array)`
- Bulk memory block operations returning or taking `Uint8Array`.

#### `KryonEmu.searchMemory(value, byteWidth, [compareMode="exact"])`
- Scans emulated WRAM for matching values in native C++ (returns matching addresses).

#### `KryonEmu.addCheat(code, [description])`
- **Parameters:** `code` (String) - GameShark (`01XXYYZZ`) or Game Genie code.

#### `KryonEmu.removeCheat(code)` / `KryonEmu.toggleCheat(code, enabled)` / `KryonEmu.clearCheats()`

---

### 2.8 Cartridge Hardware & Telemetry

#### `KryonEmu.getRomInfo()`
- **Returns:** `Object`:
  ```javascript
  {
      title: "POKEMON RED",
      region: "WORLD",
      mapper: "MBC3+RTC",
      romSizeKB: 1024,
      ramSizeKB: 32,
      hasBattery: true,
      hasRtc: false,
      crc32: 0x12345678,
      sha1: "..."
  }
  ```

#### `KryonEmu.setRTC(unixTimestamp)`
- Sets cartridge Real-Time Clock for games like Pokémon Gold/Silver.

#### `KryonEmu.getRegisters()`
- Returns register snapshot `{ A, F, BC, DE, HL, SP, PC, flags: { Z, N, H, C } }`.

#### `KryonEmu.getStats()`
- **Returns:** `{ fps, coreFps, frameTimeUs, dmaTimeUs, cpuLoadPercent, psramUsedKB, freePsramKB }`.

---

## 3. Example JavaScript Code

### 3.1 Basic Emulation Script
```javascript
// 1. Load Game Boy ROM from SD Card
if (KryonEmu.load("gb", "/sd/roms/tetris.gb")) {
    // 2. Configure 320x240 Aspect-Fit Display
    KryonEmu.setViewport(0, 0, 320, 240, KryonEmu.SCALE_ASPECT);

    // 3. Set Classic DMG Pea Soup Green Palette
    KryonEmu.setPalette([0x9E70, 0x8648, 0x4B68, 0x1A44]);

    // 4. Run Game Loop
    while (true) {
        // Step 1 Frame (PPU + APU + Blit)
        KryonEmu.stepFrame();

        // Read Hardware Keyboard or Touch
        if (System.keyboard && System.keyboard.hasKey()) {
            var k = System.keyboard.getKey();
            if (k === 27) break; // Exit on ESC
        }
    }

    KryonEmu.unload();
}
```
