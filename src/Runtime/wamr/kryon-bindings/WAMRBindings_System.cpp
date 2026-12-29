#include "WAMRBindings.h"
#include "../WAMRRuntime.h"
#include "../../BindingBridge.h"
#include "../../JSBindings.h"
#include "../../NetworkClient.h"
#include "../../WebSocketClient.h"
#include "../../HTTPServerEngine.h"
#include "../../../Hal/Audio/AudioEngine.h"
#include "../../../Hal/Microphone/Microphone.h"
#include "../../../Hal/Boards/Board.h"
#include "../../../FileSystem/FileSystem.h"
#include "../../../FileSystem/Dialogs/FilePickerDialog.h"
#include "../../../Settings/TouchDriver.h"
#include "../../../Keyboard/MyKeyboard.h"
#include "../../../Kernel/Services/NotificationManager.h"
#include "../../../Kernel/Services/IPCManager.h"
#include "../../../Kernel/Services/KryonCloud/KryonCloudAI.h"
#include "../../../Kernel/WiFiManager.h"
#include "../../../Kernel/TimeManager.h"
#include <vector>

static std::vector<JSWebSocket*> s_wamrWebSockets;

void wamr_system_cleanup() {
    Microphone::stopStream();
    Microphone::stop();
    if (hasRGBLED()) setRGBLED(0, 0, 0);
    AudioEngine::stop();
    NotificationManager::clearAll();
    HTTPServerEngine::reset(nullptr);
    for (JSWebSocket* ws : s_wamrWebSockets) {
        if (ws) delete ws;
    }
    s_wamrWebSockets.clear();
}

// ============================================================================
// System, Logging & Time
// ============================================================================
static uint32_t w_millis(wasm_exec_env_t env) { (void)env; return (uint32_t)millis(); }
static uint32_t w_micros(wasm_exec_env_t env) { (void)env; return (uint32_t)micros(); }
static void w_delay(wasm_exec_env_t env, uint32_t ms) {
    (void)env;
    static uint32_t s_lastIdleYieldMs = 0;
    static uint32_t s_lastNotifMs = 0;
    if (ms > 0) {
        delay(ms);
        s_lastIdleYieldMs = millis();
    } else {
        uint32_t now = millis();
        if (now - s_lastIdleYieldMs >= 40) {
            vTaskDelay(1);
            s_lastIdleYieldMs = now;
        } else {
            taskYIELD();
        }
    }
    uint32_t now = millis();
    if (NotificationManager::hasActiveNotification() && (now - s_lastNotifMs >= 33)) {
        TFT_eSPI* tft = WAMRBindings::getTFT();
        if (tft) NotificationManager::updateAndRender(tft, WAMRBindings::getActiveSprite() == nullptr);
        s_lastNotifMs = now;
    }
}
static void w_delayMicroseconds(wasm_exec_env_t env, uint32_t us) { (void)env; delayMicroseconds(us); }
static int32_t w_shouldExit(wasm_exec_env_t env) { (void)env; return WAMRRuntime::shouldExit() ? 1 : 0; }
static void w_exit(wasm_exec_env_t env) {
    WAMRRuntime::requestProgrammaticExit();
    wasm_module_inst_t inst = wasm_runtime_get_module_inst(env);
    if (inst) {
        wasm_runtime_set_exception(inst, "OS_EXIT");
    }
}
static void w_print(wasm_exec_env_t env, uint32_t str_off) {
    const char* s = wamr_get_str(env, str_off);
    if (s) Serial.println(s);
}
static int32_t w_getOSVersion(wasm_exec_env_t env, uint32_t out_buf, uint32_t max_len) {
    return wamr_write_str(env, out_buf, max_len, KRYONOS_VERSION);
}
static int32_t w_getAPILevel(wasm_exec_env_t env) { (void)env; return KRYONOS_API_LEVEL; }
static void w_restart(wasm_exec_env_t env) { (void)env; ESP.restart(); }

static int32_t w_getTime(wasm_exec_env_t env, uint32_t out_buf, uint32_t max_len) {
    return wamr_write_str(env, out_buf, max_len, TimeManager::getFormattedTime().c_str());
}
static int32_t w_getDate(wasm_exec_env_t env, uint32_t out_buf, uint32_t max_len) {
    return wamr_write_str(env, out_buf, max_len, TimeManager::getFormattedDate().c_str());
}
static int32_t w_getYear(wasm_exec_env_t env)    { (void)env; return TimeManager::getYear(); }
static int32_t w_getMonth(wasm_exec_env_t env)   { (void)env; return TimeManager::getMonth(); }
static int32_t w_getDay(wasm_exec_env_t env)     { (void)env; return TimeManager::getDay(); }
static int32_t w_getSeconds(wasm_exec_env_t env) { (void)env; return TimeManager::getSeconds(); }

// ============================================================================
// Touch & Keyboard
// ============================================================================
static int32_t w_getTouch(wasm_exec_env_t env, uint32_t x_off, uint32_t y_off) {
    int32_t* px = (int32_t*)wamr_get_ptr(env, x_off, sizeof(int32_t));
    int32_t* py = (int32_t*)wamr_get_ptr(env, y_off, sizeof(int32_t));
    if (!px || !py) return 0;
    uint16_t tx = 0, ty = 0;
    if (TouchDriver::getTouch(&tx, &ty)) {
        extern void kryon_notifyLauncherActivity();
        kryon_notifyLauncherActivity();
        *px = (int32_t)tx;
        *py = (int32_t)ty;
        return 1;
    }
    return 0;
}

static int32_t w_prompt(wasm_exec_env_t env, uint32_t init_off, uint32_t msg_off, int32_t max_input, uint32_t out_buf, uint32_t max_len) {
    const char* initTxt = wamr_get_str(env, init_off);
    const char* msg = wamr_get_str(env, msg_off);
    WAMRBindings::waitForDisplay();
    String res = MyKeyboard::getString(initTxt ? String(initTxt) : "", msg ? String(msg) : "Input", max_input > 0 ? max_input : 30);
    return wamr_write_str(env, out_buf, max_len, res.c_str());
}

static int32_t w_kb_isAvailable(wasm_exec_env_t env) { (void)env; return hasKeyboard() ? 1 : 0; }
static int32_t w_kb_hasKey(wasm_exec_env_t env)      { (void)env; return hasKeyInput() ? 1 : 0; }
static int32_t w_kb_getKey(wasm_exec_env_t env)      { (void)env; return (int32_t)keyToChar(getKeyInput()); }
static void w_kb_clear(wasm_exec_env_t env)          { (void)env; clearKeyboardBuffer(); }
static void w_kb_setBacklight(wasm_exec_env_t env, int32_t en) { (void)env; setKeyboardBacklight(en != 0); }
static void w_kb_setBacklightLevel(wasm_exec_env_t env, int32_t lvl) { (void)env; setKeyboardBacklightLevel((uint8_t)lvl); }
static int32_t w_kb_getBacklightLevel(wasm_exec_env_t env) { (void)env; return getKeyboardBacklightLevel(); }

// ============================================================================
// Trackball
// ============================================================================
static void w_tb_getDelta(wasm_exec_env_t env, uint32_t dx_off, uint32_t dy_off) {
    int16_t dx = 0, dy = 0;
    getTrackballDelta(&dx, &dy);
    int32_t* pdx = (int32_t*)wamr_get_ptr(env, dx_off, sizeof(int32_t));
    int32_t* pdy = (int32_t*)wamr_get_ptr(env, dy_off, sizeof(int32_t));
    if (pdx) *pdx = dx;
    if (pdy) *pdy = dy;
}
static int32_t w_tb_isPressed(wasm_exec_env_t env) { (void)env; return isTrackballPressed() ? 1 : 0; }
static int32_t w_tb_isClicked(wasm_exec_env_t env) { (void)env; return isTrackballClicked() ? 1 : 0; }
static void w_tb_reset(wasm_exec_env_t env)        { (void)env; resetTrackball(); }
static void w_tb_getRawCounts(wasm_exec_env_t env, uint32_t u_off, uint32_t d_off, uint32_t l_off, uint32_t r_off) {
    uint8_t u = 0, d = 0, l = 0, r = 0;
    getTrackballRawCounts(&u, &d, &l, &r);
    int32_t* pu = (int32_t*)wamr_get_ptr(env, u_off, sizeof(int32_t));
    int32_t* pd = (int32_t*)wamr_get_ptr(env, d_off, sizeof(int32_t));
    int32_t* pl = (int32_t*)wamr_get_ptr(env, l_off, sizeof(int32_t));
    int32_t* pr = (int32_t*)wamr_get_ptr(env, r_off, sizeof(int32_t));
    if (pu) *pu = u; if (pd) *pd = d; if (pl) *pl = l; if (pr) *pr = r;
}

// ============================================================================
// Audio / Speaker (AudioEngine)
// ============================================================================
static int32_t w_spk_play(wasm_exec_env_t env, uint32_t path_off) {
    const char* raw = wamr_get_str(env, path_off);
    String p;
    if (!raw || !WAMRBindings::checkSandboxPath(raw, p)) return 0;
    return AudioEngine::play(p.c_str()) ? 1 : 0;
}
static int32_t w_spk_playWav(wasm_exec_env_t env, uint32_t path_off) {
    const char* raw = wamr_get_str(env, path_off);
    String p;
    if (!raw || !WAMRBindings::checkSandboxPath(raw, p)) return 0;
    return AudioEngine::playWav(p.c_str()) ? 1 : 0;
}
static int32_t w_spk_playMp3(wasm_exec_env_t env, uint32_t path_off) {
    const char* raw = wamr_get_str(env, path_off);
    String p;
    if (!raw || !WAMRBindings::checkSandboxPath(raw, p)) return 0;
    return AudioEngine::playMp3(p.c_str()) ? 1 : 0;
}
static int32_t w_spk_playTone(wasm_exec_env_t env, uint32_t freq, uint32_t durMs, int32_t vol) {
    (void)env; return AudioEngine::playTone(freq, durMs, (uint8_t)vol) ? 1 : 0;
}
static int32_t w_spk_playBeep(wasm_exec_env_t env, uint32_t preset_off) {
    const char* s = wamr_get_str(env, preset_off);
    return AudioEngine::playBeep(s ? s : "click") ? 1 : 0;
}
static void w_spk_stop(wasm_exec_env_t env)   { (void)env; AudioEngine::stop(); }
static void w_spk_pause(wasm_exec_env_t env)  { (void)env; AudioEngine::pause(); }
static void w_spk_resume(wasm_exec_env_t env) { (void)env; AudioEngine::resume(); }
static int32_t w_spk_isPlaying(wasm_exec_env_t env) { (void)env; return AudioEngine::isPlaying() ? 1 : 0; }
static void w_spk_setVolume(wasm_exec_env_t env, int32_t v) { (void)env; AudioEngine::setVolume((uint8_t)v); }
static int32_t w_spk_getVolume(wasm_exec_env_t env) { (void)env; return AudioEngine::getVolume(); }
static void w_spk_mute(wasm_exec_env_t env, int32_t m) { (void)env; AudioEngine::mute(m != 0); }
static int32_t w_spk_isMuted(wasm_exec_env_t env) { (void)env; return AudioEngine::isMuted() ? 1 : 0; }

// ============================================================================
// Microphone
// ============================================================================
static int32_t w_mic_isAvailable(wasm_exec_env_t env) { (void)env; return Microphone::isAvailable() ? 1 : 0; }
static int32_t w_mic_getLevel(wasm_exec_env_t env) {
    (void)env;
    if (!Microphone::isAvailable() || !JSBindings::checkMicrophonePermission(false)) return 0;
    return Microphone::getLevel();
}
static int32_t w_mic_record(wasm_exec_env_t env, uint32_t path_off, int32_t seconds) {
    const char* raw = wamr_get_str(env, path_off);
    String p;
    if (!raw || seconds <= 0 || !Microphone::isAvailable() || !JSBindings::checkMicrophonePermission() || !WAMRBindings::checkSandboxPath(raw, p)) return 0;
    return Microphone::record(p.c_str(), (uint32_t)seconds) ? 1 : 0;
}
static int32_t w_mic_recordWithRate(wasm_exec_env_t env, uint32_t path_off, int32_t seconds, int32_t sampleRate) {
    const char* raw = wamr_get_str(env, path_off);
    String p;
    if (!raw || seconds <= 0 || !Microphone::isAvailable() || !JSBindings::checkMicrophonePermission() || !WAMRBindings::checkSandboxPath(raw, p)) return 0;
    return Microphone::record(p.c_str(), (uint32_t)seconds, (uint32_t)sampleRate) ? 1 : 0;
}
static int32_t w_mic_isRecording(wasm_exec_env_t env) { (void)env; return Microphone::isRecording() ? 1 : 0; }
static void w_mic_stop(wasm_exec_env_t env) { (void)env; Microphone::stop(); }
static uint32_t w_mic_getElapsedMs(wasm_exec_env_t env) { (void)env; return Microphone::getElapsedMs(); }
static int32_t w_mic_getLastError(wasm_exec_env_t env, uint32_t out_buf, uint32_t max_len) {
    return wamr_write_str(env, out_buf, max_len, Microphone::getLastError());
}
static int32_t w_mic_startStream(wasm_exec_env_t env, int32_t sampleRate) {
    (void)env;
    if (!Microphone::isAvailable() || !JSBindings::checkMicrophonePermission(false)) return 0;
    return Microphone::startStream((uint32_t)sampleRate) ? 1 : 0;
}
static void w_mic_stopStream(wasm_exec_env_t env) { (void)env; Microphone::stopStream(); }
static int32_t w_mic_isStreaming(wasm_exec_env_t env) { (void)env; return Microphone::isStreaming() ? 1 : 0; }
static int32_t w_mic_readSamples(wasm_exec_env_t env, uint32_t out_off, int32_t maxSamples) {
    if (maxSamples <= 0) return 0;
    int16_t* dst = (int16_t*)wamr_get_ptr(env, out_off, (uint32_t)maxSamples * sizeof(int16_t));
    if (!dst) return 0;
    return (int32_t)Microphone::readSamples(dst, (size_t)maxSamples);
}

// ============================================================================
// FileSystem (Sandboxed)
// ============================================================================
static int32_t w_fs_readText(wasm_exec_env_t env, uint32_t path_off, uint32_t out_buf, uint32_t max_len) {
    const char* raw = wamr_get_str(env, path_off);
    String p;
    if (!raw || !WAMRBindings::checkSandboxPath(raw, p)) return -1;
    String content = FileSystem::readTextFile(p.c_str());
    return wamr_write_str(env, out_buf, max_len, content.c_str());
}
static int32_t w_fs_writeText(wasm_exec_env_t env, uint32_t path_off, uint32_t data_off) {
    const char* raw = wamr_get_str(env, path_off);
    const char* data = wamr_get_str(env, data_off);
    String p;
    if (!raw || !data || !WAMRBindings::checkSandboxPath(raw, p)) return 0;
    return FileSystem::writeTextFile(p.c_str(), data) ? 1 : 0;
}
static int32_t w_fs_appendText(wasm_exec_env_t env, uint32_t path_off, uint32_t data_off) {
    const char* raw = wamr_get_str(env, path_off);
    const char* data = wamr_get_str(env, data_off);
    String p;
    if (!raw || !data || !WAMRBindings::checkSandboxPath(raw, p)) return 0;
    return FileSystem::appendTextFile(p.c_str(), data) ? 1 : 0;
}
static int32_t w_fs_exists(wasm_exec_env_t env, uint32_t path_off) {
    const char* raw = wamr_get_str(env, path_off);
    String p;
    if (!raw || !WAMRBindings::checkSandboxPath(raw, p)) return 0;
    return FileSystem::exists(p.c_str()) ? 1 : 0;
}
static int32_t w_fs_delete(wasm_exec_env_t env, uint32_t path_off) {
    const char* raw = wamr_get_str(env, path_off);
    String p;
    if (!raw || !WAMRBindings::checkSandboxPath(raw, p)) return 0;
    return FileSystem::deleteFile(p.c_str()) ? 1 : 0;
}
static int32_t w_fs_mkdir(wasm_exec_env_t env, uint32_t path_off) {
    const char* raw = wamr_get_str(env, path_off);
    String p;
    if (!raw || !WAMRBindings::checkSandboxPath(raw, p)) return 0;
    return FileSystem::mkdir(p.c_str()) ? 1 : 0;
}
static int32_t w_fs_getFileSize(wasm_exec_env_t env, uint32_t path_off) {
    const char* raw = wamr_get_str(env, path_off);
    String p;
    if (!raw || !WAMRBindings::checkSandboxPath(raw, p)) return -1;
    return (int32_t)FileSystem::getFileSize(p.c_str());
}
static int32_t w_fs_readBinary(wasm_exec_env_t env, uint32_t path_off, uint32_t out_buf, uint32_t max_len) {
    const char* raw = wamr_get_str(env, path_off);
    String p;
    if (!raw || !WAMRBindings::checkSandboxPath(raw, p)) return -1;
    void* dst = wamr_get_ptr(env, out_buf, max_len);
    if (!dst) return -1;
    FSLockGuard lock;
    File f = FileSystem::openFile(p.c_str(), "r");
    if (!f) return -1;
    size_t n = f.read((uint8_t*)dst, max_len);
    f.close();
    return (int32_t)n;
}
static int32_t w_fs_writeBinary(wasm_exec_env_t env, uint32_t path_off, uint32_t buf_off, uint32_t len) {
    const char* raw = wamr_get_str(env, path_off);
    String p;
    if (!raw || !WAMRBindings::checkSandboxPath(raw, p)) return 0;
    const uint8_t* src = (const uint8_t*)wamr_get_ptr(env, buf_off, len);
    if (!src) return 0;
    FSLockGuard lock;
    File f = FileSystem::openFile(p.c_str(), "w");
    if (!f) return 0;
    size_t n = f.write(src, len);
    f.close();
    return (n == len) ? 1 : 0;
}
static int32_t w_fs_copyFile(wasm_exec_env_t env, uint32_t src_off, uint32_t dst_off) {
    const char* rawS = wamr_get_str(env, src_off);
    const char* rawD = wamr_get_str(env, dst_off);
    String s, d;
    if (!rawS || !rawD || !WAMRBindings::checkSandboxPath(rawS, s) || !WAMRBindings::checkSandboxPath(rawD, d)) return 0;
    return FileSystem::copyFile(s.c_str(), d.c_str()) ? 1 : 0;
}
static int32_t w_fs_renameFile(wasm_exec_env_t env, uint32_t src_off, uint32_t dst_off) {
    const char* rawS = wamr_get_str(env, src_off);
    const char* rawD = wamr_get_str(env, dst_off);
    String s, d;
    if (!rawS || !rawD || !WAMRBindings::checkSandboxPath(rawS, s) || !WAMRBindings::checkSandboxPath(rawD, d)) return 0;
    return FileSystem::renameFile(s.c_str(), d.c_str()) ? 1 : 0;
}
static int32_t w_fs_rmdir(wasm_exec_env_t env, uint32_t path_off, int32_t recursive) {
    const char* raw = wamr_get_str(env, path_off);
    String p;
    if (!raw || !WAMRBindings::checkSandboxPath(raw, p)) return 0;
    return FileSystem::rmdir(p.c_str(), recursive != 0) ? 1 : 0;
}
static int32_t w_fs_isDirectory(wasm_exec_env_t env, uint32_t path_off) {
    const char* raw = wamr_get_str(env, path_off);
    String p;
    if (!raw || !WAMRBindings::checkSandboxPath(raw, p)) return 0;
    return FileSystem::isDirectory(p.c_str()) ? 1 : 0;
}
static int32_t w_fs_isFile(wasm_exec_env_t env, uint32_t path_off) {
    const char* raw = wamr_get_str(env, path_off);
    String p;
    if (!raw || !WAMRBindings::checkSandboxPath(raw, p)) return 0;
    return FileSystem::isFile(p.c_str()) ? 1 : 0;
}
static int32_t w_fs_listDir(wasm_exec_env_t env, uint32_t path_off, uint32_t out_buf, uint32_t max_len) {
    const char* raw = wamr_get_str(env, path_off);
    String p;
    if (!raw || !WAMRBindings::checkSandboxPath(raw, p)) return -1;
    String files[64];
    int count = FileSystem::listDir(p.c_str(), files, 64);
    String joined = "";
    for (int i = 0; i < count; i++) {
        if (i > 0) joined += "\n";
        joined += files[i];
    }
    wamr_write_str(env, out_buf, max_len, joined.c_str());
    return count;
}
// An app gets 32 bits: what does not fit is the largest number that does
static int32_t spaceForApp(uint64_t bytes) {
    return bytes > INT32_MAX ? INT32_MAX : (int32_t)bytes;
}
static int32_t w_fs_getTotalSpace(wasm_exec_env_t env, uint32_t drv_off) {
    const char* d = wamr_get_str(env, drv_off);
    return spaceForApp(FileSystem::getTotalSpace(d ? d : "/local"));
}
static int32_t w_fs_getUsedSpace(wasm_exec_env_t env, uint32_t drv_off) {
    const char* d = wamr_get_str(env, drv_off);
    return spaceForApp(FileSystem::getUsedSpace(d ? d : "/local"));
}
static int32_t w_fs_getFreeSpace(wasm_exec_env_t env, uint32_t drv_off) {
    const char* d = wamr_get_str(env, drv_off);
    return spaceForApp(FileSystem::getFreeSpace(d ? d : "/local"));
}
static int32_t w_fs_getFileMD5(wasm_exec_env_t env, uint32_t path_off, uint32_t out_buf, uint32_t max_len) {
    const char* raw = wamr_get_str(env, path_off);
    String p;
    if (!raw || !WAMRBindings::checkSandboxPath(raw, p)) return -1;
    return wamr_write_str(env, out_buf, max_len, FileSystem::getFileMD5(p.c_str()).c_str());
}
static int32_t w_fs_mountSD(wasm_exec_env_t env)   { (void)env; return FileSystem::mountSD() ? 1 : 0; }
static void    w_fs_unmountSD(wasm_exec_env_t env) { (void)env; FileSystem::unmountSD(); }
static int32_t w_fs_isSDMounted(wasm_exec_env_t env) { (void)env; return FileSystem::isSDMounted() ? 1 : 0; }
static int32_t w_fs_pick(wasm_exec_env_t env, uint32_t title_off, int32_t isDir, uint32_t out_buf, uint32_t max_len) {
    const char* title = wamr_get_str(env, title_off);
    FilePickerOptions opts;
    if (title) opts.title = title;
    opts.isDirectoryPicker = (isDir != 0);
    opts.sandboxRoot = WAMRBindings::getSandboxRoot();
    String chosen = FilePickerDialog::show(WAMRBindings::getTFT(), opts);
    return wamr_write_str(env, out_buf, max_len, chosen.c_str());
}

// ============================================================================
// Notifications & IPC
// ============================================================================
static int32_t w_notify(wasm_exec_env_t env, uint32_t title_off, uint32_t msg_off, uint32_t icon_off, uint32_t durMs, int32_t sound) {
    const char* t = wamr_get_str(env, title_off);
    const char* m = wamr_get_str(env, msg_off);
    const char* ic = wamr_get_str(env, icon_off);
    return NotificationManager::post(t ? t : "", m ? m : "", ic ? ic : "info", durMs, sound != 0);
}
static int32_t w_notify_dismiss(wasm_exec_env_t env, uint32_t id) { (void)env; return NotificationManager::dismiss(id) ? 1 : 0; }
static void w_notify_clearAll(wasm_exec_env_t env) { (void)env; NotificationManager::clearAll(); }
static int32_t w_ipc_launch(wasm_exec_env_t env, uint32_t app_off, uint32_t args_off) {
    const char* app = wamr_get_str(env, app_off);
    const char* args = wamr_get_str(env, args_off);
    if (!app) return 0;
    return IPCManager::requestLaunch(String(app), args ? String(args) : "{}") ? 1 : 0;
}
static int32_t w_ipc_getLaunchArgs(wasm_exec_env_t env, uint32_t out_buf, uint32_t max_len) {
    return wamr_write_str(env, out_buf, max_len, IPCManager::getLaunchArgs().c_str());
}

// ============================================================================
// WiFi & NetworkClient
// ============================================================================
static int32_t w_net_isConnected(wasm_exec_env_t env) { (void)env; return WiFiManager::isConnected() ? 1 : 0; }
static int32_t w_net_hasInternet(wasm_exec_env_t env) { (void)env; return WiFiManager::hasInternet() ? 1 : 0; }
static int32_t w_net_getRSSI(wasm_exec_env_t env)     { (void)env; return WiFiManager::getRSSI(); }
static int32_t w_net_getIP(wasm_exec_env_t env, uint32_t out_buf, uint32_t max_len) {
    return wamr_write_str(env, out_buf, max_len, WiFiManager::getIP().c_str());
}
static int32_t w_net_getSSID(wasm_exec_env_t env, uint32_t out_buf, uint32_t max_len) {
    return wamr_write_str(env, out_buf, max_len, WiFiManager::getSSID().c_str());
}
static int32_t w_net_get(wasm_exec_env_t env, uint32_t url_off, uint32_t out_buf, uint32_t max_len) {
    const char* url = wamr_get_str(env, url_off);
    if (!url) return -1;
    std::map<String, String> headers;
    HttpResponse res = KryonHttpClient::request("GET", String(url), "", headers);
    wamr_write_str(env, out_buf, max_len, res.body.c_str());
    return res.status;
}
static int32_t w_net_post(wasm_exec_env_t env, uint32_t url_off, uint32_t body_off, uint32_t out_buf, uint32_t max_len) {
    const char* url = wamr_get_str(env, url_off);
    const char* body = wamr_get_str(env, body_off);
    if (!url) return -1;
    std::map<String, String> headers;
    headers["Content-Type"] = "application/json";
    HttpResponse res = KryonHttpClient::request("POST", String(url), body ? String(body) : "", headers);
    wamr_write_str(env, out_buf, max_len, res.body.c_str());
    return res.status;
}
static int32_t w_net_downloadFile(wasm_exec_env_t env, uint32_t url_off, uint32_t dst_off) {
    const char* url = wamr_get_str(env, url_off);
    const char* rawD = wamr_get_str(env, dst_off);
    String dst;
    if (!url || !rawD || !WAMRBindings::checkSandboxPath(rawD, dst)) return 0;
    return KryonHttpClient::downloadFile(String(url), dst) ? 1 : 0;
}

// ============================================================================
// WebSocket (JSWebSocket)
// ============================================================================
static int32_t w_ws_create(wasm_exec_env_t env, uint32_t url_off, uint32_t proto_off) {
    const char* url = wamr_get_str(env, url_off);
    const char* proto = wamr_get_str(env, proto_off);
    if (!url) return -1;
    JSWebSocket* ws = new JSWebSocket(String(url), proto ? String(proto) : "");
    s_wamrWebSockets.push_back(ws);
    return (int32_t)(s_wamrWebSockets.size() - 1);
}
static void w_ws_send(wasm_exec_env_t env, int32_t handle, uint32_t data_off) {
    if (handle < 0 || handle >= (int32_t)s_wamrWebSockets.size() || !s_wamrWebSockets[handle]) return;
    const char* d = wamr_get_str(env, data_off);
    if (d) s_wamrWebSockets[handle]->send(String(d));
}
static void w_ws_sendBinary(wasm_exec_env_t env, int32_t handle, uint32_t buf_off, uint32_t len) {
    if (handle < 0 || handle >= (int32_t)s_wamrWebSockets.size() || !s_wamrWebSockets[handle]) return;
    const uint8_t* ptr = (const uint8_t*)wamr_get_ptr(env, buf_off, len);
    if (ptr) s_wamrWebSockets[handle]->sendBinary(ptr, len);
}
static void w_ws_close(wasm_exec_env_t env, int32_t handle, int32_t code, uint32_t reason_off) {
    if (handle < 0 || handle >= (int32_t)s_wamrWebSockets.size() || !s_wamrWebSockets[handle]) return;
    const char* r = wamr_get_str(env, reason_off);
    s_wamrWebSockets[handle]->close((uint16_t)(code > 0 ? code : 1000), r ? String(r) : "Normal closure");
}
static void w_ws_poll(wasm_exec_env_t env, int32_t handle) {
    (void)env;
    if (handle >= 0 && handle < (int32_t)s_wamrWebSockets.size() && s_wamrWebSockets[handle]) {
        s_wamrWebSockets[handle]->poll();
    }
}
static int32_t w_ws_getReadyState(wasm_exec_env_t env, int32_t handle) {
    (void)env;
    if (handle < 0 || handle >= (int32_t)s_wamrWebSockets.size() || !s_wamrWebSockets[handle]) return 3;
    return s_wamrWebSockets[handle]->getReadyState();
}
static int32_t w_ws_popEvent(wasm_exec_env_t env, int32_t handle, uint32_t out_buf, uint32_t max_len) {
    if (handle < 0 || handle >= (int32_t)s_wamrWebSockets.size() || !s_wamrWebSockets[handle]) return -1;
    if (!s_wamrWebSockets[handle]->hasPendingEvents()) return -1;
    WSEvent ev = s_wamrWebSockets[handle]->popEvent();
    wamr_write_str(env, out_buf, max_len, ev.data.c_str());
    return ev.type;
}
static void w_ws_destroy(wasm_exec_env_t env, int32_t handle) {
    (void)env;
    if (handle >= 0 && handle < (int32_t)s_wamrWebSockets.size() && s_wamrWebSockets[handle]) {
        delete s_wamrWebSockets[handle];
        s_wamrWebSockets[handle] = nullptr;
    }
}

// ============================================================================
// HTTP Server (HTTPServerEngine)
// ============================================================================
static int32_t w_http_listen(wasm_exec_env_t env, int32_t port) { (void)env; return HTTPServerEngine::listen((uint16_t)port) ? 1 : 0; }
static int32_t w_http_stop(wasm_exec_env_t env) { (void)env; return HTTPServerEngine::stop() ? 1 : 0; }
static int32_t w_http_isRunning(wasm_exec_env_t env) { (void)env; return HTTPServerEngine::isRunning() ? 1 : 0; }
static int32_t w_http_getPort(wasm_exec_env_t env) { (void)env; return HTTPServerEngine::getPort(); }
static int32_t w_http_getURL(wasm_exec_env_t env, uint32_t out_buf, uint32_t max_len) {
    return wamr_write_str(env, out_buf, max_len, HTTPServerEngine::getURL().c_str());
}
static uint32_t w_http_getRequestsHandled(wasm_exec_env_t env) { (void)env; return HTTPServerEngine::getRequestsHandled(); }
static uint32_t w_http_getUptimeMs(wasm_exec_env_t env) { (void)env; return HTTPServerEngine::getUptimeMs(); }
static int32_t w_http_serveStatic(wasm_exec_env_t env, uint32_t prefix_off, uint32_t fs_off) {
    const char* prefix = wamr_get_str(env, prefix_off);
    const char* rawFs = wamr_get_str(env, fs_off);
    String p;
    if (!prefix || !rawFs || !WAMRBindings::checkSandboxPath(rawFs, p)) return 0;
    return HTTPServerEngine::addStaticRoute(String(prefix), p) ? 1 : 0;
}
static void w_http_poll(wasm_exec_env_t env) { (void)env; HTTPServerEngine::poll(nullptr); }
static void w_http_reset(wasm_exec_env_t env) { (void)env; HTTPServerEngine::reset(nullptr); }

// ============================================================================
// KryonCloud AI (KryonCloudAI)
// ============================================================================
static int32_t w_cloud_ai_ask(wasm_exec_env_t env, uint32_t prompt_off, uint32_t sys_off, float temp, uint32_t out_buf, uint32_t max_len) {
    const char* prompt = wamr_get_str(env, prompt_off);
    const char* sys = wamr_get_str(env, sys_off);
    if (!prompt) return 0;
    String outText;
    AiUsageStats usage;
    bool ok = KryonCloudAI::ask(String(prompt), outText, usage, temp, false, sys ? String(sys) : "");
    wamr_write_str(env, out_buf, max_len, outText.c_str());
    return ok ? 1 : 0;
}
static int32_t w_cloud_ai_extract(wasm_exec_env_t env, uint32_t prompt_off, uint32_t data_off, uint32_t schema_off, uint32_t out_buf, uint32_t max_len) {
    const char* prompt = wamr_get_str(env, prompt_off);
    const char* data = wamr_get_str(env, data_off);
    const char* schema = wamr_get_str(env, schema_off);
    if (!prompt || !data || !schema) return 0;
    String outJson;
    bool ok = KryonCloudAI::extract(String(prompt), String(data), String(schema), outJson);
    wamr_write_str(env, out_buf, max_len, outJson.c_str());
    return ok ? 1 : 0;
}
static int32_t w_cloud_ai_status(wasm_exec_env_t env, uint32_t out_used, uint32_t out_limit, uint32_t out_rem) {
    AiHealthStatus st = KryonCloudAI::status();
    int32_t* pUsed = (int32_t*)wamr_get_ptr(env, out_used, sizeof(int32_t));
    int32_t* pLim  = (int32_t*)wamr_get_ptr(env, out_limit, sizeof(int32_t));
    int32_t* pRem  = (int32_t*)wamr_get_ptr(env, out_rem, sizeof(int32_t));
    if (pUsed) *pUsed = st.dailyUsed;
    if (pLim)  *pLim  = st.dailyLimit;
    if (pRem)  *pRem  = st.remaining;
    return (st.connected && st.gatewayOk) ? 1 : 0;
}

static NativeSymbol g_sys_natives[] = {
    // System & Time
    { "millis",            (void*)w_millis,            "()i",     nullptr },
    { "micros",            (void*)w_micros,            "()i",     nullptr },
    { "delay",             (void*)w_delay,             "(i)",     nullptr },
    { "delayMicroseconds", (void*)w_delayMicroseconds, "(i)",     nullptr },
    { "shouldExit",        (void*)w_shouldExit,        "()i",     nullptr },
    { "exit",              (void*)w_exit,              "()",      nullptr },
    { "print",             (void*)w_print,             "(i)",     nullptr },
    { "getOSVersion",      (void*)w_getOSVersion,      "(ii)i",   nullptr },
    { "getAPILevel",       (void*)w_getAPILevel,       "()i",     nullptr },
    { "restart",           (void*)w_restart,           "()",      nullptr },
    { "getTime",           (void*)w_getTime,           "(ii)i",   nullptr },
    { "getDate",           (void*)w_getDate,           "(ii)i",   nullptr },
    { "getYear",           (void*)w_getYear,           "()i",     nullptr },
    { "getMonth",          (void*)w_getMonth,          "()i",     nullptr },
    { "getDay",            (void*)w_getDay,            "()i",     nullptr },
    { "getSeconds",        (void*)w_getSeconds,        "()i",     nullptr },
    // Touch & Keyboard
    { "getTouch",       (void*)w_getTouch,       "(ii)i",    nullptr },
    { "prompt",         (void*)w_prompt,         "(iiiii)i", nullptr },
    { "kbIsAvailable",       (void*)w_kb_isAvailable,       "()i",      nullptr },
    { "kbHasKey",            (void*)w_kb_hasKey,            "()i",      nullptr },
    { "kbGetKey",            (void*)w_kb_getKey,            "()i",      nullptr },
    { "kbClear",             (void*)w_kb_clear,             "()",       nullptr },
    { "kbSetBacklight",      (void*)w_kb_setBacklight,      "(i)",      nullptr },
    { "kbSetBacklightLevel", (void*)w_kb_setBacklightLevel, "(i)",      nullptr },
    { "kbGetBacklightLevel", (void*)w_kb_getBacklightLevel, "()i",      nullptr },
    // Trackball
    { "trackballGetDelta",     (void*)w_tb_getDelta,     "(ii)",   nullptr },
    { "trackballIsPressed",    (void*)w_tb_isPressed,    "()i",    nullptr },
    { "trackballIsClicked",    (void*)w_tb_isClicked,    "()i",    nullptr },
    { "trackballReset",        (void*)w_tb_reset,        "()",     nullptr },
    { "trackballGetRawCounts", (void*)w_tb_getRawCounts, "(iiii)", nullptr },
    // Audio
    { "speakerPlay",      (void*)w_spk_play,      "(i)i",   nullptr },
    { "speakerPlayWav",   (void*)w_spk_playWav,   "(i)i",   nullptr },
    { "speakerPlayMp3",   (void*)w_spk_playMp3,   "(i)i",   nullptr },
    { "speakerPlayTone",  (void*)w_spk_playTone,  "(iii)i", nullptr },
    { "speakerPlayBeep",  (void*)w_spk_playBeep,  "(i)i",   nullptr },
    { "speakerStop",      (void*)w_spk_stop,      "()",     nullptr },
    { "speakerPause",     (void*)w_spk_pause,     "()",     nullptr },
    { "speakerResume",    (void*)w_spk_resume,    "()",     nullptr },
    { "speakerIsPlaying", (void*)w_spk_isPlaying, "()i",    nullptr },
    { "speakerSetVolume", (void*)w_spk_setVolume, "(i)",    nullptr },
    { "speakerGetVolume", (void*)w_spk_getVolume, "()i",    nullptr },
    { "speakerMute",      (void*)w_spk_mute,      "(i)",    nullptr },
    { "speakerIsMuted",   (void*)w_spk_isMuted,   "()i",    nullptr },
    // Microphone
    { "micIsAvailable",    (void*)w_mic_isAvailable,    "()i",    nullptr },
    { "micGetLevel",       (void*)w_mic_getLevel,       "()i",    nullptr },
    { "micRecord",         (void*)w_mic_record,         "(ii)i",  nullptr },
    { "micRecordWithRate", (void*)w_mic_recordWithRate, "(iii)i", nullptr },
    { "micIsRecording",    (void*)w_mic_isRecording,    "()i",    nullptr },
    { "micStop",           (void*)w_mic_stop,           "()",     nullptr },
    { "micGetElapsedMs",   (void*)w_mic_getElapsedMs,   "()i",    nullptr },
    { "micGetLastError",   (void*)w_mic_getLastError,   "(ii)i",  nullptr },
    { "micStartStream",    (void*)w_mic_startStream,    "(i)i",   nullptr },
    { "micStopStream",     (void*)w_mic_stopStream,     "()",     nullptr },
    { "micIsStreaming",    (void*)w_mic_isStreaming,    "()i",    nullptr },
    { "micReadSamples",    (void*)w_mic_readSamples,    "(ii)i",  nullptr },
    // FileSystem
    { "fsReadText",    (void*)w_fs_readText,    "(iii)i", nullptr },
    { "fsWriteText",   (void*)w_fs_writeText,   "(ii)i",  nullptr },
    { "fsAppendText",  (void*)w_fs_appendText,  "(ii)i",  nullptr },
    { "fsExists",      (void*)w_fs_exists,      "(i)i",   nullptr },
    { "fsDelete",      (void*)w_fs_delete,      "(i)i",   nullptr },
    { "fsMkdir",       (void*)w_fs_mkdir,       "(i)i",   nullptr },
    { "fsGetFileSize", (void*)w_fs_getFileSize, "(i)i",   nullptr },
    { "fsReadBinary",    (void*)w_fs_readBinary,    "(iii)i",  nullptr },
    { "fsWriteBinary",   (void*)w_fs_writeBinary,   "(iii)i",  nullptr },
    { "fsCopyFile",      (void*)w_fs_copyFile,      "(ii)i",   nullptr },
    { "fsRenameFile",    (void*)w_fs_renameFile,    "(ii)i",   nullptr },
    { "fsRmdir",         (void*)w_fs_rmdir,         "(ii)i",   nullptr },
    { "fsIsDirectory",   (void*)w_fs_isDirectory,   "(i)i",    nullptr },
    { "fsIsFile",        (void*)w_fs_isFile,        "(i)i",    nullptr },
    { "fsListDir",       (void*)w_fs_listDir,       "(iii)i",  nullptr },
    { "fsGetTotalSpace", (void*)w_fs_getTotalSpace, "(i)i",    nullptr },
    { "fsGetUsedSpace",  (void*)w_fs_getUsedSpace,  "(i)i",    nullptr },
    { "fsGetFreeSpace",  (void*)w_fs_getFreeSpace,  "(i)i",    nullptr },
    { "fsGetFileMD5",    (void*)w_fs_getFileMD5,    "(iii)i",  nullptr },
    { "fsMountSD",       (void*)w_fs_mountSD,       "()i",     nullptr },
    { "fsUnmountSD",     (void*)w_fs_unmountSD,     "()",      nullptr },
    { "fsIsSDMounted",   (void*)w_fs_isSDMounted,   "()i",     nullptr },
    { "fsPick",          (void*)w_fs_pick,          "(iiii)i", nullptr },
    // Notify & IPC
    { "notify",           (void*)w_notify,           "(iiiii)i", nullptr },
    { "notifyDismiss",    (void*)w_notify_dismiss,   "(i)i",     nullptr },
    { "notifyClearAll",   (void*)w_notify_clearAll,  "()",       nullptr },
    { "ipcLaunch",        (void*)w_ipc_launch,       "(ii)i",    nullptr },
    { "ipcGetLaunchArgs", (void*)w_ipc_getLaunchArgs,"(ii)i",    nullptr },
    // Network
    { "netIsConnected", (void*)w_net_isConnected, "()i",     nullptr },
    { "netHasInternet", (void*)w_net_hasInternet, "()i",     nullptr },
    { "netGetRSSI",     (void*)w_net_getRSSI,     "()i",     nullptr },
    { "netGetIP",       (void*)w_net_getIP,       "(ii)i",   nullptr },
    { "netGetSSID",     (void*)w_net_getSSID,     "(ii)i",   nullptr },
    { "netGet",          (void*)w_net_get,          "(iii)i",  nullptr },
    { "netPost",         (void*)w_net_post,         "(iiii)i", nullptr },
    { "netDownloadFile", (void*)w_net_downloadFile, "(ii)i",   nullptr },
    // WebSocket
    { "wsCreate",        (void*)w_ws_create,        "(ii)i",   nullptr },
    { "wsSend",          (void*)w_ws_send,          "(ii)",    nullptr },
    { "wsSendBinary",    (void*)w_ws_sendBinary,    "(iii)",   nullptr },
    { "wsClose",         (void*)w_ws_close,         "(iii)",   nullptr },
    { "wsPoll",          (void*)w_ws_poll,          "(i)",     nullptr },
    { "wsGetReadyState", (void*)w_ws_getReadyState, "(i)i",    nullptr },
    { "wsPopEvent",      (void*)w_ws_popEvent,      "(iii)i",  nullptr },
    { "wsDestroy",       (void*)w_ws_destroy,       "(i)",     nullptr },
    // HTTP Server
    { "httpListen",             (void*)w_http_listen,             "(i)i",  nullptr },
    { "httpStop",               (void*)w_http_stop,               "()i",   nullptr },
    { "httpIsRunning",          (void*)w_http_isRunning,          "()i",   nullptr },
    { "httpGetPort",            (void*)w_http_getPort,            "()i",   nullptr },
    { "httpGetURL",             (void*)w_http_getURL,             "(ii)i", nullptr },
    { "httpGetRequestsHandled", (void*)w_http_getRequestsHandled, "()i",   nullptr },
    { "httpGetUptimeMs",        (void*)w_http_getUptimeMs,        "()i",   nullptr },
    { "httpServeStatic",        (void*)w_http_serveStatic,        "(ii)i", nullptr },
    { "httpPoll",               (void*)w_http_poll,               "()",    nullptr },
    { "httpReset",              (void*)w_http_reset,              "()",    nullptr },
    // KryonCloud AI
    { "cloudAiAsk",     (void*)w_cloud_ai_ask,     "(iifii)i",  nullptr },
    { "cloudAiExtract", (void*)w_cloud_ai_extract, "(iiiii)i",  nullptr },
    { "cloudAiStatus",  (void*)w_cloud_ai_status,  "(iii)i",    nullptr },
};

void WAMRBindings::registerSystemSymbols() {
    wasm_runtime_register_natives("kryon", g_sys_natives, sizeof(g_sys_natives) / sizeof(NativeSymbol));
}
