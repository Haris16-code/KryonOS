# WAMR App Development Guide

Build high-performance **`.wasm`** (non-AOT Fast Interpreter) and **`.aot`** (Xtensa Ahead-of-Time) apps for KryonOS v4.0.1.

> **Architecture Note (ESP32-P4 RISC-V):** On RISC-V boards (such as `guition-jc4880p443c`), Xtensa `.aot` binaries automatically fall back to the sibling `.wasm` file when present. Keep `.wasm` alongside `.aot` in app packages for cross-architecture compatibility.

---

## 1. Supported Languages & Toolchain

Any language that compiles to standard WebAssembly without a heavy garbage-collected runtime works great on ESP32-S3:
- **C / C++** (`wasi-sdk` or `clang --target=wasm32`) — *Recommended* (tiny binaries, zero GC, direct `sdk/kryon_wasm.h` support)
- **Rust** (`cargo build --target wasm32-unknown-unknown --release`)
- **Zig** (`zig build-exe -target wasm32-freestanding`)
- **AssemblyScript** (TypeScript-like syntax compiled to `.wasm`)

### Required Downloads & Examples
- **WASI SDK (C/C++ Compiler):** Download the latest **wasi-sdk** for C and C++ app development from [WebAssembly/wasi-sdk Releases](https://github.com/WebAssembly/wasi-sdk/releases).
- **Xtensa AOT Compiler (`wamrc`, Optional):** If you want to build `.aot` apps for ESP32-S3, download `wamrc` from [Haris16-code/wamrc-xtensa-windows Releases](https://github.com/Haris16-code/wamrc-xtensa-windows/releases).
- **Example Apps & Source Code:** Browse complete WAMR apps and games with full source code in [`test/WAMR-Runtime-Apps`](../../test/WAMR-Runtime-Apps).

---

## 2. Hello World Example (`main.c`)

```c
#include "kryon_wasm.h"

#define TFT_BLACK 0x0000
#define TFT_CYAN  0x07FF
#define TFT_WHITE 0xFFFF

int main(void) {
    kryon_fillScreen(TFT_BLACK);
    kryon_setTextColor(TFT_CYAN, TFT_BLACK);
    kryon_drawString("Hello KryonOS!", 20, 80, 4);

    kryon_setTextColor(TFT_WHITE, TFT_BLACK);
    kryon_drawString("Running on WAMR", 20, 120, 2);

    int32_t tx = 0, ty = 0;
    while (!kryon_shouldExit()) {
        if (kryon_getTouch(&tx, &ty)) {
            kryon_fillRect(tx - 3, ty - 3, 6, 6, TFT_CYAN);
        }
        kryon_delay(16);
    }
    return 0;
}
```

---

## 3. Compiling to `.wasm` (Non-AOT Fast Interpreter)

Using **wasi-sdk** (`clang` / `clang++`) on Linux/macOS or Windows (set `WASI_SDK` to your `wasi-sdk` install directory):

### C Application (`main.c` -> `main.wasm`)
```bash
clang --target=wasm32-wasip1 --sysroot="$WASI_SDK/share/wasi-sysroot" \
  -Os -mcpu=mvp -mno-bulk-memory -mno-bulk-memory-opt -mno-reference-types \
  -nostdlib -Wl,--no-entry -Wl,--export=main -Wl,--allow-undefined \
  -Wl,-z,stack-size=16384 -I./sdk main.c -o main.wasm
```

### C++ Application (`main.cpp` -> `main.wasm`)
```bash
clang++ --target=wasm32-wasip1 --sysroot="$WASI_SDK/share/wasi-sysroot" \
  -Os -std=c++17 -fno-exceptions -mcpu=mvp -mno-bulk-memory \
  -mno-bulk-memory-opt -mno-reference-types \
  -Wl,--no-entry -Wl,--export=main -Wl,--allow-undefined \
  -Wl,-z,stack-size=16384 -Wl,--strip-all -I./sdk main.cpp -o main.wasm
```
> **PowerShell Note:** Quote linker flags containing commas (e.g. `"-Wl,--no-entry"`, `"-Wl,--export=main"`, `"-Wl,--allow-undefined"`, `"-Wl,-z,stack-size=16384"`).

---

## 4. Compiling `.wasm` -> `.aot` (Xtensa Ahead-of-Time)

If you want to build an AOT app, download `wamrc` (Xtensa LLVM AOT compiler) from [Haris16-code/wamrc-xtensa-windows Releases](https://github.com/Haris16-code/wamrc-xtensa-windows/releases) and compile your `.wasm` binary to native ESP32-S3 Xtensa machine code:

```bash
wamrc --target=xtensa --cpu=esp32s3 --target-abi=eabi \
  --opt-level=2 --size-level=3 -o main.aot main.wasm
```
> For larger AOT apps, use `--opt-level=1 --size-level=3` to minimize Internal IRAM usage.

### Choosing `.wasm` vs. `.aot` on ESP32-S3
- **Non-AOT (`.wasm`) is fast for most tasks:** WAMR's Fast Interpreter executes `.wasm` from **PSRAM** and is fast enough for most high-performance tasks (UI, 2D games, networking, general logic) with no IRAM pressure.
- **When to use `.aot` (Keep Binary < 45 KB):** Use `.aot` only when your app needs heavy, complex math speed (3D math/physics/lighting, software raycasters, emulators, DSP). Keep the `.aot` binary size **less than 45 KB** because `.aot` native code loads into **Internal IRAM** of the ESP32 rather than PSRAM.
- **Highly Recommended — Compile Both `.wasm` and `.aot`:** Even if your app prioritizes `.aot` (`"main": "main.aot"`), it is **highly recommended** to compile and bundle **both** non-AOT (`.wasm`) and AOT (`.aot`) in your app folder. If enough free Internal RAM is not available at launch, KryonOS automatically shows a prompt allowing the user to **Run `.wasm`** immediately or **Restart OS** to free RAM.
- **WiFi / Networking & `.aot` Internal SRAM:** Running `.aot` does **not** disable WiFi, but `.aot` native code is allocated from Internal SRAM (`MALLOC_CAP_EXEC`), which shares the same physical SRAM pool as WiFi/LwIP DMA and `HTTPClient` socket buffers. If a large `.aot` binary leaves too little Internal SRAM, network calls (`netGet` / `netDownloadFile`) can fail to connect — prefer `.wasm` for network-heavy apps.

---

## 5. Packaging (`app.json`) & Installing

Place `main.wasm` (or `main.aot`) and `app.json` in your app folder:

```json
{
    "name": "Hello WAMR",
    "packageName": "com.example.hellowamr",
    "version": "1.0.0",
    "author": "Your Name",
    "type": "Application",
    "api_level": 4,
    "main": "main.wasm",
    "icon": "assets/icon.raw",
    "iconBg": "#1E88E5"
}
```

### App Icons (`icon` & `iconBg` — Highly Recommended)
Both **`"icon"`** and **`"iconBg"`** in `app.json` are **highly recommended** (with automatic OS fallbacks if omitted):
- **`icon`**: Relative path inside your app folder to a `64×64` (or `48×48` / `32×32`) Raw 16-bit little-endian RGB565 `.raw` (`8,192` bytes) or `K565` `.bin` file. Pixel value `0x0000` is transparent. KryonOS automatically downscales `64×64` icons once on load to fit `480×320`, `320×240`, `240×320`, and `240×135` displays.
- **`iconBg`**: Hex background color for the Android squircle tile behind the icon (`#RRGGBB`, `0xRRGGBB`, `RRGGBB`, or `#RGB`).
- **OS Fallbacks**: If `icon` is omitted, KryonOS probes `icon.raw`, `icon.bin`, `assets/icon.raw`, `assets/icon.bin`, and otherwise draws a colored OS squircle monogram. If `iconBg` is omitted, KryonOS uses a deterministic accent color fallback.
- **Convert PNG/JPG/SVG to `.raw`**:
  ```bash
  python tools/icon_to_rgb565.py my_icon.png assets/icon.raw
  python tools/icon_to_rgb565.py my_glyph.png assets/icon.raw --pad 8
  ```

You can either:
- Install the folder via **App Installer** (validates `app.json` and the `\0asm` / `\0aot` binary header), or
- Run a standalone `.wasm` or `.aot` file directly from the **App Installer** file browser.

---

## 6. Sandbox & Runtime Permissions

WAMR apps use the same KryonOS Permission Manager as JS apps:
- **App Sandbox (`s_sandboxRoot`):** Reading/writing files inside your app's own folder is always allowed immediately with no prompt.
- **Storage Permission:** Accessing paths outside your app folder (such as `/sd/` or `/local/apps/`) triggers the native **Storage Permission** modal (**Allow Always**, **Allow Once**, or **Deny**) on first access, then caches the approval in RAM for the session. Protected OS directories (`FileSystem::isSystemPath()`) remain blocked.
- **Location Permission:** Calling GPS functions (`kryon_gpsEnable`, `kryon_gpsGetLocation`, `kryon_gpsHasFix`, `kryon_gpsGetStatus`) triggers the native **Location Permission** modal on first use.

---

## 7. Custom Home Launcher (`.wasm` Only)

WAMR Non-AOT (`.wasm`) apps can act as a custom Home Launcher by setting `"role": "home_launcher"` and `"main": "main.wasm"` in `app.json`:
- Users can select it in **Settings → Apps → Default apps → Home app**, or the app can request it via `kryon_sysRoleRequest("home_launcher")`.
- **OS Boot Pre-Cache & Screen Timeout:** KryonOS displays a native boot progress bar, pre-caches `sysAppsList()` in RAM before starting the custom launcher, and enforces `SettingsUI::getDisplayTimeoutSec()` display sleep/wake while the launcher is active.
- **Safe Mode Escape Hatch:** Holding the top-left corner of the touchscreen or a hardware key during boot restores `KryonOS Default`.
