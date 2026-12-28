# KryonOS WAMR API Reference (`sdk/kryon_wasm.h`)

Welcome to the **KryonOS WebAssembly Micro Runtime (WAMR) API Reference**. This manual documents the runtime architecture, calling conventions, memory/sandbox rules, and every native host function exposed by the KryonOS C++ kernel to `.wasm` and `.aot` applications via `sdk/kryon_wasm.h`.

> For Kryon3D and KryonEMU deep-dives, see also [WAMR_Kryon3D_Engine_Guide.md](WAMR_Kryon3D_Engine_Guide.md) and [WAMR_KryonEMU_Engine_Guide.md](WAMR_KryonEMU_Engine_Guide.md). For build instructions (`wasi-sdk` & `wamrc`), see [WAMR_App_Development_Guide.md](WAMR_App_Development_Guide.md).

---
## KryonOS WAMR Runtime Version
### Firmware Version: v4.1.0
### API Level: 4
---

## 1. Runtime Architecture & Calling Conventions

### 1.1 Execution Modes
- **WAMR Fast Interpreter (`.wasm`)**: Runs WebAssembly bytecode in PSRAM (`WASM_ENABLE_FAST_INTERP=1`). Zero Internal IRAM pressure; ideal for general apps, UI, networking, and custom Home Launchers.
- **Ahead-of-Time Native (`.aot`)**: Compiled via `wamrc` to native Xtensa (ESP32-S3) or RISC-V (ESP32-P4) machine code (`WASM_ENABLE_AOT=1`). Loaded into executable Internal IRAM (`MALLOC_CAP_EXEC`) for 5×–15× faster math/DSP loops. If Internal IRAM is insufficient at launch, KryonOS offers an automatic fallback to a sibling `main.wasm` when present.

### 1.2 Host Module & `sdk/kryon_wasm.h`
All host functions are imported from WebAssembly module `"kryon"` using:
```c
#define KRYON_IMPORT(name) __attribute__((import_module("kryon"), import_name(name)))
```
Every C/C++ wrapper is prefixed with `kryon_` (e.g., `kryon_millis()`, `kryon_fillScreen()`). Rust, Zig, or AssemblyScript projects can declare matching `extern "C"` imports from module `"kryon"`.

### 1.3 String & Buffer Conventions
- **String output parameters (`char* outBuf, uint32_t maxLen`)**: Host functions safely bounds-check linear memory via `wasm_runtime_validate_app_addr`, null-terminate `outBuf`, and return the number of bytes written (`>= 0`, or `-1` on invalid pointer / error).
- **Boolean return values (`int32_t`)**: `1` = `true` / success, `0` = `false` / failure (unless specified otherwise, e.g., negative error codes `-1`).
- **Colors (`uint32_t color`)**: 16-bit RGB565 packed into the lower 16 bits (`0x0000`–`0xFFFF`). Use `kryon_color565(r, g, b)` to convert 8-bit RGB channels.
- **Main Loop & Exit**: Always poll `kryon_shouldExit()` in your main loop and call `kryon_delay(ms)` each frame so the OS stays responsive and watchdog timers are fed.

---

## 2. System, Time & Logging

#### `kryon_millis()` — import `"millis"`
- **Signature:** `uint32_t kryon_millis(void)`
- **Returns:** `uint32_t` — Milliseconds since device boot.

#### `kryon_micros()` — import `"micros"`
- **Signature:** `uint32_t kryon_micros(void)`
- **Returns:** `uint32_t` — Microseconds since device boot (rolls over every ~71.5 minutes).

#### `kryon_delay(ms)` — import `"delay"`
- **Signature:** `void kryon_delay(uint32_t ms)`
- **Description:** Pauses execution for `ms` milliseconds and yields to the FreeRTOS scheduler. Call every frame in interactive loops.

#### `kryon_delayMicroseconds(us)` — import `"delayMicroseconds"`
- **Signature:** `void kryon_delayMicroseconds(uint32_t us)`
- **Description:** High-resolution busy-wait delay in microseconds.

#### `kryon_shouldExit()` — import `"shouldExit"`
- **Signature:** `int32_t kryon_shouldExit(void)`
- **Returns:** `1` when the user taps the top-right `[X]` OS exit zone or presses the board back/exit trigger; `0` otherwise.

#### `kryon_exit()` — import `"exit"`
- **Signature:** `void kryon_exit(void)`
- **Description:** Cleanly terminates the running `.wasm` or `.aot` app and returns to KryonOS.

#### `kryon_print(msg)` — import `"print"`
- **Signature:** `void kryon_print(const char* msg)`
- **Description:** Prints a debug message to the USB Serial console.

#### `kryon_getOSVersion(outBuf, maxLen)` — import `"getOSVersion"`
- **Signature:** `int32_t kryon_getOSVersion(char* outBuf, uint32_t maxLen)`
- **Returns:** Length written (e.g., `"4.1.0"`).

#### `kryon_getAPILevel()` — import `"getAPILevel"`
- **Signature:** `int32_t kryon_getAPILevel(void)`
- **Returns:** Current KryonOS API level integer (`4`).

#### `kryon_restart()` — import `"restart"`
- **Signature:** `void kryon_restart(void)`
- **Description:** Reboots the ESP32 (`ESP.restart()`).

#### `kryon_getTime(outBuf, maxLen)` / `kryon_getDate(outBuf, maxLen)` — imports `"getTime"`, `"getDate"`
- **Signatures:**
  - `int32_t kryon_getTime(char* outBuf, uint32_t maxLen)`
  - `int32_t kryon_getDate(char* outBuf, uint32_t maxLen)`
- **Description:** Writes the current formatted local time or date string into `outBuf`.

#### `kryon_getYear()` / `kryon_getMonth()` / `kryon_getDay()` / `kryon_getSeconds()`
- **Signatures:**
  - `int32_t kryon_getYear(void)`
  - `int32_t kryon_getMonth(void)`
  - `int32_t kryon_getDay(void)`
  - `int32_t kryon_getSeconds(void)`
- **Description:** Returns numeric RTC/NTP calendar components.

---

## 3. Display, Sprites, Text & Images

### 3.1 Screen Info & Offscreen Sprite Double Buffering
#### `kryon_screenWidth()` / `kryon_screenHeight()` — imports `"screenWidth"`, `"screenHeight"`
- **Signatures:** `int32_t kryon_screenWidth(void)` / `int32_t kryon_screenHeight(void)`
- **Returns:** Live display width/height in pixels (e.g., `320×240`, `480×320`, `800×480`).

#### `kryon_createSprite(w, h)` — import `"createSprite"`
- **Signature:** `int32_t kryon_createSprite(int32_t w, int32_t h)`
- **Returns:** `1` on success, `0` if allocation fails.
- **Description:** Allocates an offscreen `TFT_eSprite` framebuffer (16-bit RGB565 when PSRAM/heap permits, automatically falling back to 8-bit if constrained). Call `kryon_bindSprite(1)` to route drawing calls to it.

#### `kryon_bindSprite(enable)` — import `"bindSprite"`
- **Signature:** `void kryon_bindSprite(int32_t enable)`
- **Description:** `enable = 1` directs all 2D drawing and image calls into the offscreen sprite; `enable = 0` targets the TFT directly.

#### `kryon_pushSprite(x, y)` — import `"pushSprite"`
- **Signature:** `void kryon_pushSprite(int32_t x, int32_t y)`
- **Description:** Flushes the offscreen sprite to the physical display at `(x, y)` in one flicker-free SPI/RGB/DSI transfer.

#### `kryon_deleteSprite()` — import `"deleteSprite"`
- **Signature:** `void kryon_deleteSprite(void)`
- **Description:** Frees the offscreen sprite memory. Always call before exit if you created a sprite.

### 3.2 2D Primitives & Text
- `void kryon_fillScreen(uint32_t color)` / `void kryon_clear(uint32_t color)` — Fill entire screen/sprite with RGB565 `color`.
- `void kryon_drawPixel(int32_t x, int32_t y, uint32_t color)`
- `void kryon_drawFastHLine(int32_t x, int32_t y, int32_t w, uint32_t color)` / `void kryon_drawFastVLine(int32_t x, int32_t y, int32_t h, uint32_t color)`
- `void kryon_drawLine(int32_t x0, int32_t y0, int32_t x1, int32_t y1, uint32_t color)`
- `void kryon_drawRect(int32_t x, int32_t y, int32_t w, int32_t h, uint32_t color)` / `void kryon_fillRect(...)`
- `void kryon_drawRoundRect(int32_t x, int32_t y, int32_t w, int32_t h, int32_t r, uint32_t color)` / `void kryon_fillRoundRect(...)`
- `void kryon_drawCircle(int32_t x, int32_t y, int32_t r, uint32_t color)` / `void kryon_fillCircle(...)`
- `void kryon_drawTriangle(int32_t x0, int32_t y0, int32_t x1, int32_t y1, int32_t x2, int32_t y2, uint32_t color)` / `void kryon_fillTriangle(...)`
- `void kryon_setTextColor(uint32_t fg, uint32_t bg)` — Set foreground and background RGB565 text colors.
- `void kryon_setTextSize(int32_t size)` — Set text scale multiplier (`1`+).
- `void kryon_drawString(const char* text, int32_t x, int32_t y, int32_t font)` — Render text at `(x, y)` using `TFT_eSPI` font ID (`1`, `2`, `4`, etc.).
- `uint32_t kryon_color565(int32_t r, int32_t g, int32_t b)` — Pack 8-bit `r, g, b` (`0..255`) into 16-bit RGB565.

### 3.3 Images (Sandboxed Paths)
All image paths pass through the app sandbox and Storage Permission check:
- `int32_t kryon_drawImage(const char* path, int32_t x, int32_t y, int32_t scale)` — Auto-detects PNG/JPG/BMP/RAW and draws at `(x, y)`.
- `int32_t kryon_drawPNG(const char* path, int32_t x, int32_t y, int32_t alpha)` — Decode & render PNG (`alpha != 0` enables alpha blending).
- `int32_t kryon_drawJPG(const char* path, int32_t x, int32_t y, int32_t scale)` — Decode & render JPEG with integer downscale factor.
- `int32_t kryon_drawBMP(const char* path, int32_t x, int32_t y)` — Render uncompressed BMP.
- `int32_t kryon_getImageInfo(const char* path, int32_t* outW, int32_t* outH)` — Query image dimensions (`1` on success, `0` on failure).

### 3.4 Kryon3D Engine
See [WAMR_Kryon3D_Engine_Guide.md](WAMR_Kryon3D_Engine_Guide.md) for complete documentation of all 29 `kryon_*3D` functions:
`begin3D`, `clear3D`, `end3D`, `setCamera3D`, `setLight3D`, `setFog3D`, `drawLine3D`, `drawTriangle3D`, `fillTriangle3D`, `drawCube3D`, `drawBillboard3D`, `getWidth3D`, `getHeight3D`, `enableZBuffer3D`, `setClipPlanes3D`, `loadTexture3D`, `createTexture3D`, `freeTexture3D`, `bindTexture3D`, `fillTexturedTriangle3D`, `drawTexturedCube3D`, `setShadingMode3D`, `setPointLight3D`, `createMesh3D`, `drawModel3D`, `freeMesh3D`, `drawSkybox3D`, `drawSkyGradient3D`, `raycastAABB3D`.

---

## 4. Touch, Keyboard & Trackball

#### `kryon_getTouch(outX, outY)` — import `"getTouch"`
- **Signature:** `int32_t kryon_getTouch(int32_t* outX, int32_t* outY)`
- **Returns:** `1` if screen is currently touched (writing coordinates to `*outX`, `*outY`), `0` otherwise.

#### `kryon_prompt(initText, msg, maxInput, outBuf, maxLen)` — import `"prompt"`
- **Signature:** `int32_t kryon_prompt(const char* initText, const char* msg, int32_t maxInput, char* outBuf, uint32_t maxLen)`
- **Description:** Opens KryonOS's modal keyboard input dialog with prompt `msg` and prefilled `initText`, writing the user's entered string into `outBuf`.

#### Keyboard APIs
- `int32_t kryon_kbIsAvailable(void)` — `1` if board has a hardware keyboard.
- `int32_t kryon_kbHasKey(void)` — `1` if a key event is queued.
- `int32_t kryon_kbGetKey(void)` — Pops and returns the next ASCII keycode.
- `void kryon_kbClear(void)` — Clears pending keyboard buffer.
- `void kryon_kbSetBacklight(int32_t enable)` / `void kryon_kbSetBacklightLevel(int32_t level)` / `int32_t kryon_kbGetBacklightLevel(void)` — Control keyboard backlight.

#### Trackball APIs
- `void kryon_trackballGetDelta(int32_t* outDx, int32_t* outDy)` — Relative movement delta since last read.
- `int32_t kryon_trackballIsPressed(void)` / `int32_t kryon_trackballIsClicked(void)` — Current hold vs. click edge.
- `void kryon_trackballReset(void)` — Reset accumulated delta counters.
- `void kryon_trackballGetRawCounts(int32_t* u, int32_t* d, int32_t* l, int32_t* r)` — Raw directional pulse counts.

---

## 5. Audio / Speaker & Microphone

### 5.1 Speaker (`AudioEngine`)
Audio file playback paths pass through `checkSandboxPath`:
- `int32_t kryon_speakerPlay(const char* path)` / `kryon_speakerPlayWav(const char* path)` / `kryon_speakerPlayMp3(const char* path)` — Start async playback (`1` on success).
- `int32_t kryon_speakerPlayTone(uint32_t freq, uint32_t durMs, int32_t vol)` — Synthesize tone at `freq` Hz (`vol` `0..100`).
- `int32_t kryon_speakerPlayBeep(const char* preset)` — Play a named OS beep preset (e.g., `"click"`, `"error"`, `"success"`).
- `void kryon_speakerStop(void)` / `void kryon_speakerPause(void)` / `void kryon_speakerResume(void)`
- `int32_t kryon_speakerIsPlaying(void)` — `1` while audio is actively playing.
- `void kryon_speakerSetVolume(int32_t vol)` / `int32_t kryon_speakerGetVolume(void)` — Master volume (`0..100`).
- `void kryon_speakerMute(int32_t mute)` / `int32_t kryon_speakerIsMuted(void)`

### 5.2 Microphone (`src/Hal/Microphone/`)
All microphone operations check `microphone` permission (prompting the user once if needed) and validate recording paths against the app sandbox. On exit, KryonOS automatically calls `Microphone::stopStream()` and `Microphone::stop()`.

#### `kryon_micIsAvailable()` — import `"micIsAvailable"`
- **Signature:** `int32_t kryon_micIsAvailable(void)`
- **Returns:** `1` if the board has an initialized microphone input (e.g., T-Deck ES7210 on `I2S_NUM_1`, ES8311 on `ES3C28P`/`JC4880P443C`, or board I2S mic), `0` otherwise.

#### `kryon_micGetLevel()` — import `"micGetLevel"`
- **Signature:** `int32_t kryon_micGetLevel(void)`
- **Returns:** Smoothed audio level `0..100` (mapped from dBFS).

#### `kryon_micRecord(path, seconds)` — import `"micRecord"`
- **Signature:** `int32_t kryon_micRecord(const char* path, int32_t seconds)`
- **Returns:** `1` if background 16 kHz mono 16-bit WAV recording started, `0` on failure (check `kryon_micGetLastError()`).

#### `kryon_micRecordWithRate(path, seconds, sampleRate)` — import `"micRecordWithRate"`
- **Signature:** `int32_t kryon_micRecordWithRate(const char* path, int32_t seconds, int32_t sampleRate)`
- **Parameters:**
  - `path`: Relative or sandboxed WAV output path (e.g., `"take_1.wav"`).
  - `seconds`: Maximum recording duration (`1..86400`).
  - `sampleRate`: Target sample rate in Hz (`8000`–`44100`, `0` defaults to `16000`).
- **Returns:** `1` on start, `0` on failure (e.g., `"busy"`, `"no_space"`, `"not_available"`, `"io_error"`).

#### `kryon_micIsRecording()` / `kryon_micStop()`
- `int32_t kryon_micIsRecording(void)` — `1` while background WAV writer is active.
- `void kryon_micStop(void)` — Stops recording and finalizes the WAV header cleanly.

#### `kryon_micGetElapsedMs()` — import `"micGetElapsedMs"`
- **Signature:** `uint32_t kryon_micGetElapsedMs(void)`
- **Returns:** Live elapsed recording duration in milliseconds while recording, or final duration of the last completed recording.

#### `kryon_micGetLastError(outBuf, maxLen)` — import `"micGetLastError"`
- **Signature:** `int32_t kryon_micGetLastError(char* outBuf, uint32_t maxLen)`
- **Returns:** Length written. Error strings include `"none"`, `"not_available"`, `"busy"`, `"invalid_args"`, `"alloc_failed"`, `"no_space"`, `"io_error"`, `"permission_denied"`, `"invalid_path"`.

#### Real-Time Raw PCM Streaming
- `int32_t kryon_micStartStream(int32_t sampleRate)` — Starts live mono 16-bit PCM streaming (`8000`–`44100` Hz, `0` = `16000`). Returns `1` on success, `0` if busy/unavailable/denied. Cannot run concurrently with `micRecord*`.
- `void kryon_micStopStream(void)` — Stops the PCM stream.
- `int32_t kryon_micIsStreaming(void)` — `1` while streaming is active.
- `int32_t kryon_micReadSamples(int16_t* outBuf, int32_t maxSamples)` — Non-blocking read of available signed 16-bit mono PCM samples into `outBuf`. Returns number of `int16_t` samples read (`0` if none ready yet, `-1` on invalid pointer).

---

## 6. FileSystem (Sandboxed), Notify, IPC, Network, WebSocket, HTTP & CloudAI

### 6.1 Sandboxed FileSystem
Relative paths resolve inside the app's private data folder; `/sd/...` and `/local/...` paths trigger the KryonOS Storage Permission modal and block OS system paths (`FileSystem::isSystemPath()`).
- **Text:** `fsReadText(path, outBuf, maxLen)`, `fsWriteText(path, data)`, `fsAppendText(path, data)`
- **Binary:** `fsReadBinary(path, outBuf, maxLen)` *(returns bytes read or `-1`)*, `fsWriteBinary(path, buf, len)` *(returns `1` on success)*
- **Files & Dirs:** `fsExists(path)`, `fsIsFile(path)`, `fsIsDirectory(path)`, `fsGetFileSize(path)`, `fsDelete(path)`, `fsMkdir(path)`, `fsRmdir(path, recursive)`, `fsCopyFile(src, dst)`, `fsRenameFile(src, dst)`, `fsListDir(path, outBuf, maxLen)`, `fsGetFileMD5(path, outBuf, maxLen)`
- **Drives & Picker:** `fsGetTotalSpace(drive)`, `fsGetUsedSpace(drive)`, `fsGetFreeSpace(drive)` *(bytes, at most 2147483647)*, `fsMountSD()`, `fsUnmountSD()`, `fsIsSDMounted()`, `fsPick(title, isDir, outBuf, maxLen)`

### 6.2 Notifications & IPC
- `int32_t kryon_notify(const char* title, const char* msg, const char* icon, uint32_t durMs, int32_t sound)` — Displays a system toast notification and returns its notification ID.
- `int32_t kryon_notifyDismiss(uint32_t id)` / `void kryon_notifyClearAll(void)`
- `int32_t kryon_ipcLaunch(const char* appId, const char* argsJson)` — Launches another app by package ID with optional JSON arguments.
- `int32_t kryon_ipcGetLaunchArgs(char* outBuf, uint32_t maxLen)` — Reads launch arguments passed to this app.

### 6.3 Networking (Wi-Fi & HTTP Client)
- `int32_t kryon_netIsConnected(void)` / `int32_t kryon_netHasInternet(void)` / `int32_t kryon_netGetRSSI(void)`
- `int32_t kryon_netGetIP(char* outBuf, uint32_t maxLen)` / `int32_t kryon_netGetSSID(char* outBuf, uint32_t maxLen)`
- `int32_t kryon_netGet(const char* url, char* outBuf, uint32_t maxLen)` — HTTP/HTTPS GET response body into `outBuf`.
- `int32_t kryon_netPost(const char* url, const char* body, char* outBuf, uint32_t maxLen)` — HTTP/HTTPS POST.
- `int32_t kryon_netDownloadFile(const char* url, const char* dstPath)` — Streams remote file directly to sandboxed `dstPath` (`1` on success).

### 6.4 WebSocket Client
- `int32_t kryon_wsCreate(const char* url, const char* protocol)` — Returns handle `>= 0` (or `-1`).
- `void kryon_wsPoll(int32_t handle)` — Must be called periodically to pump socket events.
- `int32_t kryon_wsGetReadyState(int32_t handle)` — Returns `0` (connecting), `1` (open), `2` (closing), `3` (closed).
- `int32_t kryon_wsPopEvent(int32_t handle, char* outBuf, uint32_t maxLen)` — Pops next queued event JSON/payload.
- `void kryon_wsSend(int32_t handle, const char* data)` / `void kryon_wsSendBinary(int32_t handle, const uint8_t* buf, uint32_t len)`
- `void kryon_wsClose(int32_t handle, int32_t code, const char* reason)` / `void kryon_wsDestroy(int32_t handle)`

### 6.5 Embedded HTTP Server
- `int32_t kryon_httpListen(int32_t port)` / `int32_t kryon_httpStop(void)` / `int32_t kryon_httpIsRunning(void)`
- `int32_t kryon_httpGetPort(void)` / `int32_t kryon_httpGetURL(char* outBuf, uint32_t maxLen)`
- `uint32_t kryon_httpGetRequestsHandled(void)` / `uint32_t kryon_httpGetUptimeMs(void)`
- `int32_t kryon_httpServeStatic(const char* prefix, const char* fsPath)` — Serve sandboxed folder at URL `prefix`.
- `void kryon_httpPoll(void)` / `void kryon_httpReset(void)`

### 6.6 KryonCloud AI
- `int32_t kryon_cloudAiAsk(const char* prompt, const char* sysPrompt, float temp, char* outBuf, uint32_t maxLen)`
- `int32_t kryon_cloudAiExtract(const char* prompt, const char* data, const char* schema, char* outBuf, uint32_t maxLen)`
- `int32_t kryon_cloudAiStatus(int32_t* outUsed, int32_t* outLimit, int32_t* outRemaining)`

---

## 7. Hardware (GPIO, PWM, I2C, Crypto, Device & Math)

### 7.1 GPIO & PWM
- **GPIO:** `pinMode(pin, mode)`, `digitalWrite(pin, val)`, `digitalRead(pin)`, `analogRead(pin)`, `analogWrite(pin, val)`, `pulseIn(pin, state, timeout)`
- **PWM:** `pwmSetup(pin, freq, res, ch)`, `pwmWrite(pin, duty)`, `pwmSetDuty(pin, pct)`, `pwmSetFrequency(pin, freq)`, `pwmSetTone(pin, freq, durMs)`, `pwmStopTone(pin)`, `pwmSetServo(pin, angle, minUs, maxUs)`, `pwmDetach(pin)`, `pwmGetChannel(pin)`, `pwmReset()`

### 7.2 I2C Bus
- `i2cBegin(sda, scl, freq)`, `i2cEnd()`, `i2cReset()`, `i2cScan(outBuf, maxLen)`, `i2cPing(addr)`
- `i2cReadReg(addr, reg)`, `i2cWriteReg(addr, reg, val)`, `i2cReadReg16(addr, reg, littleEndian)`, `i2cWriteReg16(addr, reg, val, littleEndian)`
- `i2cReadRegBytes(addr, reg, len, outBuf)`, `i2cWrite(addr, buf, len)`, `i2cRead(addr, len, outBuf)`

### 7.3 Crypto
- `cryptoSha256(inStr, outBuf, maxLen)`, `cryptoSha512(inStr, outBuf, maxLen)`, `cryptoHmacSha256(key, msg, outBuf, maxLen)`
- `cryptoAesEncrypt(pt, key, iv, outBuf, maxLen)`, `cryptoAesDecrypt(ct, key, iv, outBuf, maxLen)`
- `cryptoRandomBytes(len, outBuf, maxLen)`, `cryptoRsaVerify(pubKey, msg, sig)`

### 7.4 Device Capabilities, Battery, RGB LED & Brightness
- `int32_t kryon_deviceGetName(char* outBuf, uint32_t maxLen)` — Board/device name.
- `int32_t kryon_deviceHasTrackball(void)` / `deviceHasKeyboard(void)` / `deviceHasSpeaker(void)` / `deviceHasMicrophone(void)` / `deviceHasTouch(void)` / `deviceHasBattery(void)`
- `int32_t kryon_deviceHasRGB(void)` — `1` if the board has a controllable RGB LED (including ESP32-S3 DevKitC-1 N16R8 `GPIO 48`, ES3C28P, CYD).
- `int32_t kryon_deviceSetRGB(int32_t r, int32_t g, int32_t b)` — Sets RGB LED color (`0..255` clamped per channel). Returns `1` if supported, `0` otherwise.
- `int32_t kryon_deviceGetBatteryPercent(void)` / `float kryon_deviceGetBatteryVoltage(void)` / `int32_t kryon_deviceIsCharging(void)`
- `void kryon_deviceSetBrightness(int32_t lvl)` / `int32_t kryon_deviceGetBrightness(void)` — Display backlight (`0..100`).

### 7.5 Fast Native Math
- `mathSin(x)`, `mathCos(x)`, `mathTan(x)`, `mathAsin(x)`, `mathAcos(x)`, `mathAtan2(y, x)`, `mathSqrt(x)`, `mathHypot(x, y)`
- `mathClamp(v, lo, hi)`, `mathLerp(a, b, t)`, `mathMap(v, inMin, inMax, outMin, outMax)`, `mathRandom()`, `mathRandomRange(lo, hi)`
- **3D Vectors & Matrices:** `mathVec3Distance(x0,y0,z0, x1,y1,z1)`, `mathDot3(x0,y0,z0, x1,y1,z1)`, `mathCross3(..., outVec3)`, `mathMat4Identity(outMat16)`, `mathMat4Multiply(a16, b16, outMat16)`

---

## 8. Bluetooth, GPS, LocalAI & KryonEMU

### 8.1 Bluetooth Low Energy & BLE HID Keyboard
- **Core & Scan:** `bleEnable()`, `bleDisable()`, `blePoll()`, `bleGetState()`, `bleSetDeviceName(name)`, `bleGetDeviceName(outBuf, maxLen)`, `bleGetMacAddress(outBuf, maxLen)`, `bleScanStart(durMs)`, `bleScanStop()`, `bleIsScanning()`, `blePopDiscovered(addrBuf, nameBuf, bufLen, &outRssi)`
- **GATT Client:** `bleConnect(addr)`, `bleDisconnect(connHandle)`, `bleIsConnected(connHandle)`, `bleGetRSSI(connHandle)`, `bleSetMTU(connHandle, mtu)`, `bleGetServices(connHandle, outBuf, maxLen)`, `bleReadChar(...)`, `bleWriteChar(...)`, `bleSubscribeChar(...)`
- **BLE HID Keyboard:** `bleKbStart(deviceName)`, `bleKbStop()`, `bleKbIsConnected()`, `bleKbSendKey(keycode, modifiers)`, `bleKbWrite(text)`, `bleKbSendSpecial(key)`, `bleKbSendMedia(key)`

### 8.2 GPS (Gated by `location` permission)
- `gpsIsAvailable()`, `gpsIsEnabled()`, `gpsEnable()`, `gpsDisable()`, `gpsHasFix()`
- `gpsGetLocation(&lat, &lon, &alt, &speed)`, `gpsGetStatus(&outSats, &outHdop)`, `gpsSyncTime()`
- `gpsDistanceBetween(lat1, lon1, lat2, lon2)`, `gpsCourseTo(lat1, lon1, lat2, lon2)`, `gpsIsInsideCircle(lat, lon, cLat, cLon, radiusM)`
- `gpsSetRate(hz)`, `gpsGetBaud()`

### 8.3 LocalAI (On-Device Inference)
- `aiLoad(path)`, `aiUnload()`, `aiIsLoaded()`, `aiStep(tokenId)`, `aiDecode(tokenId, outBuf, maxLen)`, `aiSetParam(key, val)`, `aiBlitFrame(x, y)`, `aiReset()`, `aiGetLastError(outBuf, maxLen)`

### 8.4 KryonEMU (`"gb"`, `"j2me"`)
See [WAMR_KryonEMU_Engine_Guide.md](WAMR_KryonEMU_Engine_Guide.md) for full details:
- `emuGetCores(outBuf, maxLen)`, `emuGetState()`
- `emuLoad(coreId, romPath)`, `emuLoadWithOptions(coreId, romPath, options)`, `emuLoadBuffer(coreId, buf, len)`, `emuLoadBufferWithOptions(coreId, buf, len, options)`, `emuUnload()`
- `emuStart()`, `emuPause()`, `emuResume()`, `emuReset(hard)`, `emuStepFrame()`, `emuStepInstruction()`, `emuIsRunning()`, `emuIsPaused()`
- `emuSetSpeed(speed)`, `emuGetSpeed()`, `emuSetFrameSkip(count)`, `emuSetTargetFPS(fps)`, `emuSetVSync(enable)`
- `emuSetButton(btn, pressed)`, `emuSetInputMask(mask)`, `emuSetPointer(x, y, pressed)`, `emuSetViewport(x, y, w, h, mode)`, `emuSetRotation(deg)`
- `emuScreenshot(path)`, `emuSetVolume(vol)`, `emuGetVolume()`, `emuSetMute(mute)`, `emuIsMuted()`
- `emuSaveState(slot)`, `emuLoadState(slot)`, `emuHasState(slot)`, `emuDeleteState(slot)`, `emuSaveSRAM()`, `emuLoadSRAM()`
- `emuRead8(addr)`, `emuWrite8(addr, val)`, `emuAddCheat(code, desc)`, `emuRemoveCheat(code)`, `emuClearCheats()`

---

## 9. Custom Home Launcher Role APIs (`.wasm` + `"role": "home_launcher"` only)

These APIs are restricted to `.wasm` packages declaring `"role": "home_launcher"` in `app.json` (`WAMRBindings::isCallerHomeLauncher()`). Non-home apps receive `-1` / `0`.

#### `kryon_sysAppsList(outJson, maxLen)` — import `"sysAppsList"`
- **Signature:** `int32_t kryon_sysAppsList(char* outJson, uint32_t maxLen)`
- **Description:** Writes a JSON array of all installed apps (from `/local/apps` and `/sd/apps`) plus built-in System Apps (`sys.appstore`, `sys.installer`, `sys.kryoncloud`, `sys.helpcenter`, `sys.webserver`, `sys.settings`). Each object includes `id`, `name`, `icon_path`, `category`, `version`, `runtime`, and `pinned`.

#### `kryon_sysAppsLaunch(appId, argsJson)` — import `"sysAppsLaunch"`
- **Signature:** `int32_t kryon_sysAppsLaunch(const char* appId, const char* argsJson)`
- **Description:** Requests KryonOS to exit the Home Launcher and launch `appId` (supports both `sys.*` built-in apps and installed JS/WAMR apps). Returns `1` if accepted.

#### `kryon_sysAppsUninstall(appId)` — import `"sysAppsUninstall"`
- **Signature:** `int32_t kryon_sysAppsUninstall(const char* appId)`
- **Description:** Uninstalls an installed app by package ID (system `sys.*` apps cannot be uninstalled). Invalidates the cached app list and returns `1` on success.

#### `kryon_sysAppsInfo(appId, outJson, maxLen)` — import `"sysAppsInfo"`
- **Signature:** `int32_t kryon_sysAppsInfo(const char* appId, char* outJson, uint32_t maxLen)`
- **Description:** Writes detailed JSON (`id`, `path`, `size_bytes`, `metadata`) for an installed app.

#### `kryon_sysAppsGetIcon(appId, outRgb565, maxPixels, targetSize)` — import `"sysAppsGetIcon"`
- **Signature:** `int32_t kryon_sysAppsGetIcon(const char* appId, uint16_t* outRgb565, uint32_t maxPixels, int32_t targetSize)`
- **Parameters:**
  - `appId`: Package ID (e.g., `"sys.appstore"`, `"com.kryonos.micrecorder.wasm"`).
  - `outRgb565`: Destination `uint16_t` RGB565 pixel buffer (`targetSize * targetSize` pixels).
  - `maxPixels`: Capacity of `outRgb565` in pixels (`uint16_t` elements).
  - `targetSize`: Desired square output dimension in pixels (e.g., `32` or `48`; `0` uses the icon's native dimension).
- **Returns:** Output icon dimension (`outSize > 0`) on success, `0` if no icon is available, or `-1` on invalid caller/buffer/size.
- **Description:** Loads built-in `64×64` `PROGMEM` system app icons (`LauncherUI::getSystemAppIcon`, using `0x0000` as transparent background) or installed `.raw`/`.bin`/`K565` app icons, and scales them to `targetSize × targetSize`.

#### Widget Slots & Role Registration
- `int32_t kryon_sysWidgetsList(char* outJson, uint32_t maxLen)` — Lists available OS widget IDs (`sys.clock`, `sys.ram`, `sys.battery`, etc.).
- `int32_t kryon_sysWidgetsGetData(const char* widgetId, char* outJson, uint32_t maxLen)` — Fetches live JSON widget data (`text`, etc.).
- `int32_t kryon_sysWidgetsOnClick(const char* widgetId)` — Dispatches a click action to a system widget.
- `int32_t kryon_sysRoleRequest(const char* role)` — Prompts a native confirmation modal to register this app as the default `home_launcher` in NVS (`default_home_id`).
