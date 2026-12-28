#include "WAMRBindings.h"
#include "../WAMRRuntime.h"
#include "../../BindingBridge.h"
#include "../../JSBindings.h"
#include "../../../Hal/Bluetooth/BluetoothEngine.h"
#include "../../../Hal/GPS/GPSEngine.h"
#if !defined(KRYONOS_DISABLE_LOCAL_AI)
#include "../../../LocalAI/AIEngine.h"
#endif
#include "../../../Emulator/KryonEmuEngine.h"

void wamr_engines_cleanup() {
    KryonEmu::KryonEmuEngine::getInstance().unload();
}

// ============================================================================
// Bluetooth (BluetoothEngine - Central, GATT, Advertiser, HID Keyboard)
// ============================================================================
static int32_t w_ble_enable(wasm_exec_env_t env)  { (void)env; return BluetoothEngine::enable() ? 1 : 0; }
static int32_t w_ble_disable(wasm_exec_env_t env) { (void)env; return BluetoothEngine::disable() ? 1 : 0; }
static void    w_ble_poll(wasm_exec_env_t env)    { (void)env; BluetoothEngine::poll(); }
static int32_t w_ble_getState(wasm_exec_env_t env) { (void)env; return BluetoothEngine::isEnabled() ? 1 : 0; }
static int32_t w_ble_setDeviceName(wasm_exec_env_t env, uint32_t name_off) {
    const char* name = wamr_get_str(env, name_off);
    if (!name) return 0;
    BluetoothEngine::setDeviceName(String(name));
    return 1;
}
static int32_t w_ble_getDeviceName(wasm_exec_env_t env, uint32_t out_buf, uint32_t max_len) {
    return wamr_write_str(env, out_buf, max_len, BluetoothEngine::getDeviceName().c_str());
}
static int32_t w_ble_getMacAddress(wasm_exec_env_t env, uint32_t out_buf, uint32_t max_len) {
    return wamr_write_str(env, out_buf, max_len, BluetoothEngine::getMacAddress().c_str());
}
static int32_t w_ble_scanStart(wasm_exec_env_t env, uint32_t durMs) {
    (void)env; return BluetoothEngine::startScan(durMs, false) ? 1 : 0;
}
static void    w_ble_scanStop(wasm_exec_env_t env)   { (void)env; BluetoothEngine::stopScan(); }
static int32_t w_ble_isScanning(wasm_exec_env_t env) { (void)env; return BluetoothEngine::isScanning() ? 1 : 0; }
static int32_t w_ble_popDiscovered(wasm_exec_env_t env, uint32_t addr_buf, uint32_t name_buf, uint32_t buf_len, uint32_t rssi_off) {
    DiscoveredDeviceData dev = {};
    if (!BluetoothEngine::popDiscoveredDevice(&dev)) return 0;
    wamr_write_str(env, addr_buf, buf_len, dev.address);
    wamr_write_str(env, name_buf, buf_len, dev.name);
    int32_t* pRssi = (int32_t*)wamr_get_ptr(env, rssi_off, sizeof(int32_t));
    if (pRssi) *pRssi = dev.rssi;
    return 1;
}
static int32_t w_ble_connect(wasm_exec_env_t env, uint32_t addr_off) {
    const char* addr = wamr_get_str(env, addr_off);
    return addr ? BluetoothEngine::connectClient(String(addr), 5000) : -1;
}
static int32_t w_ble_disconnect(wasm_exec_env_t env, int32_t h) { (void)env; return BluetoothEngine::disconnectClient(h) ? 1 : 0; }
static int32_t w_ble_isConnected(wasm_exec_env_t env, int32_t h) { (void)env; return BluetoothEngine::isClientConnected(h) ? 1 : 0; }
static int32_t w_ble_getRSSI(wasm_exec_env_t env, int32_t h) { (void)env; return BluetoothEngine::getClientRSSI(h); }
static int32_t w_ble_setMTU(wasm_exec_env_t env, int32_t h, int32_t mtu) { (void)env; return BluetoothEngine::setClientMTU(h, (uint16_t)mtu) ? 1 : 0; }
static int32_t w_ble_getServices(wasm_exec_env_t env, int32_t h, uint32_t out_buf, uint32_t max_len) {
    return wamr_write_str(env, out_buf, max_len, BluetoothEngine::getClientServicesJson(h).c_str());
}
static int32_t w_ble_readChar(wasm_exec_env_t env, int32_t h, uint32_t srv_off, uint32_t chr_off, uint32_t out_buf, uint32_t max_len) {
    const char* srv = wamr_get_str(env, srv_off);
    const char* chr = wamr_get_str(env, chr_off);
    void* dst = wamr_get_ptr(env, out_buf, max_len);
    if (!srv || !chr || !dst) return -1;
    size_t outLen = max_len;
    if (!BluetoothEngine::readCharacteristic(h, String(srv), String(chr), (uint8_t*)dst, &outLen)) return -1;
    return (int32_t)outLen;
}
static int32_t w_ble_writeChar(wasm_exec_env_t env, int32_t h, uint32_t srv_off, uint32_t chr_off, uint32_t buf_off, uint32_t len, int32_t noResp) {
    const char* srv = wamr_get_str(env, srv_off);
    const char* chr = wamr_get_str(env, chr_off);
    const uint8_t* src = (const uint8_t*)wamr_get_ptr(env, buf_off, len);
    if (!srv || !chr || !src) return 0;
    return BluetoothEngine::writeCharacteristic(h, String(srv), String(chr), src, len, noResp != 0) ? 1 : 0;
}
static int32_t w_ble_subscribeChar(wasm_exec_env_t env, int32_t h, uint32_t srv_off, uint32_t chr_off, int32_t en) {
    const char* srv = wamr_get_str(env, srv_off);
    const char* chr = wamr_get_str(env, chr_off);
    if (!srv || !chr) return 0;
    return BluetoothEngine::subscribeCharacteristic(h, String(srv), String(chr), en != 0) ? 1 : 0;
}
static int32_t w_ble_kbStart(wasm_exec_env_t env, uint32_t name_off) {
    const char* name = wamr_get_str(env, name_off);
    return BluetoothEngine::startKeyboard(name ? String(name) : "KryonOS Keyboard") ? 1 : 0;
}
static void    w_ble_kbStop(wasm_exec_env_t env)        { (void)env; BluetoothEngine::stopKeyboard(); }
static int32_t w_ble_kbIsConnected(wasm_exec_env_t env) { (void)env; return BluetoothEngine::isKeyboardConnected() ? 1 : 0; }
static int32_t w_ble_kbSendKey(wasm_exec_env_t env, int32_t key, int32_t mods) { (void)env; return BluetoothEngine::sendHidKey((uint8_t)key, (uint8_t)mods) ? 1 : 0; }
static int32_t w_ble_kbWrite(wasm_exec_env_t env, uint32_t txt_off) {
    const char* txt = wamr_get_str(env, txt_off);
    return txt && BluetoothEngine::sendHidString(String(txt)) ? 1 : 0;
}
static int32_t w_ble_kbSendSpecial(wasm_exec_env_t env, uint32_t key_off) {
    const char* k = wamr_get_str(env, key_off);
    return k && BluetoothEngine::sendHidSpecial(String(k)) ? 1 : 0;
}
static int32_t w_ble_kbSendMedia(wasm_exec_env_t env, uint32_t key_off) {
    const char* k = wamr_get_str(env, key_off);
    return k && BluetoothEngine::sendHidMedia(String(k)) ? 1 : 0;
}

// ============================================================================
// GPS (GPSEngine)
// ============================================================================
static int32_t w_gps_isAvailable(wasm_exec_env_t env) { (void)env; return GPSEngine::isAvailable() ? 1 : 0; }
static int32_t w_gps_isEnabled(wasm_exec_env_t env)   { (void)env; return GPSEngine::isMasterEnabled() ? 1 : 0; }
static int32_t w_gps_enable(wasm_exec_env_t env) {
    (void)env;
    if (!JSBindings::checkLocationPermission()) return 0;
    return GPSEngine::acquireHold(JSBindings::getAppPackageName()) ? 1 : 0;
}
static int32_t w_gps_disable(wasm_exec_env_t env)     { (void)env; return GPSEngine::releaseHold(JSBindings::getAppPackageName()) ? 1 : 0; }
static int32_t w_gps_hasFix(wasm_exec_env_t env) {
    (void)env;
    if (!JSBindings::checkLocationPermission()) return 0;
    return GPSEngine::hasFix() ? 1 : 0;
}
static int32_t w_gps_getLocation(wasm_exec_env_t env, uint32_t lat_off, uint32_t lon_off, uint32_t alt_off, uint32_t spd_off) {
    if (!JSBindings::checkLocationPermission()) return 0;
    GPSLocationData loc = {};
    if (!GPSEngine::getLocation(loc) || !loc.isValid) return 0;
    double* pLat = (double*)wamr_get_ptr(env, lat_off, sizeof(double));
    double* pLon = (double*)wamr_get_ptr(env, lon_off, sizeof(double));
    double* pAlt = (double*)wamr_get_ptr(env, alt_off, sizeof(double));
    double* pSpd = (double*)wamr_get_ptr(env, spd_off, sizeof(double));
    if (pLat) *pLat = loc.latitude;
    if (pLon) *pLon = loc.longitude;
    if (pAlt) *pAlt = loc.altitudeMeters;
    if (pSpd) *pSpd = loc.speedKmh;
    return 1;
}
static int32_t w_gps_getStatus(wasm_exec_env_t env, uint32_t sats_off, uint32_t hdop_off) {
    if (!JSBindings::checkLocationPermission()) return 0;
    GPSStatusData st = {};
    if (!GPSEngine::getStatus(st)) return 0;
    int32_t* pSats = (int32_t*)wamr_get_ptr(env, sats_off, sizeof(int32_t));
    double* pHdop  = (double*)wamr_get_ptr(env, hdop_off, sizeof(double));
    if (pSats) *pSats = st.satellitesTracked;
    if (pHdop) *pHdop = st.hdop;
    return st.hasFix ? 1 : 0;
}
static int32_t w_gps_syncTime(wasm_exec_env_t env) { (void)env; return GPSEngine::syncSystemTime() ? 1 : 0; }
static double  w_gps_distanceBetween(wasm_exec_env_t env, double lat1, double lon1, double lat2, double lon2) {
    (void)env; return GPSEngine::distanceBetween(lat1, lon1, lat2, lon2);
}
static double  w_gps_courseTo(wasm_exec_env_t env, double lat1, double lon1, double lat2, double lon2) {
    (void)env; return GPSEngine::courseTo(lat1, lon1, lat2, lon2);
}
static int32_t w_gps_isInsideCircle(wasm_exec_env_t env, double lat, double lon, double cLat, double cLon, double rad) {
    (void)env; return GPSEngine::isInsideCircle(lat, lon, cLat, cLon, rad) ? 1 : 0;
}
static int32_t w_gps_setRate(wasm_exec_env_t env, int32_t hz) { (void)env; return GPSEngine::setRate((uint8_t)hz) ? 1 : 0; }
static uint32_t w_gps_getBaud(wasm_exec_env_t env) { (void)env; return GPSEngine::getBaud(); }

// ============================================================================
// LocalAI (AIEngine)
// ============================================================================
#if !defined(KRYONOS_DISABLE_LOCAL_AI)
static int32_t w_ai_load(wasm_exec_env_t env, uint32_t path_off) {
    const char* raw = wamr_get_str(env, path_off);
    String p;
    if (!raw || !WAMRBindings::checkSandboxPath(raw, p)) return 0;
    return LocalAI::AIEngine::getInstance().loadModel(p.c_str()) ? 1 : 0;
}
static void    w_ai_unload(wasm_exec_env_t env)   { (void)env; LocalAI::AIEngine::getInstance().unload(); }
static int32_t w_ai_isLoaded(wasm_exec_env_t env) { (void)env; return LocalAI::AIEngine::getInstance().isLoaded() ? 1 : 0; }
static int32_t w_ai_step(wasm_exec_env_t env, int32_t tokenId) { (void)env; return LocalAI::AIEngine::getInstance().step(tokenId); }
static int32_t w_ai_decode(wasm_exec_env_t env, int32_t tokenId, uint32_t out_buf, uint32_t max_len) {
    return wamr_write_str(env, out_buf, max_len, LocalAI::AIEngine::getInstance().decode(tokenId).c_str());
}
static int32_t w_ai_setParam(wasm_exec_env_t env, uint32_t key_off, float val) {
    const char* k = wamr_get_str(env, key_off);
    return k && LocalAI::AIEngine::getInstance().setParam(String(k), val) ? 1 : 0;
}
static int32_t w_ai_blitFrame(wasm_exec_env_t env, int32_t x, int32_t y) {
    (void)env; return LocalAI::AIEngine::getInstance().blitLastFrame(x, y) ? 1 : 0;
}
static void    w_ai_reset(wasm_exec_env_t env)    { (void)env; LocalAI::AIEngine::getInstance().reset(); }
static int32_t w_ai_getLastError(wasm_exec_env_t env, uint32_t out_buf, uint32_t max_len) {
    return wamr_write_str(env, out_buf, max_len, LocalAI::AIEngine::getInstance().getLastError().c_str());
}
#endif

// ============================================================================
// KryonEMU (KryonEmuEngine)
// ============================================================================
static int32_t w_emu_load(wasm_exec_env_t env, uint32_t core_off, uint32_t rom_off) {
    const char* core = wamr_get_str(env, core_off);
    const char* raw = wamr_get_str(env, rom_off);
    String p;
    if (!core || !raw || !WAMRBindings::checkSandboxPath(raw, p)) return 0;
    KryonEmu::KryonEmuEngine::getInstance().init(WAMRBindings::getTFT());
    return KryonEmu::KryonEmuEngine::getInstance().load(core, p.c_str()) ? 1 : 0;
}
static int32_t w_emu_loadBuffer(wasm_exec_env_t env, uint32_t core_off, uint32_t buf_off, uint32_t len) {
    const char* core = wamr_get_str(env, core_off);
    const uint8_t* ptr = (const uint8_t*)wamr_get_ptr(env, buf_off, len);
    if (!core || !ptr) return 0;
    KryonEmu::KryonEmuEngine::getInstance().init(WAMRBindings::getTFT());
    return KryonEmu::KryonEmuEngine::getInstance().loadBuffer(core, ptr, len) ? 1 : 0;
}
static void    w_emu_unload(wasm_exec_env_t env)   { (void)env; KryonEmu::KryonEmuEngine::getInstance().unload(); }
static int32_t w_emu_start(wasm_exec_env_t env)    { (void)env; return KryonEmu::KryonEmuEngine::getInstance().start() ? 1 : 0; }
static void    w_emu_pause(wasm_exec_env_t env)    { (void)env; KryonEmu::KryonEmuEngine::getInstance().pause(); }
static void    w_emu_resume(wasm_exec_env_t env)   { (void)env; KryonEmu::KryonEmuEngine::getInstance().resume(); }
static void    w_emu_reset(wasm_exec_env_t env, int32_t hard) { (void)env; KryonEmu::KryonEmuEngine::getInstance().reset(hard != 0); }
static int32_t w_emu_stepFrame(wasm_exec_env_t env) { (void)env; return KryonEmu::KryonEmuEngine::getInstance().stepFrame() ? 1 : 0; }
static int32_t w_emu_stepInstruction(wasm_exec_env_t env) { (void)env; return KryonEmu::KryonEmuEngine::getInstance().stepInstruction() ? 1 : 0; }
static int32_t w_emu_isRunning(wasm_exec_env_t env) { (void)env; return KryonEmu::KryonEmuEngine::getInstance().isRunning() ? 1 : 0; }
static int32_t w_emu_isPaused(wasm_exec_env_t env)  { (void)env; return KryonEmu::KryonEmuEngine::getInstance().isPaused() ? 1 : 0; }
static void    w_emu_setSpeed(wasm_exec_env_t env, float spd) { (void)env; KryonEmu::KryonEmuEngine::getInstance().setSpeed(spd); }
static float   w_emu_getSpeed(wasm_exec_env_t env)  { (void)env; return KryonEmu::KryonEmuEngine::getInstance().getSpeed(); }
static void    w_emu_setFrameSkip(wasm_exec_env_t env, int32_t n) { (void)env; KryonEmu::KryonEmuEngine::getInstance().setFrameSkip((uint8_t)n); }
static void    w_emu_setTargetFPS(wasm_exec_env_t env, float fps) { (void)env; KryonEmu::KryonEmuEngine::getInstance().setTargetFPS(fps); }
static void    w_emu_setVSync(wasm_exec_env_t env, int32_t en) { (void)env; KryonEmu::KryonEmuEngine::getInstance().setVSync(en != 0); }
static void    w_emu_setButton(wasm_exec_env_t env, int32_t btn, int32_t pressed) {
    (void)env; KryonEmu::KryonEmuEngine::getInstance().setButton((uint16_t)btn, pressed != 0, 0);
}
static void    w_emu_setInputMask(wasm_exec_env_t env, int32_t mask) {
    (void)env; KryonEmu::KryonEmuEngine::getInstance().setInputMask((uint16_t)mask, 0);
}
static void    w_emu_setViewport(wasm_exec_env_t env, int32_t x, int32_t y, int32_t w, int32_t h, int32_t mode) {
    (void)env; KryonEmu::KryonEmuEngine::getInstance().setViewport(x, y, w, h, (KryonEmu::ScaleMode)mode);
}
static void    w_emu_setRotation(wasm_exec_env_t env, int32_t deg) { (void)env; KryonEmu::KryonEmuEngine::getInstance().setRotation((uint16_t)deg); }
static int32_t w_emu_screenshot(wasm_exec_env_t env, uint32_t path_off) {
    const char* raw = wamr_get_str(env, path_off);
    String p;
    if (!raw || !WAMRBindings::checkSandboxPath(raw, p)) return 0;
    return KryonEmu::KryonEmuEngine::getInstance().screenshot(p.c_str()) ? 1 : 0;
}
static void    w_emu_setVolume(wasm_exec_env_t env, int32_t vol) { (void)env; KryonEmu::KryonEmuEngine::getInstance().setVolume((uint8_t)vol); }
static int32_t w_emu_getVolume(wasm_exec_env_t env) { (void)env; return KryonEmu::KryonEmuEngine::getInstance().getVolume(); }
static void    w_emu_setMute(wasm_exec_env_t env, int32_t m) { (void)env; KryonEmu::KryonEmuEngine::getInstance().setMute(m != 0); }
static int32_t w_emu_isMuted(wasm_exec_env_t env) { (void)env; return KryonEmu::KryonEmuEngine::getInstance().isMuted() ? 1 : 0; }
static int32_t w_emu_saveState(wasm_exec_env_t env, uint32_t slot_off) {
    const char* s = wamr_get_str(env, slot_off);
    return s && KryonEmu::KryonEmuEngine::getInstance().saveState(s) ? 1 : 0;
}
static int32_t w_emu_loadState(wasm_exec_env_t env, uint32_t slot_off) {
    const char* s = wamr_get_str(env, slot_off);
    return s && KryonEmu::KryonEmuEngine::getInstance().loadState(s) ? 1 : 0;
}
static int32_t w_emu_hasState(wasm_exec_env_t env, uint32_t slot_off) {
    const char* s = wamr_get_str(env, slot_off);
    return s && KryonEmu::KryonEmuEngine::getInstance().hasState(s) ? 1 : 0;
}
static int32_t w_emu_deleteState(wasm_exec_env_t env, uint32_t slot_off) {
    const char* s = wamr_get_str(env, slot_off);
    return s && KryonEmu::KryonEmuEngine::getInstance().deleteState(s) ? 1 : 0;
}
static int32_t w_emu_saveSRAM(wasm_exec_env_t env) { (void)env; return KryonEmu::KryonEmuEngine::getInstance().saveSRAM() ? 1 : 0; }
static int32_t w_emu_loadSRAM(wasm_exec_env_t env) { (void)env; return KryonEmu::KryonEmuEngine::getInstance().loadSRAM() ? 1 : 0; }
static int32_t w_emu_read8(wasm_exec_env_t env, int32_t addr) { (void)env; return KryonEmu::KryonEmuEngine::getInstance().read8((uint16_t)addr); }
static void    w_emu_write8(wasm_exec_env_t env, int32_t addr, int32_t val) { (void)env; KryonEmu::KryonEmuEngine::getInstance().write8((uint16_t)addr, (uint8_t)val); }
static int32_t w_emu_addCheat(wasm_exec_env_t env, uint32_t code_off, uint32_t desc_off) {
    const char* c = wamr_get_str(env, code_off);
    const char* d = wamr_get_str(env, desc_off);
    return c && KryonEmu::KryonEmuEngine::getInstance().addCheat(c, d ? d : "") ? 1 : 0;
}
static int32_t w_emu_removeCheat(wasm_exec_env_t env, uint32_t code_off) {
    const char* c = wamr_get_str(env, code_off);
    return c && KryonEmu::KryonEmuEngine::getInstance().removeCheat(c) ? 1 : 0;
}
static int32_t w_emu_loadWithOptions(wasm_exec_env_t env, uint32_t core_off, uint32_t rom_off, uint32_t opt_off) {
    const char* core = wamr_get_str(env, core_off);
    const char* raw = wamr_get_str(env, rom_off);
    const char* opt = opt_off ? wamr_get_str(env, opt_off) : nullptr;
    String p;
    if (!core || !raw || !WAMRBindings::checkSandboxPath(raw, p)) return 0;
    KryonEmu::KryonEmuEngine::getInstance().init(WAMRBindings::getTFT());
    return KryonEmu::KryonEmuEngine::getInstance().load(core, p.c_str(), opt) ? 1 : 0;
}
static int32_t w_emu_loadBufferWithOptions(wasm_exec_env_t env, uint32_t core_off, uint32_t buf_off, uint32_t len, uint32_t opt_off) {
    const char* core = wamr_get_str(env, core_off);
    const uint8_t* ptr = (const uint8_t*)wamr_get_ptr(env, buf_off, len);
    const char* opt = opt_off ? wamr_get_str(env, opt_off) : nullptr;
    if (!core || !ptr) return 0;
    KryonEmu::KryonEmuEngine::getInstance().init(WAMRBindings::getTFT());
    return KryonEmu::KryonEmuEngine::getInstance().loadBuffer(core, ptr, len, opt) ? 1 : 0;
}
static void w_emu_setPointer(wasm_exec_env_t env, int32_t x, int32_t y, int32_t pressed) {
    (void)env;
    KryonEmu::KryonEmuEngine::getInstance().setPointer(x, y, pressed != 0);
}
static int32_t w_emu_getCores(wasm_exec_env_t env, uint32_t out_off, uint32_t max_len) {
    char* out = (char*)wamr_get_ptr(env, out_off, max_len);
    if (!out || max_len == 0) return 0;
    auto cores = KryonEmu::KryonEmuEngine::getInstance().getCores();
    String s;
    for (size_t i = 0; i < cores.size(); ++i) {
        if (i > 0) s += ",";
        s += cores[i];
    }
    strncpy(out, s.c_str(), max_len - 1);
    out[max_len - 1] = '\0';
    return (int32_t)strlen(out);
}
static int32_t w_emu_getState(wasm_exec_env_t env) {
    (void)env;
    return (int32_t)KryonEmu::KryonEmuEngine::getInstance().getState();
}
static void    w_emu_clearCheats(wasm_exec_env_t env) { (void)env; KryonEmu::KryonEmuEngine::getInstance().clearCheats(); }

static NativeSymbol g_engine_natives[] = {
    // Bluetooth
    { "bleEnable",          (void*)w_ble_enable,          "()i",       nullptr },
    { "bleDisable",         (void*)w_ble_disable,         "()i",       nullptr },
    { "blePoll",            (void*)w_ble_poll,            "()",        nullptr },
    { "bleGetState",        (void*)w_ble_getState,        "()i",       nullptr },
    { "bleSetDeviceName",   (void*)w_ble_setDeviceName,   "(i)i",      nullptr },
    { "bleGetDeviceName",   (void*)w_ble_getDeviceName,   "(ii)i",     nullptr },
    { "bleGetMacAddress",   (void*)w_ble_getMacAddress,   "(ii)i",     nullptr },
    { "bleScanStart",       (void*)w_ble_scanStart,       "(i)i",      nullptr },
    { "bleScanStop",        (void*)w_ble_scanStop,        "()",        nullptr },
    { "bleIsScanning",      (void*)w_ble_isScanning,      "()i",       nullptr },
    { "blePopDiscovered",   (void*)w_ble_popDiscovered,   "(iiii)i",   nullptr },
    { "bleConnect",         (void*)w_ble_connect,         "(i)i",      nullptr },
    { "bleDisconnect",      (void*)w_ble_disconnect,      "(i)i",      nullptr },
    { "bleIsConnected",     (void*)w_ble_isConnected,     "(i)i",      nullptr },
    { "bleGetRSSI",         (void*)w_ble_getRSSI,         "(i)i",      nullptr },
    { "bleSetMTU",          (void*)w_ble_setMTU,          "(ii)i",     nullptr },
    { "bleGetServices",     (void*)w_ble_getServices,     "(iii)i",    nullptr },
    { "bleReadChar",        (void*)w_ble_readChar,        "(iiiii)i",  nullptr },
    { "bleWriteChar",       (void*)w_ble_writeChar,       "(iiiiii)i", nullptr },
    { "bleSubscribeChar",   (void*)w_ble_subscribeChar,   "(iiii)i",   nullptr },
    { "bleKbStart",         (void*)w_ble_kbStart,         "(i)i",      nullptr },
    { "bleKbStop",          (void*)w_ble_kbStop,          "()",        nullptr },
    { "bleKbIsConnected",   (void*)w_ble_kbIsConnected,   "()i",       nullptr },
    { "bleKbSendKey",       (void*)w_ble_kbSendKey,       "(ii)i",     nullptr },
    { "bleKbWrite",         (void*)w_ble_kbWrite,         "(i)i",      nullptr },
    { "bleKbSendSpecial",   (void*)w_ble_kbSendSpecial,   "(i)i",      nullptr },
    { "bleKbSendMedia",     (void*)w_ble_kbSendMedia,     "(i)i",      nullptr },
    // GPS
    { "gpsIsAvailable",     (void*)w_gps_isAvailable,     "()i",       nullptr },
    { "gpsIsEnabled",       (void*)w_gps_isEnabled,       "()i",       nullptr },
    { "gpsEnable",          (void*)w_gps_enable,          "()i",       nullptr },
    { "gpsDisable",         (void*)w_gps_disable,         "()i",       nullptr },
    { "gpsHasFix",          (void*)w_gps_hasFix,          "()i",       nullptr },
    { "gpsGetLocation",     (void*)w_gps_getLocation,     "(iiii)i",   nullptr },
    { "gpsGetStatus",       (void*)w_gps_getStatus,       "(ii)i",     nullptr },
    { "gpsSyncTime",        (void*)w_gps_syncTime,        "()i",       nullptr },
    { "gpsDistanceBetween", (void*)w_gps_distanceBetween, "(FFFF)F",   nullptr },
    { "gpsCourseTo",        (void*)w_gps_courseTo,        "(FFFF)F",   nullptr },
    { "gpsIsInsideCircle",  (void*)w_gps_isInsideCircle,  "(FFFFF)i",  nullptr },
    { "gpsSetRate",         (void*)w_gps_setRate,         "(i)i",      nullptr },
    { "gpsGetBaud",         (void*)w_gps_getBaud,         "()i",       nullptr },
    // LocalAI
#if !defined(KRYONOS_DISABLE_LOCAL_AI)
    { "aiLoad",         (void*)w_ai_load,         "(i)i",   nullptr },
    { "aiUnload",       (void*)w_ai_unload,       "()",     nullptr },
    { "aiIsLoaded",     (void*)w_ai_isLoaded,     "()i",    nullptr },
    { "aiStep",         (void*)w_ai_step,         "(i)i",   nullptr },
    { "aiDecode",       (void*)w_ai_decode,       "(iii)i", nullptr },
    { "aiSetParam",     (void*)w_ai_setParam,     "(if)i",  nullptr },
    { "aiBlitFrame",    (void*)w_ai_blitFrame,    "(ii)i",  nullptr },
    { "aiReset",        (void*)w_ai_reset,        "()",     nullptr },
    { "aiGetLastError", (void*)w_ai_getLastError, "(ii)i",  nullptr },
#endif
    // KryonEMU
    { "emuLoad",            (void*)w_emu_load,            "(ii)i",    nullptr },
    { "emuLoadBuffer",      (void*)w_emu_loadBuffer,      "(iii)i",   nullptr },
    { "emuUnload",          (void*)w_emu_unload,          "()",       nullptr },
    { "emuStart",           (void*)w_emu_start,           "()i",      nullptr },
    { "emuPause",           (void*)w_emu_pause,           "()",       nullptr },
    { "emuResume",          (void*)w_emu_resume,          "()",       nullptr },
    { "emuReset",           (void*)w_emu_reset,           "(i)",      nullptr },
    { "emuStepFrame",       (void*)w_emu_stepFrame,       "()i",      nullptr },
    { "emuStepInstruction", (void*)w_emu_stepInstruction, "()i",      nullptr },
    { "emuIsRunning",       (void*)w_emu_isRunning,       "()i",      nullptr },
    { "emuIsPaused",        (void*)w_emu_isPaused,        "()i",      nullptr },
    { "emuSetSpeed",        (void*)w_emu_setSpeed,        "(f)",      nullptr },
    { "emuGetSpeed",        (void*)w_emu_getSpeed,        "()f",      nullptr },
    { "emuSetFrameSkip",    (void*)w_emu_setFrameSkip,    "(i)",      nullptr },
    { "emuSetTargetFPS",    (void*)w_emu_setTargetFPS,    "(f)",      nullptr },
    { "emuSetVSync",        (void*)w_emu_setVSync,        "(i)",      nullptr },
    { "emuSetButton",       (void*)w_emu_setButton,       "(ii)",     nullptr },
    { "emuSetInputMask",    (void*)w_emu_setInputMask,    "(i)",      nullptr },
    { "emuSetViewport",     (void*)w_emu_setViewport,     "(iiiii)",  nullptr },
    { "emuSetRotation",     (void*)w_emu_setRotation,     "(i)",      nullptr },
    { "emuScreenshot",      (void*)w_emu_screenshot,      "(i)i",     nullptr },
    { "emuSetVolume",       (void*)w_emu_setVolume,       "(i)",      nullptr },
    { "emuGetVolume",       (void*)w_emu_getVolume,       "()i",      nullptr },
    { "emuSetMute",         (void*)w_emu_setMute,         "(i)",      nullptr },
    { "emuIsMuted",         (void*)w_emu_isMuted,         "()i",      nullptr },
    { "emuSaveState",       (void*)w_emu_saveState,       "(i)i",     nullptr },
    { "emuLoadState",       (void*)w_emu_loadState,       "(i)i",     nullptr },
    { "emuHasState",        (void*)w_emu_hasState,        "(i)i",     nullptr },
    { "emuDeleteState",     (void*)w_emu_deleteState,     "(i)i",     nullptr },
    { "emuSaveSRAM",        (void*)w_emu_saveSRAM,        "()i",      nullptr },
    { "emuLoadSRAM",        (void*)w_emu_loadSRAM,        "()i",      nullptr },
    { "emuRead8",           (void*)w_emu_read8,           "(i)i",     nullptr },
    { "emuWrite8",          (void*)w_emu_write8,          "(ii)",     nullptr },
    { "emuAddCheat",        (void*)w_emu_addCheat,        "(ii)i",    nullptr },
    { "emuRemoveCheat",     (void*)w_emu_removeCheat,     "(i)i",     nullptr },
    { "emuClearCheats",           (void*)w_emu_clearCheats,           "()",       nullptr },
    { "emuLoadWithOptions",       (void*)w_emu_loadWithOptions,       "(iii)i",   nullptr },
    { "emuLoadBufferWithOptions", (void*)w_emu_loadBufferWithOptions, "(iiii)i",  nullptr },
    { "emuSetPointer",            (void*)w_emu_setPointer,            "(iii)",    nullptr },
    { "emuGetCores",              (void*)w_emu_getCores,              "(ii)i",    nullptr },
    { "emuGetState",              (void*)w_emu_getState,              "()i",      nullptr },
};

void WAMRBindings::registerEngineSymbols() {
    wasm_runtime_register_natives("kryon", g_engine_natives, sizeof(g_engine_natives) / sizeof(NativeSymbol));
}
