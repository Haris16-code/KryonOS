#ifndef KRYON_WASM_SDK_H
#define KRYON_WASM_SDK_H

#include <stdint.h>

#define KRYON_IMPORT(name) __attribute__((import_module("kryon"), import_name(name)))

#ifdef __cplusplus
extern "C" {
#endif

// ============================================================================
// System, Time & Logging
// ============================================================================
KRYON_IMPORT("millis")            uint32_t kryon_millis(void);
KRYON_IMPORT("micros")            uint32_t kryon_micros(void);
KRYON_IMPORT("delay")             void     kryon_delay(uint32_t ms);
KRYON_IMPORT("delayMicroseconds") void     kryon_delayMicroseconds(uint32_t us);
KRYON_IMPORT("shouldExit")        int32_t  kryon_shouldExit(void);
KRYON_IMPORT("exit")              void     kryon_exit(void);
KRYON_IMPORT("print")             void     kryon_print(const char* msg);
KRYON_IMPORT("getOSVersion")      int32_t  kryon_getOSVersion(char* outBuf, uint32_t maxLen);
KRYON_IMPORT("getAPILevel")       int32_t  kryon_getAPILevel(void);
KRYON_IMPORT("restart")           void     kryon_restart(void);
KRYON_IMPORT("getTime")           int32_t  kryon_getTime(char* outBuf, uint32_t maxLen);
KRYON_IMPORT("getDate")           int32_t  kryon_getDate(char* outBuf, uint32_t maxLen);
KRYON_IMPORT("getYear")           int32_t  kryon_getYear(void);
KRYON_IMPORT("getMonth")          int32_t  kryon_getMonth(void);
KRYON_IMPORT("getDay")            int32_t  kryon_getDay(void);
KRYON_IMPORT("getSeconds")        int32_t  kryon_getSeconds(void);

// ============================================================================
// Display, Sprites, Text & Images
// ============================================================================
KRYON_IMPORT("createSprite")  int32_t  kryon_createSprite(int32_t w, int32_t h);
KRYON_IMPORT("deleteSprite")  void     kryon_deleteSprite(void);
KRYON_IMPORT("bindSprite")    void     kryon_bindSprite(int32_t enable);
KRYON_IMPORT("pushSprite")    void     kryon_pushSprite(int32_t x, int32_t y);
KRYON_IMPORT("fillScreen")    void     kryon_fillScreen(uint32_t color);
KRYON_IMPORT("clear")         void     kryon_clear(uint32_t color);
KRYON_IMPORT("fillRect")      void     kryon_fillRect(int32_t x, int32_t y, int32_t w, int32_t h, uint32_t color);
KRYON_IMPORT("drawRect")      void     kryon_drawRect(int32_t x, int32_t y, int32_t w, int32_t h, uint32_t color);
KRYON_IMPORT("drawFastVLine") void     kryon_drawFastVLine(int32_t x, int32_t y, int32_t h, uint32_t color);
KRYON_IMPORT("drawFastHLine") void     kryon_drawFastHLine(int32_t x, int32_t y, int32_t w, uint32_t color);
KRYON_IMPORT("drawLine")      void     kryon_drawLine(int32_t x0, int32_t y0, int32_t x1, int32_t y1, uint32_t color);
KRYON_IMPORT("drawPixel")     void     kryon_drawPixel(int32_t x, int32_t y, uint32_t color);
KRYON_IMPORT("drawCircle")    void     kryon_drawCircle(int32_t x, int32_t y, int32_t r, uint32_t color);
KRYON_IMPORT("fillCircle")    void     kryon_fillCircle(int32_t x, int32_t y, int32_t r, uint32_t color);
KRYON_IMPORT("drawTriangle")  void     kryon_drawTriangle(int32_t x0, int32_t y0, int32_t x1, int32_t y1, int32_t x2, int32_t y2, uint32_t color);
KRYON_IMPORT("fillTriangle")  void     kryon_fillTriangle(int32_t x0, int32_t y0, int32_t x1, int32_t y1, int32_t x2, int32_t y2, uint32_t color);
KRYON_IMPORT("drawRoundRect") void     kryon_drawRoundRect(int32_t x, int32_t y, int32_t w, int32_t h, int32_t r, uint32_t color);
KRYON_IMPORT("fillRoundRect") void     kryon_fillRoundRect(int32_t x, int32_t y, int32_t w, int32_t h, int32_t r, uint32_t color);
KRYON_IMPORT("drawString")    void     kryon_drawString(const char* text, int32_t x, int32_t y, int32_t font);
KRYON_IMPORT("setTextColor")  void     kryon_setTextColor(uint32_t fg, uint32_t bg);
KRYON_IMPORT("setTextSize")   void     kryon_setTextSize(int32_t size);
KRYON_IMPORT("color565")      uint32_t kryon_color565(int32_t r, int32_t g, int32_t b);
KRYON_IMPORT("screenWidth")   int32_t  kryon_screenWidth(void);
KRYON_IMPORT("screenHeight")  int32_t  kryon_screenHeight(void);
KRYON_IMPORT("drawImage")     int32_t  kryon_drawImage(const char* path, int32_t x, int32_t y, int32_t scale);
KRYON_IMPORT("drawPNG")       int32_t  kryon_drawPNG(const char* path, int32_t x, int32_t y, int32_t alpha);
KRYON_IMPORT("drawJPG")       int32_t  kryon_drawJPG(const char* path, int32_t x, int32_t y, int32_t scale);
KRYON_IMPORT("drawBMP")       int32_t  kryon_drawBMP(const char* path, int32_t x, int32_t y);
KRYON_IMPORT("getImageInfo")  int32_t  kryon_getImageInfo(const char* path, int32_t* outW, int32_t* outH);

// ============================================================================
// Kryon3D
// ============================================================================
KRYON_IMPORT("begin3D")        int32_t kryon_begin3D(int32_t w, int32_t h);
KRYON_IMPORT("clear3D")        void    kryon_clear3D(uint32_t color);
KRYON_IMPORT("end3D")          void    kryon_end3D(int32_t x, int32_t y);
KRYON_IMPORT("setCamera3D")    void    kryon_setCamera3D(float px, float py, float pz, float tx, float ty, float tz, float fov);
KRYON_IMPORT("setLight3D")     void    kryon_setLight3D(float dx, float dy, float dz, float ambient, float diffuse);
KRYON_IMPORT("setFog3D")       void    kryon_setFog3D(int32_t enable, uint32_t color, float nearZ, float farZ);
KRYON_IMPORT("drawLine3D")      void    kryon_drawLine3D(float x0, float y0, float z0, float x1, float y1, float z1, uint32_t color);
KRYON_IMPORT("drawTriangle3D")  void    kryon_drawTriangle3D(float x0, float y0, float z0, float x1, float y1, float z1, float x2, float y2, float z2, uint32_t color);
KRYON_IMPORT("fillTriangle3D")  void    kryon_fillTriangle3D(float x0, float y0, float z0, float x1, float y1, float z1, float x2, float y2, float z2, uint32_t color);
KRYON_IMPORT("drawCube3D")      void    kryon_drawCube3D(float cx, float cy, float cz, float size, float rx, float ry, float rz, uint32_t color);
KRYON_IMPORT("drawBillboard3D") void    kryon_drawBillboard3D(float x, float y, float z, float radius, uint32_t color);
KRYON_IMPORT("getWidth3D")     int32_t kryon_getWidth3D(void);
KRYON_IMPORT("getHeight3D")    int32_t kryon_getHeight3D(void);
KRYON_IMPORT("enableZBuffer3D")        int32_t kryon_enableZBuffer3D(int32_t enable);
KRYON_IMPORT("setClipPlanes3D")        void    kryon_setClipPlanes3D(float nearZ, float farZ);
KRYON_IMPORT("loadTexture3D")          int32_t kryon_loadTexture3D(const char* path);
KRYON_IMPORT("createTexture3D")        int32_t kryon_createTexture3D(int32_t w, int32_t h, const uint16_t* rgb565);
KRYON_IMPORT("freeTexture3D")          void    kryon_freeTexture3D(int32_t texId);
KRYON_IMPORT("bindTexture3D")          void    kryon_bindTexture3D(int32_t texId, int32_t transparentKey);
KRYON_IMPORT("fillTexturedTriangle3D") void    kryon_fillTexturedTriangle3D(float x0, float y0, float z0, float u0, float v0, float x1, float y1, float z1, float u1, float v1, float x2, float y2, float z2, float u2, float v2);
KRYON_IMPORT("drawTexturedCube3D")     void    kryon_drawTexturedCube3D(float cx, float cy, float cz, float sx, float sy, float sz, float rx, float ry, float rz, int32_t texId, int32_t faceMask);
KRYON_IMPORT("setShadingMode3D")       void    kryon_setShadingMode3D(int32_t mode);
KRYON_IMPORT("setPointLight3D")        void    kryon_setPointLight3D(int32_t idx, float x, float y, float z, uint32_t color, float radius, float intensity);
KRYON_IMPORT("createMesh3D")           int32_t kryon_createMesh3D(const float* verts, int32_t vertCount, const float* uvs, const uint16_t* indices, int32_t idxCount, int32_t frameCount);
KRYON_IMPORT("drawModel3D")            void    kryon_drawModel3D(int32_t meshId, float x, float y, float z, float rx, float ry, float rz, float scale, int32_t texId, int32_t frameA, int32_t frameB, float lerp);
KRYON_IMPORT("freeMesh3D")             void    kryon_freeMesh3D(int32_t meshId);
KRYON_IMPORT("drawSkybox3D")           void    kryon_drawSkybox3D(int32_t texId);
KRYON_IMPORT("drawSkyGradient3D")      void    kryon_drawSkyGradient3D(uint32_t topCol, uint32_t midCol, uint32_t botCol);
KRYON_IMPORT("raycastAABB3D")          float   kryon_raycastAABB3D(float ox, float oy, float oz, float dx, float dy, float dz, float minX, float minY, float minZ, float maxX, float maxY, float maxZ);

// ============================================================================
// Touch & Keyboard
// ============================================================================
KRYON_IMPORT("getTouch")      int32_t kryon_getTouch(int32_t* outX, int32_t* outY);
KRYON_IMPORT("prompt")        int32_t kryon_prompt(const char* initText, const char* msg, int32_t maxInput, char* outBuf, uint32_t maxLen);
KRYON_IMPORT("kbIsAvailable")       int32_t kryon_kbIsAvailable(void);
KRYON_IMPORT("kbHasKey")            int32_t kryon_kbHasKey(void);
KRYON_IMPORT("kbGetKey")            int32_t kryon_kbGetKey(void);
KRYON_IMPORT("kbClear")             void    kryon_kbClear(void);
KRYON_IMPORT("kbSetBacklight")      void    kryon_kbSetBacklight(int32_t enable);
KRYON_IMPORT("kbSetBacklightLevel") void    kryon_kbSetBacklightLevel(int32_t level);
KRYON_IMPORT("kbGetBacklightLevel") int32_t kryon_kbGetBacklightLevel(void);

KRYON_IMPORT("trackballGetDelta")     void    kryon_trackballGetDelta(int32_t* outDx, int32_t* outDy);
KRYON_IMPORT("trackballIsPressed")    int32_t kryon_trackballIsPressed(void);
KRYON_IMPORT("trackballIsClicked")    int32_t kryon_trackballIsClicked(void);
KRYON_IMPORT("trackballReset")        void    kryon_trackballReset(void);
KRYON_IMPORT("trackballGetRawCounts") void    kryon_trackballGetRawCounts(int32_t* u, int32_t* d, int32_t* l, int32_t* r);

// ============================================================================
// Audio / Speaker
// ============================================================================
KRYON_IMPORT("speakerPlay")      int32_t kryon_speakerPlay(const char* path);
KRYON_IMPORT("speakerPlayWav")   int32_t kryon_speakerPlayWav(const char* path);
KRYON_IMPORT("speakerPlayMp3")   int32_t kryon_speakerPlayMp3(const char* path);
KRYON_IMPORT("speakerPlayTone")  int32_t kryon_speakerPlayTone(uint32_t freq, uint32_t durMs, int32_t vol);
KRYON_IMPORT("speakerPlayBeep")  int32_t kryon_speakerPlayBeep(const char* preset);
KRYON_IMPORT("speakerStop")      void    kryon_speakerStop(void);
KRYON_IMPORT("speakerPause")     void    kryon_speakerPause(void);
KRYON_IMPORT("speakerResume")    void    kryon_speakerResume(void);
KRYON_IMPORT("speakerIsPlaying") int32_t kryon_speakerIsPlaying(void);
KRYON_IMPORT("speakerSetVolume") void    kryon_speakerSetVolume(int32_t vol);
KRYON_IMPORT("speakerGetVolume") int32_t kryon_speakerGetVolume(void);
KRYON_IMPORT("speakerMute")      void    kryon_speakerMute(int32_t mute);
KRYON_IMPORT("speakerIsMuted")   int32_t kryon_speakerIsMuted(void);

// ============================================================================
// FileSystem, Notify, IPC & Network
// ============================================================================
KRYON_IMPORT("fsReadText")    int32_t kryon_fsReadText(const char* path, char* outBuf, uint32_t maxLen);
KRYON_IMPORT("fsWriteText")   int32_t kryon_fsWriteText(const char* path, const char* data);
KRYON_IMPORT("fsAppendText")  int32_t kryon_fsAppendText(const char* path, const char* data);
KRYON_IMPORT("fsExists")      int32_t kryon_fsExists(const char* path);
KRYON_IMPORT("fsDelete")      int32_t kryon_fsDelete(const char* path);
KRYON_IMPORT("fsMkdir")       int32_t kryon_fsMkdir(const char* path);
KRYON_IMPORT("fsGetFileSize") int32_t kryon_fsGetFileSize(const char* path);
KRYON_IMPORT("fsReadBinary")    int32_t kryon_fsReadBinary(const char* path, uint8_t* outBuf, uint32_t maxLen);
KRYON_IMPORT("fsWriteBinary")   int32_t kryon_fsWriteBinary(const char* path, const uint8_t* buf, uint32_t len);
KRYON_IMPORT("fsCopyFile")      int32_t kryon_fsCopyFile(const char* srcPath, const char* dstPath);
KRYON_IMPORT("fsRenameFile")    int32_t kryon_fsRenameFile(const char* srcPath, const char* dstPath);
KRYON_IMPORT("fsRmdir")         int32_t kryon_fsRmdir(const char* path, int32_t recursive);
KRYON_IMPORT("fsIsDirectory")   int32_t kryon_fsIsDirectory(const char* path);
KRYON_IMPORT("fsIsFile")        int32_t kryon_fsIsFile(const char* path);
KRYON_IMPORT("fsListDir")       int32_t kryon_fsListDir(const char* path, char* outBuf, uint32_t maxLen);
KRYON_IMPORT("fsGetTotalSpace") int32_t kryon_fsGetTotalSpace(const char* drive);
KRYON_IMPORT("fsGetUsedSpace")  int32_t kryon_fsGetUsedSpace(const char* drive);
KRYON_IMPORT("fsGetFreeSpace")  int32_t kryon_fsGetFreeSpace(const char* drive);
KRYON_IMPORT("fsGetFileMD5")    int32_t kryon_fsGetFileMD5(const char* path, char* outBuf, uint32_t maxLen);
KRYON_IMPORT("fsMountSD")       int32_t kryon_fsMountSD(void);
KRYON_IMPORT("fsUnmountSD")     void    kryon_fsUnmountSD(void);
KRYON_IMPORT("fsIsSDMounted")   int32_t kryon_fsIsSDMounted(void);
KRYON_IMPORT("fsPick")          int32_t kryon_fsPick(const char* title, int32_t isDir, char* outBuf, uint32_t maxLen);

KRYON_IMPORT("notify")           int32_t kryon_notify(const char* title, const char* msg, const char* icon, uint32_t durMs, int32_t sound);
KRYON_IMPORT("notifyDismiss")    int32_t kryon_notifyDismiss(uint32_t id);
KRYON_IMPORT("notifyClearAll")   void    kryon_notifyClearAll(void);
KRYON_IMPORT("ipcLaunch")        int32_t kryon_ipcLaunch(const char* appId, const char* argsJson);
KRYON_IMPORT("ipcGetLaunchArgs") int32_t kryon_ipcGetLaunchArgs(char* outBuf, uint32_t maxLen);

KRYON_IMPORT("netIsConnected") int32_t kryon_netIsConnected(void);
KRYON_IMPORT("netHasInternet") int32_t kryon_netHasInternet(void);
KRYON_IMPORT("netGetRSSI")     int32_t kryon_netGetRSSI(void);
KRYON_IMPORT("netGetIP")       int32_t kryon_netGetIP(char* outBuf, uint32_t maxLen);
KRYON_IMPORT("netGetSSID")     int32_t kryon_netGetSSID(char* outBuf, uint32_t maxLen);
KRYON_IMPORT("netGet")          int32_t kryon_netGet(const char* url, char* outBuf, uint32_t maxLen);
KRYON_IMPORT("netPost")         int32_t kryon_netPost(const char* url, const char* body, char* outBuf, uint32_t maxLen);
KRYON_IMPORT("netDownloadFile") int32_t kryon_netDownloadFile(const char* url, const char* dstPath);

KRYON_IMPORT("wsCreate")        int32_t kryon_wsCreate(const char* url, const char* protocol);
KRYON_IMPORT("wsSend")          void    kryon_wsSend(int32_t handle, const char* data);
KRYON_IMPORT("wsSendBinary")    void    kryon_wsSendBinary(int32_t handle, const uint8_t* buf, uint32_t len);
KRYON_IMPORT("wsClose")         void    kryon_wsClose(int32_t handle, int32_t code, const char* reason);
KRYON_IMPORT("wsPoll")          void    kryon_wsPoll(int32_t handle);
KRYON_IMPORT("wsGetReadyState") int32_t kryon_wsGetReadyState(int32_t handle);
KRYON_IMPORT("wsPopEvent")      int32_t kryon_wsPopEvent(int32_t handle, char* outBuf, uint32_t maxLen);
KRYON_IMPORT("wsDestroy")       void    kryon_wsDestroy(int32_t handle);

KRYON_IMPORT("httpListen")             int32_t  kryon_httpListen(int32_t port);
KRYON_IMPORT("httpStop")               int32_t  kryon_httpStop(void);
KRYON_IMPORT("httpIsRunning")          int32_t  kryon_httpIsRunning(void);
KRYON_IMPORT("httpGetPort")            int32_t  kryon_httpGetPort(void);
KRYON_IMPORT("httpGetURL")             int32_t  kryon_httpGetURL(char* outBuf, uint32_t maxLen);
KRYON_IMPORT("httpGetRequestsHandled") uint32_t kryon_httpGetRequestsHandled(void);
KRYON_IMPORT("httpGetUptimeMs")        uint32_t kryon_httpGetUptimeMs(void);
KRYON_IMPORT("httpServeStatic")        int32_t  kryon_httpServeStatic(const char* prefix, const char* fsPath);
KRYON_IMPORT("httpPoll")               void     kryon_httpPoll(void);
KRYON_IMPORT("httpReset")              void     kryon_httpReset(void);

KRYON_IMPORT("cloudAiAsk")     int32_t kryon_cloudAiAsk(const char* prompt, const char* sysPrompt, float temp, char* outBuf, uint32_t maxLen);
KRYON_IMPORT("cloudAiExtract") int32_t kryon_cloudAiExtract(const char* prompt, const char* data, const char* schema, char* outBuf, uint32_t maxLen);
KRYON_IMPORT("cloudAiStatus")  int32_t kryon_cloudAiStatus(int32_t* outUsed, int32_t* outLimit, int32_t* outRemaining);

// ============================================================================
// Hardware (GPIO, PWM, I2C, Crypto, Device, Math)
// ============================================================================
KRYON_IMPORT("pinMode")      void     kryon_pinMode(int32_t pin, int32_t mode);
KRYON_IMPORT("digitalWrite") void     kryon_digitalWrite(int32_t pin, int32_t val);
KRYON_IMPORT("digitalRead")  int32_t  kryon_digitalRead(int32_t pin);
KRYON_IMPORT("analogRead")   int32_t  kryon_analogRead(int32_t pin);
KRYON_IMPORT("analogWrite")  void     kryon_analogWrite(int32_t pin, int32_t val);
KRYON_IMPORT("pulseIn")      uint32_t kryon_pulseIn(int32_t pin, int32_t state, uint32_t timeout);

KRYON_IMPORT("pwmSetup")        int32_t kryon_pwmSetup(int32_t pin, uint32_t freq, int32_t res, int32_t ch);
KRYON_IMPORT("pwmWrite")        int32_t kryon_pwmWrite(int32_t pin, uint32_t duty);
KRYON_IMPORT("pwmSetDuty")      int32_t kryon_pwmSetDuty(int32_t pin, float pct);
KRYON_IMPORT("pwmSetFrequency") int32_t kryon_pwmSetFrequency(int32_t pin, uint32_t freq);
KRYON_IMPORT("pwmSetTone")      int32_t kryon_pwmSetTone(int32_t pin, uint32_t freq, uint32_t durMs);
KRYON_IMPORT("pwmStopTone")     int32_t kryon_pwmStopTone(int32_t pin);
KRYON_IMPORT("pwmSetServo")     int32_t kryon_pwmSetServo(int32_t pin, float angle, uint32_t minUs, uint32_t maxUs);
KRYON_IMPORT("pwmDetach")       int32_t kryon_pwmDetach(int32_t pin);
KRYON_IMPORT("pwmGetChannel")   int32_t kryon_pwmGetChannel(int32_t pin);
KRYON_IMPORT("pwmReset")        void    kryon_pwmReset(void);

KRYON_IMPORT("i2cBegin")        int32_t kryon_i2cBegin(int32_t sda, int32_t scl, uint32_t freq);
KRYON_IMPORT("i2cEnd")          int32_t kryon_i2cEnd(void);
KRYON_IMPORT("i2cScan")         int32_t kryon_i2cScan(uint8_t* outBuf, uint32_t maxLen);
KRYON_IMPORT("i2cPing")         int32_t kryon_i2cPing(int32_t addr);
KRYON_IMPORT("i2cReadReg")      int32_t kryon_i2cReadReg(int32_t addr, int32_t reg);
KRYON_IMPORT("i2cWriteReg")     int32_t kryon_i2cWriteReg(int32_t addr, int32_t reg, int32_t val);
KRYON_IMPORT("i2cReadReg16")    int32_t kryon_i2cReadReg16(int32_t addr, int32_t reg, int32_t littleEndian);
KRYON_IMPORT("i2cWriteReg16")   int32_t kryon_i2cWriteReg16(int32_t addr, int32_t reg, int32_t val, int32_t littleEndian);
KRYON_IMPORT("i2cReadRegBytes") int32_t kryon_i2cReadRegBytes(int32_t addr, int32_t reg, int32_t len, uint8_t* outBuf);
KRYON_IMPORT("i2cWrite")        int32_t kryon_i2cWrite(int32_t addr, const uint8_t* buf, uint32_t len);
KRYON_IMPORT("i2cRead")         int32_t kryon_i2cRead(int32_t addr, uint32_t len, uint8_t* outBuf);
KRYON_IMPORT("i2cReset")        void    kryon_i2cReset(void);

KRYON_IMPORT("cryptoSha256")      int32_t kryon_cryptoSha256(const char* inStr, char* outBuf, uint32_t maxLen);
KRYON_IMPORT("cryptoSha512")      int32_t kryon_cryptoSha512(const char* inStr, char* outBuf, uint32_t maxLen);
KRYON_IMPORT("cryptoHmacSha256")  int32_t kryon_cryptoHmacSha256(const char* key, const char* msg, char* outBuf, uint32_t maxLen);
KRYON_IMPORT("cryptoAesEncrypt")  int32_t kryon_cryptoAesEncrypt(const char* pt, const char* key, const char* iv, char* outBuf, uint32_t maxLen);
KRYON_IMPORT("cryptoAesDecrypt")  int32_t kryon_cryptoAesDecrypt(const char* ct, const char* key, const char* iv, char* outBuf, uint32_t maxLen);
KRYON_IMPORT("cryptoRandomBytes") int32_t kryon_cryptoRandomBytes(int32_t len, char* outBuf, uint32_t maxLen);
KRYON_IMPORT("cryptoRsaVerify")   int32_t kryon_cryptoRsaVerify(const char* pubKey, const char* msg, const char* sig);

KRYON_IMPORT("deviceGetName")           int32_t kryon_deviceGetName(char* outBuf, uint32_t maxLen);
KRYON_IMPORT("deviceHasTrackball")      int32_t kryon_deviceHasTrackball(void);
KRYON_IMPORT("deviceHasKeyboard")       int32_t kryon_deviceHasKeyboard(void);
KRYON_IMPORT("deviceHasSpeaker")        int32_t kryon_deviceHasSpeaker(void);
KRYON_IMPORT("deviceHasMicrophone")     int32_t kryon_deviceHasMicrophone(void);
KRYON_IMPORT("deviceHasRGB")            int32_t kryon_deviceHasRGB(void);
KRYON_IMPORT("deviceSetRGB")            int32_t kryon_deviceSetRGB(int32_t r, int32_t g, int32_t b);
KRYON_IMPORT("deviceHasTouch")          int32_t kryon_deviceHasTouch(void);
KRYON_IMPORT("deviceHasBattery")        int32_t kryon_deviceHasBattery(void);
KRYON_IMPORT("deviceGetBatteryPercent") int32_t kryon_deviceGetBatteryPercent(void);
KRYON_IMPORT("deviceGetBatteryVoltage") float   kryon_deviceGetBatteryVoltage(void);
KRYON_IMPORT("deviceIsCharging")        int32_t kryon_deviceIsCharging(void);
KRYON_IMPORT("deviceSetBrightness")     void    kryon_deviceSetBrightness(int32_t lvl);
KRYON_IMPORT("deviceGetBrightness")     int32_t kryon_deviceGetBrightness(void);

KRYON_IMPORT("micIsAvailable")          int32_t  kryon_micIsAvailable(void);
KRYON_IMPORT("micGetLevel")             int32_t  kryon_micGetLevel(void);
KRYON_IMPORT("micRecord")               int32_t  kryon_micRecord(const char* path, int32_t seconds);
KRYON_IMPORT("micRecordWithRate")       int32_t  kryon_micRecordWithRate(const char* path, int32_t seconds, int32_t sampleRate);
KRYON_IMPORT("micIsRecording")          int32_t  kryon_micIsRecording(void);
KRYON_IMPORT("micStop")                 void     kryon_micStop(void);
KRYON_IMPORT("micGetElapsedMs")         uint32_t kryon_micGetElapsedMs(void);
KRYON_IMPORT("micGetLastError")         int32_t  kryon_micGetLastError(char* outBuf, uint32_t maxLen);
KRYON_IMPORT("micStartStream")          int32_t  kryon_micStartStream(int32_t sampleRate);
KRYON_IMPORT("micStopStream")           void     kryon_micStopStream(void);
KRYON_IMPORT("micIsStreaming")          int32_t  kryon_micIsStreaming(void);
KRYON_IMPORT("micReadSamples")          int32_t  kryon_micReadSamples(int16_t* outBuf, int32_t maxSamples);

KRYON_IMPORT("mathSin")         float kryon_mathSin(float x);
KRYON_IMPORT("mathCos")         float kryon_mathCos(float x);
KRYON_IMPORT("mathTan")         float kryon_mathTan(float x);
KRYON_IMPORT("mathAsin")        float kryon_mathAsin(float x);
KRYON_IMPORT("mathAcos")        float kryon_mathAcos(float x);
KRYON_IMPORT("mathAtan2")       float kryon_mathAtan2(float y, float x);
KRYON_IMPORT("mathSqrt")        float kryon_mathSqrt(float x);
KRYON_IMPORT("mathHypot")       float kryon_mathHypot(float x, float y);
KRYON_IMPORT("mathClamp")       float kryon_mathClamp(float v, float lo, float hi);
KRYON_IMPORT("mathLerp")        float kryon_mathLerp(float a, float b, float t);
KRYON_IMPORT("mathMap")         float kryon_mathMap(float v, float inMin, float inMax, float outMin, float outMax);
KRYON_IMPORT("mathRandom")       float kryon_mathRandom(void);
KRYON_IMPORT("mathRandomRange")  float kryon_mathRandomRange(float lo, float hi);
KRYON_IMPORT("mathVec3Distance") float kryon_mathVec3Distance(float x0, float y0, float z0, float x1, float y1, float z1);
KRYON_IMPORT("mathDot3")         float kryon_mathDot3(float x0, float y0, float z0, float x1, float y1, float z1);
KRYON_IMPORT("mathCross3")       void  kryon_mathCross3(float x0, float y0, float z0, float x1, float y1, float z1, float* outVec3);
KRYON_IMPORT("mathMat4Identity") void  kryon_mathMat4Identity(float* outMat16);
KRYON_IMPORT("mathMat4Multiply") void  kryon_mathMat4Multiply(const float* a16, const float* b16, float* outMat16);

// ============================================================================
// Bluetooth, GPS, LocalAI & KryonEMU
// ============================================================================
KRYON_IMPORT("bleEnable")        int32_t kryon_bleEnable(void);
KRYON_IMPORT("bleDisable")       int32_t kryon_bleDisable(void);
KRYON_IMPORT("blePoll")          void    kryon_blePoll(void);
KRYON_IMPORT("bleGetState")      int32_t kryon_bleGetState(void);
KRYON_IMPORT("bleSetDeviceName") int32_t kryon_bleSetDeviceName(const char* name);
KRYON_IMPORT("bleGetDeviceName") int32_t kryon_bleGetDeviceName(char* outBuf, uint32_t maxLen);
KRYON_IMPORT("bleGetMacAddress") int32_t kryon_bleGetMacAddress(char* outBuf, uint32_t maxLen);
KRYON_IMPORT("bleScanStart")     int32_t kryon_bleScanStart(uint32_t durMs);
KRYON_IMPORT("bleScanStop")      void    kryon_bleScanStop(void);
KRYON_IMPORT("bleIsScanning")    int32_t kryon_bleIsScanning(void);
KRYON_IMPORT("blePopDiscovered") int32_t kryon_blePopDiscovered(char* addrBuf, char* nameBuf, uint32_t bufLen, int32_t* outRssi);
KRYON_IMPORT("bleConnect")       int32_t kryon_bleConnect(const char* addr);
KRYON_IMPORT("bleDisconnect")    int32_t kryon_bleDisconnect(int32_t connHandle);
KRYON_IMPORT("bleIsConnected")   int32_t kryon_bleIsConnected(int32_t connHandle);
KRYON_IMPORT("bleGetRSSI")       int32_t kryon_bleGetRSSI(int32_t connHandle);
KRYON_IMPORT("bleSetMTU")        int32_t kryon_bleSetMTU(int32_t connHandle, int32_t mtu);
KRYON_IMPORT("bleGetServices")   int32_t kryon_bleGetServices(int32_t connHandle, char* outBuf, uint32_t maxLen);
KRYON_IMPORT("bleReadChar")      int32_t kryon_bleReadChar(int32_t connHandle, const char* srvUuid, const char* charUuid, uint8_t* outBuf, uint32_t maxLen);
KRYON_IMPORT("bleWriteChar")     int32_t kryon_bleWriteChar(int32_t connHandle, const char* srvUuid, const char* charUuid, const uint8_t* buf, uint32_t len, int32_t noResp);
KRYON_IMPORT("bleSubscribeChar") int32_t kryon_bleSubscribeChar(int32_t connHandle, const char* srvUuid, const char* charUuid, int32_t enable);
KRYON_IMPORT("bleKbStart")       int32_t kryon_bleKbStart(const char* deviceName);
KRYON_IMPORT("bleKbStop")        void    kryon_bleKbStop(void);
KRYON_IMPORT("bleKbIsConnected") int32_t kryon_bleKbIsConnected(void);
KRYON_IMPORT("bleKbSendKey")     int32_t kryon_bleKbSendKey(int32_t keycode, int32_t modifiers);
KRYON_IMPORT("bleKbWrite")       int32_t kryon_bleKbWrite(const char* text);
KRYON_IMPORT("bleKbSendSpecial") int32_t kryon_bleKbSendSpecial(const char* key);
KRYON_IMPORT("bleKbSendMedia")   int32_t kryon_bleKbSendMedia(const char* key);

KRYON_IMPORT("gpsIsAvailable")     int32_t  kryon_gpsIsAvailable(void);
KRYON_IMPORT("gpsIsEnabled")       int32_t  kryon_gpsIsEnabled(void);
KRYON_IMPORT("gpsEnable")          int32_t  kryon_gpsEnable(void);
KRYON_IMPORT("gpsDisable")         int32_t  kryon_gpsDisable(void);
KRYON_IMPORT("gpsHasFix")          int32_t  kryon_gpsHasFix(void);
KRYON_IMPORT("gpsGetLocation")     int32_t  kryon_gpsGetLocation(double* lat, double* lon, double* alt, double* speed);
KRYON_IMPORT("gpsGetStatus")       int32_t  kryon_gpsGetStatus(int32_t* outSats, double* outHdop);
KRYON_IMPORT("gpsSyncTime")        int32_t  kryon_gpsSyncTime(void);
KRYON_IMPORT("gpsDistanceBetween") double   kryon_gpsDistanceBetween(double lat1, double lon1, double lat2, double lon2);
KRYON_IMPORT("gpsCourseTo")        double   kryon_gpsCourseTo(double lat1, double lon1, double lat2, double lon2);
KRYON_IMPORT("gpsIsInsideCircle")  int32_t  kryon_gpsIsInsideCircle(double lat, double lon, double cLat, double cLon, double radiusM);
KRYON_IMPORT("gpsSetRate")         int32_t  kryon_gpsSetRate(int32_t hz);
KRYON_IMPORT("gpsGetBaud")         uint32_t kryon_gpsGetBaud(void);

KRYON_IMPORT("aiLoad")         int32_t kryon_aiLoad(const char* path);
KRYON_IMPORT("aiUnload")       void    kryon_aiUnload(void);
KRYON_IMPORT("aiIsLoaded")     int32_t kryon_aiIsLoaded(void);
KRYON_IMPORT("aiStep")         int32_t kryon_aiStep(int32_t tokenId);
KRYON_IMPORT("aiDecode")       int32_t kryon_aiDecode(int32_t tokenId, char* outBuf, uint32_t maxLen);
KRYON_IMPORT("aiSetParam")     int32_t kryon_aiSetParam(const char* key, float val);
KRYON_IMPORT("aiBlitFrame")    int32_t kryon_aiBlitFrame(int32_t x, int32_t y);
KRYON_IMPORT("aiReset")        void    kryon_aiReset(void);
KRYON_IMPORT("aiGetLastError") int32_t kryon_aiGetLastError(char* outBuf, uint32_t maxLen);

KRYON_IMPORT("emuLoad")            int32_t kryon_emuLoad(const char* coreId, const char* romPath);
KRYON_IMPORT("emuLoadBuffer")      int32_t kryon_emuLoadBuffer(const char* coreId, const uint8_t* buf, uint32_t len);
KRYON_IMPORT("emuUnload")          void    kryon_emuUnload(void);
KRYON_IMPORT("emuStart")           int32_t kryon_emuStart(void);
KRYON_IMPORT("emuPause")           void    kryon_emuPause(void);
KRYON_IMPORT("emuResume")          void    kryon_emuResume(void);
KRYON_IMPORT("emuReset")           void    kryon_emuReset(int32_t hard);
KRYON_IMPORT("emuStepFrame")       int32_t kryon_emuStepFrame(void);
KRYON_IMPORT("emuStepInstruction") int32_t kryon_emuStepInstruction(void);
KRYON_IMPORT("emuIsRunning")       int32_t kryon_emuIsRunning(void);
KRYON_IMPORT("emuIsPaused")        int32_t kryon_emuIsPaused(void);
KRYON_IMPORT("emuSetSpeed")        void    kryon_emuSetSpeed(float speed);
KRYON_IMPORT("emuGetSpeed")        float   kryon_emuGetSpeed(void);
KRYON_IMPORT("emuSetFrameSkip")    void    kryon_emuSetFrameSkip(int32_t count);
KRYON_IMPORT("emuSetTargetFPS")    void    kryon_emuSetTargetFPS(float fps);
KRYON_IMPORT("emuSetVSync")        void    kryon_emuSetVSync(int32_t enable);
KRYON_IMPORT("emuSetButton")       void    kryon_emuSetButton(int32_t btn, int32_t pressed);
KRYON_IMPORT("emuSetInputMask")    void    kryon_emuSetInputMask(int32_t mask);
KRYON_IMPORT("emuSetViewport")     void    kryon_emuSetViewport(int32_t x, int32_t y, int32_t w, int32_t h, int32_t mode);
KRYON_IMPORT("emuSetRotation")     void    kryon_emuSetRotation(int32_t deg);

// Home Launcher Role APIs (WAMR .wasm with "role": "home_launcher" only)
KRYON_IMPORT("sysAppsList")        int32_t kryon_sysAppsList(char* outJson, uint32_t maxLen);
KRYON_IMPORT("sysAppsLaunch")      int32_t kryon_sysAppsLaunch(const char* appId, const char* argsJson);
KRYON_IMPORT("sysAppsUninstall")   int32_t kryon_sysAppsUninstall(const char* appId);
KRYON_IMPORT("sysAppsInfo")        int32_t kryon_sysAppsInfo(const char* appId, char* outJson, uint32_t maxLen);
KRYON_IMPORT("sysAppsGetIcon")     int32_t kryon_sysAppsGetIcon(const char* appId, uint16_t* outRgb565, uint32_t maxPixels, int32_t targetSize);
KRYON_IMPORT("sysWidgetsList")     int32_t kryon_sysWidgetsList(char* outJson, uint32_t maxLen);
KRYON_IMPORT("sysWidgetsGetData")  int32_t kryon_sysWidgetsGetData(const char* widgetId, char* outJson, uint32_t maxLen);
KRYON_IMPORT("sysWidgetsOnClick")  int32_t kryon_sysWidgetsOnClick(const char* widgetId);
KRYON_IMPORT("sysRoleRequest")     int32_t kryon_sysRoleRequest(const char* role);
KRYON_IMPORT("emuScreenshot")      int32_t kryon_emuScreenshot(const char* path);
KRYON_IMPORT("emuSetVolume")       void    kryon_emuSetVolume(int32_t vol);
KRYON_IMPORT("emuGetVolume")       int32_t kryon_emuGetVolume(void);
KRYON_IMPORT("emuSetMute")         void    kryon_emuSetMute(int32_t mute);
KRYON_IMPORT("emuIsMuted")         int32_t kryon_emuIsMuted(void);
KRYON_IMPORT("emuSaveState")       int32_t kryon_emuSaveState(const char* slot);
KRYON_IMPORT("emuLoadState")       int32_t kryon_emuLoadState(const char* slot);
KRYON_IMPORT("emuHasState")        int32_t kryon_emuHasState(const char* slot);
KRYON_IMPORT("emuDeleteState")     int32_t kryon_emuDeleteState(const char* slot);
KRYON_IMPORT("emuSaveSRAM")        int32_t kryon_emuSaveSRAM(void);
KRYON_IMPORT("emuLoadSRAM")        int32_t kryon_emuLoadSRAM(void);
KRYON_IMPORT("emuRead8")           int32_t kryon_emuRead8(int32_t addr);
KRYON_IMPORT("emuWrite8")          void    kryon_emuWrite8(int32_t addr, int32_t val);
KRYON_IMPORT("emuAddCheat")        int32_t kryon_emuAddCheat(const char* code, const char* desc);
KRYON_IMPORT("emuRemoveCheat")     int32_t kryon_emuRemoveCheat(const char* code);
KRYON_IMPORT("emuClearCheats")     void    kryon_emuClearCheats(void);
KRYON_IMPORT("emuLoadWithOptions")       int32_t kryon_emuLoadWithOptions(const char* coreId, const char* romPath, const char* options);
KRYON_IMPORT("emuLoadBufferWithOptions") int32_t kryon_emuLoadBufferWithOptions(const char* coreId, const uint8_t* buf, uint32_t len, const char* options);
KRYON_IMPORT("emuSetPointer")            void    kryon_emuSetPointer(int32_t x, int32_t y, int32_t pressed);
KRYON_IMPORT("emuGetCores")              int32_t kryon_emuGetCores(char* outBuf, uint32_t maxLen);
KRYON_IMPORT("emuGetState")              int32_t kryon_emuGetState(void);

#ifdef __cplusplus
}
#endif

#endif // KRYON_WASM_SDK_H
