# KryonOS WAMR API Reference (`sdk/kryon_wasm.h`)

All host functions are imported from module `"kryon"`. Include `sdk/kryon_wasm.h` in C/C++ or declare matching `extern "C"` imports in Rust/Zig.

---

## 1. System, Time & Logging
- `uint32_t kryon_millis(void)` / `kryon_micros(void)`
- `void kryon_delay(uint32_t ms)` / `kryon_delayMicroseconds(uint32_t us)`
- `int32_t kryon_shouldExit(void)` — returns `1` when the user taps the top-right exit zone
- `void kryon_exit(void)` — immediately exits the currently running `.wasm` or `.aot` app cleanly and returns to KryonOS (preserves the top-right exit zone)
- `void kryon_print(const char* msg)`
- `int32_t kryon_getOSVersion(char* outBuf, uint32_t maxLen)`
- `int32_t kryon_getAPILevel(void)`
- `void kryon_restart(void)`
- `int32_t kryon_getTime(char* outBuf, uint32_t maxLen)` / `kryon_getDate(...)`
- `int32_t kryon_getYear(void)` / `getMonth` / `getDay` / `getSeconds`

## 2. Display, Sprites, Text & Images
- `int32_t kryon_createSprite(int32_t w, int32_t h)` / `deleteSprite()` / `bindSprite(int32_t enable)` / `pushSprite(int32_t x, int32_t y)`
- `void kryon_fillScreen(uint32_t color)` / `clear(color)`
- `void kryon_fillRect(x, y, w, h, color)` / `drawRect(...)` / `drawRoundRect(..., r, color)` / `fillRoundRect(..., r, color)`
- `void kryon_drawLine(x0, y0, x1, y1, color)` / `drawFastVLine(...)` / `drawFastHLine(...)` / `drawPixel(x, y, color)`
- `void kryon_drawCircle(x, y, r, color)` / `fillCircle(...)`
- `void kryon_drawTriangle(x0, y0, x1, y1, x2, y2, color)` / `fillTriangle(...)`
- `void kryon_drawString(const char* text, int32_t x, int32_t y, int32_t font)`
- `void kryon_setTextColor(uint32_t fg, uint32_t bg)` / `setTextSize(int32_t size)`
- `uint32_t kryon_color565(int32_t r, int32_t g, int32_t b)`
- `int32_t kryon_screenWidth(void)` / `screenHeight(void)`
- `int32_t kryon_drawImage(path, x, y, scale)` / `drawPNG(path, x, y, alpha)` / `drawJPG(path, x, y, scale)` / `drawBMP(path, x, y)` / `getImageInfo(path, &w, &h)`
- **Kryon3D:** `begin3D`, `clear3D`, `end3D`, `setCamera3D`, `setLight3D`, `setFog3D`, `drawLine3D`, `drawTriangle3D`, `fillTriangle3D`, `drawCube3D`, `drawBillboard3D`, `getWidth3D`, `getHeight3D`, `enableZBuffer3D`, `setClipPlanes3D`, `loadTexture3D`, `createTexture3D`, `freeTexture3D`, `bindTexture3D`, `fillTexturedTriangle3D`, `drawTexturedCube3D`, `setShadingMode3D`, `setPointLight3D`, `createMesh3D`, `drawModel3D`, `freeMesh3D`, `drawSkybox3D`, `drawSkyGradient3D`, `raycastAABB3D`

## 3. Touch, Keyboard & Trackball
- `int32_t kryon_getTouch(int32_t* outX, int32_t* outY)`
- `int32_t kryon_prompt(initText, msg, maxInput, outBuf, maxLen)`
- `int32_t kryon_kbIsAvailable(void)` / `kbHasKey(void)` / `kbGetKey(void)` / `kbClear(void)` / `kbSetBacklight(en)` / `kbSetBacklightLevel(lvl)` / `kbGetBacklightLevel()`
- `void kryon_trackballGetDelta(&dx, &dy)` / `trackballIsPressed()` / `trackballIsClicked()` / `trackballReset()` / `trackballGetRawCounts(&u, &d, &l, &r)`

## 4. Audio / Speaker & Microphone
- `int32_t kryon_speakerPlay(path)` / `speakerPlayWav(path)` / `speakerPlayMp3(path)`
- `int32_t kryon_speakerPlayTone(freq, durMs, vol)` / `speakerPlayBeep(preset)`
- `void kryon_speakerStop()` / `pause()` / `resume()` / `setVolume(vol)` / `mute(m)`
- `int32_t kryon_speakerIsPlaying()` / `getVolume()` / `isMuted()`
- **Microphone:** `micIsAvailable()`, `micGetLevel()`, `micRecord(path, seconds)`, `micRecordWithRate(path, seconds, sampleRate)`, `micIsRecording()`, `micStop()`, `micGetElapsedMs()`, `micGetLastError(outBuf, maxLen)`, `micStartStream(sampleRate)`, `micStopStream()`, `micIsStreaming()`, `micReadSamples(outBuf, maxSamples)` *(gated by `microphone` permission and sandbox path checks)*

## 5. FileSystem (Sandboxed), Notify, IPC, Network, WebSocket, HTTP Server & CloudAI
- **FS:** `fsReadText`, `fsWriteText`, `fsAppendText`, `fsExists`, `fsDelete`, `fsMkdir`, `fsRmdir`, `fsCopyFile`, `fsRenameFile`, `fsIsDirectory`, `fsIsFile`, `fsListDir`, `fsGetFileSize`, `fsReadBinary`, `fsWriteBinary`, `fsGetTotalSpace`, `fsGetUsedSpace`, `fsGetFreeSpace`, `fsGetFileMD5`, `fsMountSD`, `fsUnmountSD`, `fsIsSDMounted`, `fsPick`
- **Notify & IPC:** `notify`, `notifyDismiss`, `notifyClearAll`, `ipcLaunch`, `ipcGetLaunchArgs`
- **Network:** `netIsConnected`, `netHasInternet`, `netGetRSSI`, `netGetIP`, `netGetSSID`, `netGet`, `netPost`, `netDownloadFile`
- **WebSocket:** `wsCreate`, `wsSend`, `wsSendBinary`, `wsClose`, `wsPoll`, `wsGetReadyState`, `wsPopEvent`, `wsDestroy`
- **HTTP Server:** `httpListen`, `httpStop`, `httpIsRunning`, `httpGetPort`, `httpGetURL`, `httpGetRequestsHandled`, `httpGetUptimeMs`, `httpServeStatic`, `httpPoll`, `httpReset`
- **KryonCloud AI:** `cloudAiAsk`, `cloudAiExtract`, `cloudAiStatus`

## 6. Hardware (GPIO, PWM, I2C, Crypto, Device, Math)
- **GPIO:** `pinMode`, `digitalWrite`, `digitalRead`, `analogRead`, `analogWrite`, `pulseIn`
- **PWM:** `pwmSetup`, `pwmWrite`, `pwmSetDuty`, `pwmSetFrequency`, `pwmSetTone`, `pwmStopTone`, `pwmSetServo`, `pwmDetach`, `pwmGetChannel`, `pwmReset`
- **I2C:** `i2cBegin`, `i2cEnd`, `i2cScan`, `i2cPing`, `i2cReadReg`, `i2cWriteReg`, `i2cReadReg16`, `i2cWriteReg16`, `i2cReadRegBytes`, `i2cWrite`, `i2cRead`, `i2cReset`
- **Crypto:** `cryptoSha256`, `cryptoSha512`, `cryptoHmacSha256`, `cryptoAesEncrypt`, `cryptoAesDecrypt`, `cryptoRandomBytes`, `cryptoRsaVerify`
- **Device:** `deviceGetName`, `deviceHasTrackball`, `deviceHasKeyboard`, `deviceHasSpeaker`, `deviceHasMicrophone`, `deviceHasRGB`, `deviceSetRGB`, `deviceHasTouch`, `deviceHasBattery`, `deviceGetBatteryPercent`, `deviceGetBatteryVoltage`, `deviceIsCharging`, `deviceSetBrightness`, `deviceGetBrightness`
- **Math:** `mathSin`, `mathCos`, `mathTan`, `mathAsin`, `mathAcos`, `mathAtan2`, `mathSqrt`, `mathHypot`, `mathClamp`, `mathLerp`, `mathMap`, `mathRandom`, `mathRandomRange`

## 7. Bluetooth, GPS, LocalAI & KryonEMU
- **BLE:** `bleEnable`, `bleDisable`, `blePoll`, `bleGetState`, `bleSetDeviceName`, `bleGetDeviceName`, `bleGetMacAddress`, `bleScanStart`, `bleScanStop`, `bleIsScanning`, `blePopDiscovered`, `bleConnect`, `bleDisconnect`, `bleIsConnected`, `bleGetRSSI`, `bleSetMTU`, `bleGetServices`, `bleReadChar`, `bleWriteChar`, `bleSubscribeChar`, `bleKbStart`, `bleKbStop`, `bleKbIsConnected`, `bleKbSendKey`, `bleKbWrite`, `bleKbSendSpecial`, `bleKbSendMedia`
- **GPS:** `gpsIsAvailable`, `gpsIsEnabled`, `gpsEnable`, `gpsDisable`, `gpsHasFix`, `gpsGetLocation`, `gpsGetStatus`, `gpsSyncTime`, `gpsDistanceBetween`, `gpsCourseTo`, `gpsIsInsideCircle`, `gpsSetRate`, `gpsGetBaud`
- **LocalAI:** `aiLoad`, `aiUnload`, `aiIsLoaded`, `aiStep`, `aiDecode`, `aiSetParam`, `aiBlitFrame`, `aiReset`, `aiGetLastError`
- **KryonEMU (`"gb"`, `"j2me"`):** `emuGetCores`, `emuGetState`, `emuLoad`, `emuLoadWithOptions`, `emuLoadBuffer`, `emuLoadBufferWithOptions`, `emuUnload`, `emuStart`, `emuPause`, `emuResume`, `emuReset`, `emuStepFrame`, `emuStepInstruction`, `emuIsRunning`, `emuIsPaused`, `emuSetSpeed`, `emuGetSpeed`, `emuSetFrameSkip`, `emuSetTargetFPS`, `emuSetVSync`, `emuSetButton`, `emuSetInputMask`, `emuSetPointer`, `emuSetViewport`, `emuSetRotation`, `emuScreenshot`, `emuSetVolume`, `emuGetVolume`, `emuSetMute`, `emuIsMuted`, `emuSaveState`, `emuLoadState`, `emuHasState`, `emuDeleteState`, `emuSaveSRAM`, `emuLoadSRAM`, `emuRead8`, `emuWrite8`, `emuAddCheat`, `emuRemoveCheat`, `emuClearCheats`

## 8. Custom Home Launcher Role APIs (`.wasm` + `"role": "home_launcher"` only)
- **App Discovery & Lifecycle:** `sysAppsList(outJson, maxLen)` (includes installed apps plus built-in System Apps `sys.appstore`, `sys.installer`, `sys.kryoncloud`, `sys.helpcenter`, `sys.webserver`, `sys.settings`), `sysAppsLaunch(appId, argsJson)`, `sysAppsUninstall(appId)`, `sysAppsInfo(appId, outJson, maxLen)`, `sysAppsGetIcon(appId, outRgb565, maxPixels, targetSize)` (loads/scales built-in system app icons and installed `.raw`/`.bin`/`K565` app icons into an RGB565 buffer; system icons use `0x0000` as transparent background)
- **Widget Slots:** `sysWidgetsList(outJson, maxLen)`, `sysWidgetsGetData(widgetId, outJson, maxLen)`, `sysWidgetsOnClick(widgetId)`
- **Role Request:** `sysRoleRequest("home_launcher")` (prompts native confirmation modal and saves `default_home_id` in NVS)
