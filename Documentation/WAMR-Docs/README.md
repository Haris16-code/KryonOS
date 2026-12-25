# KryonOS WebAssembly Micro Runtime (WAMR) Documentation

KryonOS integrates the **WebAssembly Micro Runtime (WAMR)** (`src/Runtime/wamr/`) alongside Duktape JavaScript, allowing apps and games to run at **5x–15x** (Fast Interpreter `.wasm`) or **20x–100x+** (AOT `.aot`) speed on ESP32-S3.

---

## Documentation Index

- **[WAMR App Development Guide](./WAMR_App_Development_Guide.md)** — Supported languages (C, C++, Rust, Zig, AssemblyScript), compiling `.wasm` and `.aot` binaries, `app.json` packaging, and memory guidelines.
- **[WAMR API Reference](./WAMR_API_Guide.md)** — Complete reference for `sdk/kryon_wasm.h` (`kryon_*` host imports: Display, Sprites, Touch, Keyboard, GPIO, PWM, I2C, Crypto, Audio, FileSystem, Network, IPC, Notifications, BLE, GPS, LocalAI).
- **[WAMR Kryon3D Engine Guide](./WAMR_Kryon3D_Engine_Guide.md)** — Using the 3D pipeline from `.wasm` / `.aot` apps.
- **[WAMR KryonEMU Engine Guide](./WAMR_KryonEMU_Engine_Guide.md)** — Controlling the Game Boy / GBC emulator core from `.wasm` / `.aot` apps.

---

## Quick Architecture Overview

| Format | Runtime Engine | Compilation Needed | Typical Use Case |
| :--- | :--- | :--- | :--- |
| `.js` | Duktape JS | None | Quick scripts, simple UI |
| `.wasm` (Non-AOT) | WAMR Fast Interpreter | Compile source → `.wasm` on PC | Universal games, 3D, DSP, C/Rust/Zig apps |
| `.aot` (AOT) | WAMR Xtensa AOT | `.wasm` → `.aot` via `wamrc --target=xtensa` | Maximum native-speed compute |

All three formats share the same KryonOS hardware engines (`TFT_eSPI`, `PWMEngine`, `I2CEngine`, `CryptoEngine`, `AudioEngine`, `FileSystem`, `BluetoothEngine`, `GPSEngine`, `AIEngine`, `KryonEmuEngine`).

### Runtime Implementation Notes (ESP32-S3 / Xtensa LX7)
- **Native ABI:** Uses `invokeNative_xtensa_gcc.S` for exact Xtensa windowed-register argument/return passing.
- **ESP-IDF Threading:** `WAMRRuntime::runFile()` executes inside a `pthread_create()` worker (24 KB stack) so `espidf_thread.c` (`pthread_self()`) works natively alongside Arduino `loopTask`.
- **8-Byte Aligned Hybrid Allocator:** `wamr_alloc()` uses `heap_caps_aligned_alloc(8, ...)` so WAMR's EMS heap works cleanly across Internal SRAM and 8 MB Octal PSRAM.
- **Sample App:** See `test/WAMR-Runtime-Apps/com.kryonos.wamrdemo/` for a working `.wasm` demo (`1,955` bytes).
