#include "WAMRBindings.h"
#include "../WAMRRuntime.h"
#include "../../JSBindings.h"
#include "../../BindingBridge.h"
#include "../../../FileSystem/FileSystem.h"
#include "../../../Settings/TouchDriver.h"
#include "../../../Kernel/WiFiManager.h"
#include "../../../Hal/Boards/Board.h"
#include "../../../Hal/Graphics/FramePusher.h"
#include "../../../Kernel/TimeManager.h"
#include "../../../Kernel/Services/IPCManager.h"
#include "../../../Launcher/LauncherUI.h"
#include <ArduinoJson.h>
#include <Preferences.h>
#include <pgmspace.h>
#include <esp_task_wdt.h>

static String s_pendingLaunchTarget = "";
static String s_pendingLaunchArgs = "";
static String s_cachedAppsJson = "";
static bool s_callerIsHomeLauncher = false;

static bool findAppDirById(const String& appId, String& outDir, JsonDocument& outDoc) {
    if (appId.length() == 0 || appId.indexOf("..") >= 0 || appId.indexOf('/') >= 0) return false;
    const char* roots[2] = { "/local/apps/", "/sd/apps/" };
    for (int r = 0; r < 2; r++) {
        if (r == 1 && !FileSystem::isSDMounted()) continue;
        String dir = String(roots[r]) + appId;
        String manifest = dir + "/app.json";
        if (!FileSystem::exists(manifest.c_str())) continue;
        String jsonText = FileSystem::readTextFile(manifest.c_str());
        if (jsonText.length() == 0) continue;
        outDoc.clear();
        if (deserializeJson(outDoc, jsonText) == DeserializationError::Ok) {
            outDir = dir;
            return true;
        }
    }
    return false;
}

static String detectRuntimeFromMain(const String& mainFile) {
    String m = mainFile;
    m.toLowerCase();
    if (m.endsWith(".wasm")) return "wasm";
    if (m.endsWith(".aot")) return "aot";
    return "js";
}

// ============================================================================
// Role Registry & Safe Mode Persistence
// ============================================================================
String WAMRBindings::getDefaultHomeId() {
    Preferences prefs;
    prefs.begin("kryonos", true);
    String id = prefs.getString("default_home", "");
    prefs.end();
    return id;
}

void WAMRBindings::setDefaultHomeId(const String& id) {
    Preferences prefs;
    prefs.begin("kryonos", false);
    prefs.putString("default_home", id);
    prefs.end();
}

bool WAMRBindings::resolveHomeLauncherPath(String& outPath) {
    String id = getDefaultHomeId();
    if (id.length() == 0) return false;

    String dir;
    JsonDocument doc;
    if (!findAppDirById(id, dir, doc)) return false;

    String role = doc["role"] | "";
    String mainFile = doc["main"] | "main.js";
    String lowerMain = mainFile;
    lowerMain.toLowerCase();

    // Strictly WAMR Non-AOT (.wasm) only
    if (role != "home_launcher" || !lowerMain.endsWith(".wasm")) {
        return false;
    }

    String full = dir + "/" + mainFile;
    if (!FileSystem::exists(full.c_str())) return false;
    outPath = full;
    return true;
}

void WAMRBindings::scanHomeLaunchers(std::vector<HomeLauncherInfo>& outList) {
    outList.clear();
    const char* roots[2] = { "/local/apps", "/sd/apps" };
    for (int r = 0; r < 2; r++) {
        if (r == 1 && !FileSystem::isSDMounted()) continue;
        FileEntry entries[48];
        int cnt = FileSystem::listDirectory(roots[r], entries, 48);
        for (int i = 0; i < cnt; i++) {
            if (!entries[i].isDir) continue;
            String manifest = entries[i].path + "/app.json";
            if (!FileSystem::exists(manifest.c_str())) continue;
            String txt = FileSystem::readTextFile(manifest.c_str());
            if (txt.length() == 0) continue;
            JsonDocument doc;
            if (deserializeJson(doc, txt) != DeserializationError::Ok) continue;
            String role = doc["role"] | "";
            String mainFile = doc["main"] | "";
            String lowerMain = mainFile;
            lowerMain.toLowerCase();
            if (role != "home_launcher" || !lowerMain.endsWith(".wasm")) continue;

            String entryFull = entries[i].path + "/" + mainFile;
            if (!FileSystem::exists(entryFull.c_str())) continue;

            HomeLauncherInfo info;
            info.id = String(doc["packageName"] | entries[i].name.c_str());
            info.name = String(doc["name"] | entries[i].name.c_str());
            info.description = String(doc["description"] | "Custom WAMR Home Launcher");
            info.entryPath = entryFull;

            bool dup = false;
            for (const auto& existing : outList) {
                if (existing.id == info.id) { dup = true; break; }
            }
            if (!dup) outList.push_back(info);
        }
    }
}

void WAMRBindings::refreshCallerHomeRole() {
    s_callerIsHomeLauncher = false;
    String fp = s_activeFilePath;
    fp.toLowerCase();
    if (!fp.endsWith(".wasm")) return;
    if (s_sandboxRoot.length() == 0) return;

    String manifest = s_sandboxRoot + "app.json";
    if (!FileSystem::exists(manifest.c_str())) return;
    String txt = FileSystem::readTextFile(manifest.c_str());
    if (txt.length() == 0) return;
    JsonDocument doc;
    if (deserializeJson(doc, txt) != DeserializationError::Ok) return;
    String role = doc["role"] | "";
    s_callerIsHomeLauncher = (role == "home_launcher");
}

bool WAMRBindings::isCallerHomeLauncher() {
    return s_callerIsHomeLauncher;
}

void WAMRBindings::setPendingLaunch(const String& target, const String& argsJson) {
    s_pendingLaunchTarget = target;
    s_pendingLaunchArgs = argsJson;
}

bool WAMRBindings::consumePendingLaunch(String& outTarget, String& outArgsJson) {
    if (s_pendingLaunchTarget.length() == 0) return false;
    outTarget = s_pendingLaunchTarget;
    outArgsJson = s_pendingLaunchArgs;
    s_pendingLaunchTarget = "";
    s_pendingLaunchArgs = "";
    return true;
}

static bool showNativeConfirmDialog(TFT_eSPI* tft, const char* title, const String& line1, const String& line2, const char* okLbl, uint16_t okColor) {
    if (!tft) return false;
    FramePusher::wait();
    uint8_t prevDatum = tft->getTextDatum();
    int sw = tft->width();
    int sh = tft->height();
    int boxW = 240;
    int boxH = 148;
    int boxX = (sw - boxW) / 2;
    int boxY = (sh - boxH) / 2;

    tft->fillRoundRect(boxX, boxY, boxW, boxH, 8, 0x10A2);
    tft->drawRoundRect(boxX, boxY, boxW, boxH, 8, 0x07FF);

    tft->setTextDatum(MC_DATUM);
    tft->setTextColor(0xFFE0, 0x10A2);
    tft->drawString(title, sw / 2, boxY + 20, 2);

    tft->setTextColor(TFT_WHITE, 0x10A2);
    String l1 = line1;
    if (l1.length() > 30) l1 = l1.substring(0, 27) + "...";
    tft->drawString(l1.c_str(), sw / 2, boxY + 50, 2);

    tft->setTextColor(0x94B2, 0x10A2);
    String l2 = line2;
    if (l2.length() > 34) l2 = l2.substring(0, 31) + "...";
    tft->drawString(l2.c_str(), sw / 2, boxY + 72, 1);

    int btnY = boxY + boxH - 44;
    int btnW = 100;
    int btnH = 32;
    int cancelX = boxX + 12;
    int okX = boxX + boxW - btnW - 12;

    tft->fillRoundRect(cancelX, btnY, btnW, btnH, 5, 0x39E7);
    tft->setTextColor(TFT_WHITE, 0x39E7);
    tft->drawString("Cancel", cancelX + btnW / 2, btnY + btnH / 2, 2);

    tft->fillRoundRect(okX, btnY, btnW, btnH, 5, okColor);
    tft->setTextColor(TFT_WHITE, okColor);
    tft->drawString(okLbl, okX + btnW / 2, btnY + btnH / 2, 2);

    uint16_t tx = 0, ty = 0;
    while (TouchDriver::getTouch(&tx, &ty)) { delay(10); esp_task_wdt_reset(); }
    bool wasTouched = false;
    bool result = false;
    while (true) {
        esp_task_wdt_reset();
        bool touched = TouchDriver::getTouch(&tx, &ty);
        if (!touched && wasTouched) {
            if (ty >= btnY && ty <= btnY + btnH) {
                if (tx >= cancelX && tx <= cancelX + btnW) { result = false; break; }
                if (tx >= okX && tx <= okX + btnW) { result = true; break; }
            }
        }
        wasTouched = touched;
        const BoardKey key = getKeyInput();
        if (key == BOARD_KEY_ENTER) { result = true; break; }
        if (key == BOARD_KEY_ESC || key == BOARD_KEY_BACK || isBackButtonPressed()) break;
        delay(20);
    }
    TouchDriver::waitForRelease();
    tft->setTextDatum(prevDatum);
    return result;
}

bool WAMRBindings::promptSetHomeLauncher(const String& appId, const String& appName) {
    TFT_eSPI* tft = s_tft ? s_tft : JSBindings::getTFT();
    String line1 = "Set " + appName;
    if (showNativeConfirmDialog(tft, "Default Home App", line1, "as your default Home Launcher?", "Allow", 0x03E0)) {
        setDefaultHomeId(appId);
        return true;
    }
    return false;
}

// ============================================================================
// Guest WAMR Host Functions: sys.apps.*, sys.widgets.*, sys.role.*
// ============================================================================
static String buildAppsJson() {
    JsonDocument doc;
    JsonArray arr = doc.to<JsonArray>();

    auto addSysApp = [&](const char* id, const char* name) {
        JsonObject obj = arr.add<JsonObject>();
        obj["id"] = id;
        obj["name"] = name;
        obj["icon_path"] = "";
        obj["category"] = "System";
        obj["version"] = "4.0.0";
        obj["runtime"] = "native";
        obj["pinned"] = true;
    };
    addSysApp("sys.appstore",   "App Store");
    addSysApp("sys.installer",  "App Installer");
    addSysApp("sys.kryoncloud", "KryonCloud");
    addSysApp("sys.helpcenter", "Help Center");
    addSysApp("sys.webserver",  "Web Manager");
    addSysApp("sys.settings",   "Settings");

    const char* roots[2] = { "/local/apps", "/sd/apps" };
    for (int r = 0; r < 2; r++) {
        if (r == 1 && !FileSystem::isSDMounted()) continue;
        FileEntry entries[48];
        int cnt = FileSystem::listDirectory(roots[r], entries, 48);
        for (int i = 0; i < cnt; i++) {
            if (!entries[i].isDir) continue;
            String manifest = entries[i].path + "/app.json";
            if (!FileSystem::exists(manifest.c_str())) continue;
            String txt = FileSystem::readTextFile(manifest.c_str());
            if (txt.length() == 0) continue;
            JsonDocument appDoc;
            if (deserializeJson(appDoc, txt) != DeserializationError::Ok) continue;
            if (appDoc["hidden_from_drawer"] | false) continue;

            JsonObject obj = arr.add<JsonObject>();
            obj["id"] = String(appDoc["packageName"] | entries[i].name.c_str());
            obj["name"] = String(appDoc["name"] | entries[i].name.c_str());
            String iconRel = appDoc["icon"] | "icon.png";
            obj["icon_path"] = entries[i].path + "/" + iconRel;
            obj["category"] = String(appDoc["category"] | "App");
            obj["version"] = String(appDoc["version"] | "1.0.0");
            obj["runtime"] = detectRuntimeFromMain(String(appDoc["main"] | "main.js"));
            obj["pinned"] = (bool)(appDoc["pinned"] | false);
        }
    }

    String out;
    serializeJson(doc, out);
    return out;
}

void WAMRBindings::precacheAppsList() {
    s_cachedAppsJson = buildAppsJson();
}

void WAMRBindings::invalidateAppsCache() {
    s_cachedAppsJson = "";
}

static int32_t w_sys_appsList(wasm_exec_env_t env, uint32_t out_buf, uint32_t max_len) {
    if (!WAMRBindings::isCallerHomeLauncher()) return -1;
    if (s_cachedAppsJson.length() == 0) {
        s_cachedAppsJson = buildAppsJson();
    }
    return wamr_write_str(env, out_buf, max_len, s_cachedAppsJson.c_str());
}

static int32_t w_sys_appsLaunch(wasm_exec_env_t env, uint32_t id_off, uint32_t args_off) {
    if (!WAMRBindings::isCallerHomeLauncher()) return 0;
    const char* appId = wamr_get_str(env, id_off);
    const char* args = wamr_get_str(env, args_off);
    if (!appId || strlen(appId) == 0) return 0;

    String idStr = String(appId);
    String argsStr = args ? String(args) : "{}";

    if (idStr == "settings" || idStr == "sys.settings" ||
        idStr == "installer" || idStr == "sys.installer" ||
        idStr == "appstore" || idStr == "sys.appstore" ||
        idStr == "kryoncloud" || idStr == "sys.kryoncloud" ||
        idStr == "helpcenter" || idStr == "sys.helpcenter" ||
        idStr == "webserver" || idStr == "sys.webserver") {
        WAMRBindings::setPendingLaunch(idStr, argsStr);
        WAMRRuntime::requestExit();
        return 1;
    }

    String dir;
    JsonDocument doc;
    if (!findAppDirById(idStr, dir, doc)) return 0;
    String mainFile = doc["main"] | "main.js";
    String fullPath = dir + "/" + mainFile;
    if (!FileSystem::exists(fullPath.c_str())) return 0;

    WAMRBindings::setPendingLaunch(fullPath, argsStr);
    WAMRRuntime::requestExit();
    return 1;
}

static int32_t w_sys_appsUninstall(wasm_exec_env_t env, uint32_t id_off) {
    if (!WAMRBindings::isCallerHomeLauncher()) return 0;
    const char* appId = wamr_get_str(env, id_off);
    if (!appId || strlen(appId) == 0) return 0;

    String idStr = String(appId);
    String dir;
    JsonDocument doc;
    if (!findAppDirById(idStr, dir, doc)) return 0;
    String appName = String(doc["name"] | idStr.c_str());

    if (!showNativeConfirmDialog(WAMRBindings::getTFT(), "Uninstall App", appName, "Remove this app and its data?", "Uninstall", 0xF800)) {
        return 0;
    }

    if (FileSystem::rmdir(dir.c_str(), true)) {
        WAMRBindings::invalidateAppsCache();
        if (WAMRBindings::getDefaultHomeId() == idStr) {
            WAMRBindings::setDefaultHomeId("");
        }
        return 1;
    }
    return 0;
}

static int32_t w_sys_appsInfo(wasm_exec_env_t env, uint32_t id_off, uint32_t out_buf, uint32_t max_len) {
    if (!WAMRBindings::isCallerHomeLauncher()) return -1;
    const char* appId = wamr_get_str(env, id_off);
    if (!appId) return -1;

    String dir;
    JsonDocument manifestDoc;
    if (!findAppDirById(String(appId), dir, manifestDoc)) return -1;

    size_t totalBytes = 0;
    FileEntry entries[32];
    int cnt = FileSystem::listDirectory(dir.c_str(), entries, 32);
    for (int i = 0; i < cnt; i++) {
        if (!entries[i].isDir) totalBytes += FileSystem::getFileSize(entries[i].path.c_str());
    }

    JsonDocument outDoc;
    outDoc["id"] = String(appId);
    outDoc["path"] = dir;
    outDoc["size_bytes"] = (uint32_t)totalBytes;
    outDoc["metadata"] = manifestDoc.as<JsonObject>();

    String out;
    serializeJson(outDoc, out);
    return wamr_write_str(env, out_buf, max_len, out.c_str());
}

static int32_t w_sys_appsGetIcon(wasm_exec_env_t env, uint32_t id_off, uint32_t out_off, uint32_t max_pixels, int32_t target_size) {
    if (!WAMRBindings::isCallerHomeLauncher()) return -1;
    const char* appId = wamr_get_str(env, id_off);
    if (!appId || max_pixels == 0) return -1;
    uint16_t* outBuf = (uint16_t*)wamr_get_ptr(env, out_off, max_pixels * sizeof(uint16_t));
    if (!outBuf) return -1;

    const uint16_t* sysIcon = LauncherUI::getSystemAppIcon(appId);
    if (sysIcon) {
        const int32_t srcSize = 64;
        int32_t outSize = (target_size > 0) ? target_size : srcSize;
        if (outSize <= 0 || (uint32_t)(outSize * outSize) > max_pixels) return -1;
        for (int32_t y = 0; y < outSize; y++) {
            uint16_t sy = (uint16_t)((y * srcSize) / outSize);
            for (int32_t x = 0; x < outSize; x++) {
                uint16_t sx = (uint16_t)((x * srcSize) / outSize);
                outBuf[y * outSize + x] = pgm_read_word(&sysIcon[sy * srcSize + sx]);
            }
        }
        return outSize;
    }

    String dir;
    JsonDocument manifestDoc;
    if (!findAppDirById(String(appId), dir, manifestDoc)) return 0;

    String iconRel = manifestDoc["icon"] | "";
    String iconPath = "";
    const char* fallbacks[5] = { iconRel.c_str(), "icon.raw", "icon.bin", "assets/icon.raw", "assets/icon.bin" };
    for (int i = 0; i < 5; i++) {
        if (!fallbacks[i] || fallbacks[i][0] == '\0') continue;
        String cand = dir + "/" + fallbacks[i];
        if (FileSystem::exists(cand.c_str())) {
            String lower = cand; lower.toLowerCase();
            if (lower.endsWith(".raw") || lower.endsWith(".bin")) { iconPath = cand; break; }
        }
    }
    if (iconPath.length() == 0) return 0;

    File f = FileSystem::openFile(iconPath.c_str(), "r");
    if (!f) return 0;
    size_t fsz = f.size();
    uint16_t srcW = 0, srcH = 0;
    size_t dataOffset = 0;

    if (fsz >= 8) {
        uint8_t hdr[8];
        if (f.read(hdr, 8) == 8 && hdr[0] == 'K' && hdr[1] == '5' && hdr[2] == '6' && hdr[3] == '5') {
            srcW = (uint16_t)(hdr[4] | (hdr[5] << 8));
            srcH = (uint16_t)(hdr[6] | (hdr[7] << 8));
            dataOffset = 8;
        }
    }
    if (srcW == 0 || srcH == 0) {
        if (fsz == 64 * 64 * 2)      { srcW = srcH = 64; dataOffset = 0; }
        else if (fsz == 48 * 48 * 2) { srcW = srcH = 48; dataOffset = 0; }
        else if (fsz == 32 * 32 * 2) { srcW = srcH = 32; dataOffset = 0; }
        else { f.close(); return 0; }
    }

    int32_t outSize = (target_size > 0) ? target_size : (int32_t)srcW;
    if (outSize <= 0 || (uint32_t)(outSize * outSize) > max_pixels) { f.close(); return -1; }

    f.seek(dataOffset);
    size_t srcBytes = (size_t)srcW * srcH * sizeof(uint16_t);
    if (outSize == (int32_t)srcW && srcW == srcH) {
        size_t rd = f.read((uint8_t*)outBuf, srcBytes);
        f.close();
        return (rd == srcBytes) ? outSize : 0;
    }

    uint16_t* tmp = (uint16_t*)malloc(srcBytes);
    if (!tmp) { f.close(); return -1; }
    size_t rd = f.read((uint8_t*)tmp, srcBytes);
    f.close();
    if (rd != srcBytes) { free(tmp); return 0; }

    for (int32_t y = 0; y < outSize; y++) {
        uint16_t sy = (uint16_t)((y * srcH) / outSize);
        for (int32_t x = 0; x < outSize; x++) {
            uint16_t sx = (uint16_t)((x * srcW) / outSize);
            outBuf[y * outSize + x] = tmp[sy * srcW + sx];
        }
    }
    free(tmp);
    return outSize;
}

static int32_t w_sys_widgetsList(wasm_exec_env_t env, uint32_t out_buf, uint32_t max_len) {
    if (!WAMRBindings::isCallerHomeLauncher()) return -1;

    JsonDocument doc;
    JsonArray arr = doc.to<JsonArray>();

    auto addSysWidget = [&](const char* id, const char* name, int w, int h) {
        JsonObject o = arr.add<JsonObject>();
        o["id"] = id; o["name"] = name; o["min_w"] = w; o["min_h"] = h;
    };
    addSysWidget("sys.clock", "Clock", 120, 44);
    addSysWidget("sys.ram", "Memory", 120, 44);
    addSysWidget("sys.wifi", "WiFi", 100, 44);
    addSysWidget("sys.battery", "Battery", 100, 44);

    const char* roots[2] = { "/local/apps", "/sd/apps" };
    for (int r = 0; r < 2; r++) {
        if (r == 1 && !FileSystem::isSDMounted()) continue;
        FileEntry entries[48];
        int cnt = FileSystem::listDirectory(roots[r], entries, 48);
        for (int i = 0; i < cnt; i++) {
            if (!entries[i].isDir) continue;
            String manifest = entries[i].path + "/app.json";
            if (!FileSystem::exists(manifest.c_str())) continue;
            String txt = FileSystem::readTextFile(manifest.c_str());
            JsonDocument appDoc;
            if (deserializeJson(appDoc, txt) != DeserializationError::Ok) continue;
            if (!appDoc["widget"].is<JsonObject>()) continue;

            JsonObject w = appDoc["widget"].as<JsonObject>();
            JsonObject o = arr.add<JsonObject>();
            o["id"] = String(appDoc["packageName"] | entries[i].name.c_str());
            o["name"] = String(w["name"] | (appDoc["name"] | entries[i].name.c_str()));
            o["min_w"] = (int)(w["min_w"] | 120);
            o["min_h"] = (int)(w["min_h"] | 48);
        }
    }

    String out;
    serializeJson(doc, out);
    return wamr_write_str(env, out_buf, max_len, out.c_str());
}

static int32_t w_sys_widgetsGetData(wasm_exec_env_t env, uint32_t id_off, uint32_t out_buf, uint32_t max_len) {
    if (!WAMRBindings::isCallerHomeLauncher()) return -1;
    const char* wid = wamr_get_str(env, id_off);
    if (!wid) return -1;

    JsonDocument doc;
    String id(wid);
    if (id == "sys.clock") {
        doc["text"] = TimeManager::getFormattedTime();
        doc["subtext"] = TimeManager::getFormattedDate();
        doc["icon"] = "clock";
    } else if (id == "sys.ram") {
        uint32_t freeIntKB = heap_caps_get_free_size(MALLOC_CAP_INTERNAL) / 1024;
        uint32_t freePsKB = ESP.getFreePsram() / 1024;
        doc["text"] = String(freeIntKB) + "K IRAM";
        doc["subtext"] = String(freePsKB) + "K PSRAM";
        doc["progress"] = (int)((freeIntKB * 100) / 320);
        doc["icon"] = "ram";
    } else if (id == "sys.wifi") {
        bool up = (WiFi.status() == WL_CONNECTED);
        doc["text"] = up ? WiFi.SSID() : "Offline";
        doc["subtext"] = up ? WiFi.localIP().toString() : "Tap for Settings";
        doc["icon"] = "wifi";
    } else if (id == "sys.battery") {
        int pct = getBatteryPercent();
        doc["text"] = String(pct) + "%";
        doc["subtext"] = isChargerConnected() ? "Charging" : "Battery";
        doc["progress"] = pct;
        doc["icon"] = "battery";
    } else {
        String dir;
        JsonDocument appDoc;
        if (!findAppDirById(id, dir, appDoc)) return -1;
        doc["text"] = String(appDoc["name"] | id.c_str());
        doc["subtext"] = String(appDoc["widget"]["subtext"] | "Tap to open");
        doc["icon"] = "app";
    }

    String out;
    serializeJson(doc, out);
    return wamr_write_str(env, out_buf, max_len, out.c_str());
}

static int32_t w_sys_widgetsOnClick(wasm_exec_env_t env, uint32_t id_off) {
    if (!WAMRBindings::isCallerHomeLauncher()) return 0;
    const char* wid = wamr_get_str(env, id_off);
    if (!wid) return 0;

    String id(wid);
    if (id.startsWith("sys.")) {
        WAMRBindings::setPendingLaunch("settings", "{}");
        WAMRRuntime::requestExit();
        return 1;
    }

    String dir;
    JsonDocument doc;
    if (!findAppDirById(id, dir, doc)) return 0;
    String fullPath = dir + "/" + String(doc["main"] | "main.js");
    if (!FileSystem::exists(fullPath.c_str())) return 0;
    WAMRBindings::setPendingLaunch(fullPath, "{}");
    WAMRRuntime::requestExit();
    return 1;
}

static int32_t w_sys_roleRequest(wasm_exec_env_t env, uint32_t role_off) {
    const char* role = wamr_get_str(env, role_off);
    if (!role || strcmp(role, "home_launcher") != 0) return 0;
    if (!WAMRBindings::isCallerHomeLauncher()) return 0;

    String pkg = JSBindings::getAppPackageName();
    String appName = pkg;
    String dir;
    JsonDocument doc;
    if (findAppDirById(pkg, dir, doc)) {
        appName = String(doc["name"] | pkg.c_str());
    }
    return WAMRBindings::promptSetHomeLauncher(pkg, appName) ? 1 : 0;
}

static NativeSymbol g_home_natives[] = {
    { "sysAppsList",       (void*)w_sys_appsList,       "(ii)i",  nullptr },
    { "sysAppsLaunch",     (void*)w_sys_appsLaunch,     "(ii)i",  nullptr },
    { "sysAppsUninstall",  (void*)w_sys_appsUninstall,  "(i)i",   nullptr },
    { "sysAppsInfo",       (void*)w_sys_appsInfo,       "(iii)i",  nullptr },
    { "sysAppsGetIcon",    (void*)w_sys_appsGetIcon,    "(iiii)i", nullptr },
    { "sysWidgetsList",    (void*)w_sys_widgetsList,    "(ii)i",  nullptr },
    { "sysWidgetsGetData", (void*)w_sys_widgetsGetData, "(iii)i", nullptr },
    { "sysWidgetsOnClick", (void*)w_sys_widgetsOnClick, "(i)i",   nullptr },
    { "sysRoleRequest",    (void*)w_sys_roleRequest,    "(i)i",   nullptr },
};

void WAMRBindings::registerHomeSymbols() {
    wasm_runtime_register_natives("kryon", g_home_natives, sizeof(g_home_natives) / sizeof(NativeSymbol));
}
