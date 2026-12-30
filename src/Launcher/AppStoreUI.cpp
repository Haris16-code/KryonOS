#include "AppStoreUI.h"
#include "InstallerUI.h"
#include "LauncherUI.h"
#include "../FileSystem/FileSystem.h"
#include "../Hal/Crypto/CryptoEngine.h"
#include "../Hal/Bluetooth/BluetoothEngine.h"
#include "../Hal/Boards/Board.h"
#include "../Kernel/Core/HarixKernel.h"
#include "../Kernel/Services/Network/TLSHelper.h"
#include "../Kernel/WiFiManager.h"
#include "../Kernel/Screens.h"
#include "../Keyboard/MyKeyboard.h"
#include "../Settings/TouchDriver.h"
#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <HTTPClient.h>
#include <ArduinoJson.h>
#include <LittleFS.h>
#include <SD.h>
#include <esp_task_wdt.h>
#include <esp_heap_caps.h>

extern void kryon_notifyLauncherActivity();

// Route ArduinoJson v7 allocations to 8MB Octal PSRAM so Internal DRAM stays free for mbedTLS
struct SpiRamAllocator : ArduinoJson::Allocator {
    void* allocate(size_t size) override {
        void* p = heap_caps_malloc(size, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        return p ? p : malloc(size);
    }
    void deallocate(void* ptr) override { free(ptr); }
    void* reallocate(void* ptr, size_t new_size) override {
        void* p = heap_caps_realloc(ptr, new_size, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        return p ? p : realloc(ptr, new_size);
    }
};
static SpiRamAllocator s_psramAlloc;

TFT_eSPI *AppStoreUI::tftInstance = nullptr;
int AppStoreUI::lastDrawnState = -1;

int  AppStoreUI::storeState = 0;
bool AppStoreUI::isUpdateMode = false;

AppStoreItem* AppStoreUI::catalogApps = nullptr;
int  AppStoreUI::catalogCount = 0;
bool AppStoreUI::catalogLoaded = false;
bool AppStoreUI::needsRescan = false;

String AppStoreUI::allCategories[APPSTORE_MAX_CATEGORIES];
int AppStoreUI::allCategoryCount = 0;
String AppStoreUI::categoryUrls[APPSTORE_MAX_CATEGORIES * 2];
int AppStoreUI::categoryUrlCount = 0;

int AppStoreUI::filteredIndices[APPSTORE_MAX_APPS];
int AppStoreUI::filteredCount = 0;

AppStoreFileEntry* AppStoreUI::selectedFiles = nullptr;
int AppStoreUI::selectedFileCount = 0;

int AppStoreUI::activeTab = 0;
int AppStoreUI::runtimeFilter = 0; // 0: All, 1: WAMR, 2: JS
int AppStoreUI::categoryFilter = 0;
int AppStoreUI::catPillOffset = 0;
String AppStoreUI::searchQuery = "";
int AppStoreUI::selectedIndex = 0;
int AppStoreUI::scrollOffset = 0;
int AppStoreUI::selectedAppIdx = -1;
int AppStoreUI::detailScroll = 0;

String AppStoreUI::dialogMessage = "";
String AppStoreUI::storagePromptLine1 = "";
String AppStoreUI::storagePromptLine2 = "";
String AppStoreUI::storagePromptQuestion = "";
int AppStoreUI::pendingStorageAction = 0;
int AppStoreUI::pendingStorageAppIdx = -1;

static const char* INDEX_URL = "https://raw.githubusercontent.com/Haris16-code/KryonOS-AppStore/refs/heads/main/index.json";

static void copyStr(char* dst, size_t dstSize, const char* src) {
    if (!dst || dstSize == 0) return;
    if (!src) { dst[0] = '\0'; return; }
    strncpy(dst, src, dstSize - 1);
    dst[dstSize - 1] = '\0';
}

void AppStoreUI::init(TFT_eSPI *tft) {
    tftInstance = tft;
}

TFT_eSPI* AppStoreUI::drawTarget() {
    return tftInstance;
}

void AppStoreUI::flushSprite() {
}

void AppStoreUI::ensureCatalogAllocated() {
    if (!catalogApps) {
        void* mem = heap_caps_calloc(APPSTORE_MAX_APPS, sizeof(AppStoreItem), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        if (!mem) mem = calloc(APPSTORE_MAX_APPS, sizeof(AppStoreItem));
        catalogApps = (AppStoreItem*)mem;
    }
    if (!selectedFiles) {
        void* mem = heap_caps_calloc(APPSTORE_MAX_FILES, sizeof(AppStoreFileEntry), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        if (!mem) mem = calloc(APPSTORE_MAX_FILES, sizeof(AppStoreFileEntry));
        selectedFiles = (AppStoreFileEntry*)mem;
    }
}

void AppStoreUI::freeCatalog() {
    if (catalogApps) {
        free(catalogApps);
        catalogApps = nullptr;
    }
    catalogCount = 0;
    catalogLoaded = false;
    filteredCount = 0;
    allCategoryCount = 0;
    categoryUrlCount = 0;
    selectedFileCount = 0;
    lastDrawnState = -1;
}

String AppStoreUI::getMetaUrl(const AppStoreItem& item) {
    String rel = String(item.metaRel);
    if (rel.startsWith("http")) return rel;
    return String(item.baseUrl) + rel;
}

String AppStoreUI::getAppUrl(const AppStoreItem& item) {
    String rel = String(item.appRel);
    if (rel.startsWith("http")) return rel;
    return String(item.baseUrl) + rel;
}

String AppStoreUI::getCategoryUrl(const AppStoreItem& item) {
    if (item.catUrlIdx < categoryUrlCount) return categoryUrls[item.catUrlIdx];
    return "";
}

String AppStoreUI::formatSizeKB(uint64_t bytes) {
    if (bytes == 0) return "0 KB";
    uint64_t tenths = (bytes * 10 + 512) / 1024;
    if (tenths >= 100) {
        return String((bytes + 512) / 1024) + " KB";
    }
    return String(tenths / 10) + "." + String(tenths % 10) + " KB";
}

int AppStoreUI::compareVersions(const String& v1, const String& v2) {
    int p1 = 0, p2 = 0;
    while (p1 < (int)v1.length() || p2 < (int)v2.length()) {
        int n1 = 0, n2 = 0;
        while (p1 < (int)v1.length() && v1[p1] != '.') n1 = n1 * 10 + (v1[p1++] - '0');
        while (p2 < (int)v2.length() && v2[p2] != '.') n2 = n2 * 10 + (v2[p2++] - '0');
        if (n1 > n2) return 1;
        if (n1 < n2) return -1;
        p1++; p2++;
    }
    return 0;
}

bool AppStoreUI::ensureParentDirs(const String& fullPath) {
    fs::FS* targetFS = &LittleFS;
    String relPath = fullPath;
    if (fullPath.startsWith("/sd/")) {
        targetFS = &SD_CARD;
        relPath = fullPath.substring(3);
    } else if (fullPath.startsWith("/local/")) {
        targetFS = &LittleFS;
        relPath = fullPath.substring(6);
    }

    int pos = 1;
    while (true) {
        int slash = relPath.indexOf('/', pos);
        if (slash < 0) break;
        String sub = relPath.substring(0, slash);
        if (sub.length() > 0 && !targetFS->exists(sub.c_str())) {
            if (!targetFS->mkdir(sub.c_str())) return false;
        }
        pos = slash + 1;
    }
    return true;
}

void AppStoreUI::cleanupDir(const String& dirPath) {
    String clean = dirPath;
    if (clean.endsWith("/") && clean.length() > 1) {
        clean = clean.substring(0, clean.length() - 1);
    }
    if (FileSystem::exists(clean.c_str())) {
        FileSystem::rmdir(clean.c_str(), true);
    }
}

// ============================================================
// Core Draw Router
// ============================================================
void AppStoreUI::draw() {
    if (!tftInstance) return;
    ensureCatalogAllocated();
    if (catalogLoaded && needsRescan) {
        tftInstance->fillScreen(TFT_BLACK);
        tftInstance->setTextColor(TFT_WHITE, TFT_BLACK);
        tftInstance->setTextDatum(MC_DATUM);
        tftInstance->drawString("Checking installed apps...", tftInstance->width() / 2, tftInstance->height() / 2, 2);
        scanInstalledApps();
        rebuildFilterList();
    }

    if (storeState == 0) {
        if (!catalogLoaded) {
            if (!syncStoreCatalog()) {
                storeState = 2;
                drawDialog();
                return;
            }
        }
        drawBrowse();
    } else if (storeState == 1) {
        drawDetail();
    } else if (storeState == 2) {
        drawDialog();
    } else if (storeState == 3) {
        drawStoragePrompt();
    }
}

// ============================================================
// Vector Icons (No Unicode Emojis)
// ============================================================
void AppStoreUI::drawSearchIcon(int x, int y, uint16_t col) {
    TFT_eSPI* gfx = drawTarget();
    gfx->drawCircle(x + 6, y + 6, 4, col);
    gfx->drawLine(x + 9, y + 9, x + 13, y + 13, col);
    gfx->drawLine(x + 10, y + 9, x + 14, y + 13, col);
}

void AppStoreUI::drawRefreshIcon(int x, int y, uint16_t col) {
    TFT_eSPI* gfx = drawTarget();
    gfx->drawCircle(x + 7, y + 7, 5, col);
    gfx->fillRect(x + 7, y + 1, 6, 5, TFT_BLACK);
    gfx->fillTriangle(x + 11, y + 3, x + 14, y + 6, x + 8, y + 7, col);
}

void AppStoreUI::drawCheckIcon(int x, int y, uint16_t col) {
    TFT_eSPI* gfx = drawTarget();
    gfx->drawLine(x + 1, y + 5, x + 4, y + 8, col);
    gfx->drawLine(x + 4, y + 8, x + 9, y + 2, col);
}

// ============================================================
// Networking (Reused TLS session + PSRAM-friendly heap)
// ============================================================
static bool downloadWithClient(HTTPClient& http, WiFiClientSecure& secureClient, bool tlsConfigured,
                               const String& url, const String& destPath,
                               bool modalMode, uint32_t* outCancelFlag,
                               uint32_t baseBytes, uint32_t totalBytes,
                               const String& appName, int fileIdx, int totalFiles,
                               const String& curPath, const bool* verifiedFlags,
                               TFT_eSPI* tftInstance, String& dialogMessage,
                               void (*modalCb)(const String&, int, int, const String&, uint32_t, uint32_t, const bool*, int),
                               bool (*ensureDirsCb)(const String&)) {
    int lastHttpCode = -1;
    for (int attempt = 1; attempt <= 2; attempt++) {
        if (!tlsConfigured && url.startsWith("https://")) {
            TLSHelper::configureTLS(secureClient, url);
            tlsConfigured = true;
        }
        TLSHelper::configureHTTP(http, 30000);
        http.setReuse(true);

        if (!http.begin(secureClient, url)) {
            if (attempt == 2) { dialogMessage = "SSL Connect Failed"; return false; }
            secureClient.stop();
            vTaskDelay(pdMS_TO_TICKS(250));
            continue;
        }

        lastHttpCode = http.GET();
        if (lastHttpCode == HTTP_CODE_OK) {
            int totalLen = http.getSize();
            int downloaded = 0;
            WiFiClient *stream = http.getStreamPtr();

            if (!ensureDirsCb(destPath)) {
                dialogMessage = "Error: FS Mkdir Failed";
                http.end();
                return false;
            }

            fs::FS* targetFS = &LittleFS;
            String relPath = destPath;
            if (destPath.startsWith("/sd/")) {
                targetFS = &SD_CARD;
                relPath = destPath.substring(3);
            } else if (destPath.startsWith("/local/")) {
                targetFS = &LittleFS;
                relPath = destPath.substring(6);
            }

            File file = targetFS->open(relPath, FILE_WRITE);
            if (!file) {
                dialogMessage = "Error: FS Write " + relPath;
                http.end();
                return false;
            }

            uint8_t buff[512];
            uint32_t lastUiMs = millis();
            int sw = tftInstance->width();
            int sh = tftInstance->height();

            while ((http.connected() || stream->available() > 0) && (totalLen == -1 || downloaded < totalLen)) {
                if (modalMode && outCancelFlag) {
                    uint16_t tx = 0, ty = 0;
                    if (TouchDriver::getTouch(&tx, &ty)) {
                        int mW = min(280, sw - 24);
                        int mH = min(204, sh - 20);
                        int mY = (sh - mH) / 2;
                        int cY = mY + mH - 28;
                        if (tx >= sw / 2 - 48 && tx <= sw / 2 + 48 && ty >= cY - 4 && ty <= cY + 24) {
                            *outCancelFlag = 1;
                            file.close();
                            http.end();
                            dialogMessage = "Download Cancelled.";
                            return false;
                        }
                    }
                }

                size_t size = stream->available();
                if (size) {
                    int readLen = stream->readBytes(buff, (size > sizeof(buff)) ? sizeof(buff) : size);
                    if (readLen > 0) {
                        file.write(buff, readLen);
                        downloaded += readLen;
                        if (modalMode && modalCb) {
                            uint32_t now = millis();
                            if (now - lastUiMs >= 90 || (totalLen > 0 && downloaded >= totalLen)) {
                                lastUiMs = now;
                                modalCb(appName, fileIdx, totalFiles, curPath,
                                        baseBytes + (uint32_t)downloaded, totalBytes, verifiedFlags, 3);
                            }
                        }
                    }
                } else {
                    vTaskDelay(pdMS_TO_TICKS(1));
                }
                esp_task_wdt_reset();
                kryon_notifyLauncherActivity();
            }

            file.close();
            http.end();
            kryon_notifyLauncherActivity();
            if (downloaded < totalLen) {
                dialogMessage = "Connection lost.\nPlease try again.";
                return false;
            }
            return true;
        } else {
            char tlsErrBuf[128] = {0};
            int tlsErr = secureClient.lastError(tlsErrBuf, sizeof(tlsErrBuf));
            size_t freeInt = heap_caps_get_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
            size_t maxInt  = heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
            Serial.printf("[AppStoreUI] Attempt %d failed HTTP %d (TLS %d: %s, intFree=%u, intMax=%u) URL: %s\n",
                          attempt, lastHttpCode, tlsErr, tlsErr ? tlsErrBuf : "none",
                          (unsigned)freeInt, (unsigned)maxInt, url.c_str());
            http.end();
            secureClient.stop();
            if (attempt == 1) vTaskDelay(pdMS_TO_TICKS(300));
        }
    }

    dialogMessage = "Error HTTP " + String(lastHttpCode);
    return false;
}

bool AppStoreUI::downloadFile(const String& url, const String& destPath, const String& loadingMsg,
                              bool modalMode, uint32_t* outCancelFlag,
                              uint32_t baseBytes, uint32_t totalBytes,
                              const String& appName, int fileIdx, int totalFiles,
                              const String& curPath, const bool* verifiedFlags) {
    if (!WiFiManager::isConnected() || WiFi.localIP() == IPAddress(0, 0, 0, 0)) {
        dialogMessage = "Please turn on WiFi first\nto access Kryon Store.";
        return false;
    }

    if (BluetoothEngine::isEnabled()) {
        BluetoothEngine::disable();
    }
    WiFi.setSleep(false);

    if (modalMode) {
        drawInstallModal(appName, fileIdx, totalFiles, curPath, baseBytes, totalBytes, verifiedFlags, 3);
    } else if (loadingMsg.length() > 0) {
        TFT_eSPI* gfx = drawTarget();
        int sw = tftInstance->width();
        int sh = tftInstance->height();
        gfx->fillScreen(TFT_BLACK);
        gfx->setTextColor(TFT_WHITE, TFT_BLACK);
        gfx->setTextDatum(MC_DATUM);
        gfx->drawString(loadingMsg, sw / 2, sh / 2 - 10, 2);
        lastDrawnState = -1;
    }

    String host = TLSHelper::extractHost(url);
    IPAddress resolvedIP;
    bool dnsResolved = false;
    for (int d = 0; d < 3; d++) {
        if (WiFi.hostByName(host.c_str(), resolvedIP)) {
            dnsResolved = true;
            break;
        }
        vTaskDelay(pdMS_TO_TICKS(250));
        esp_task_wdt_reset();
    }
    if (!dnsResolved) {
        dialogMessage = "DNS Lookup Failed!\nCannot resolve server.";
        return false;
    }

    EndsWhenSilent<WiFiClientSecure> secureClient;
    HTTPClient http;
    return downloadWithClient(http, secureClient, false, url, destPath,
                              modalMode, outCancelFlag, baseBytes, totalBytes,
                              appName, fileIdx, totalFiles, curPath, verifiedFlags,
                              tftInstance, dialogMessage, drawInstallModal, ensureParentDirs);
}

// ============================================================
// Catalog Sync & Local Cross-Check (WAMR loaded FIRST!)
// ============================================================
bool AppStoreUI::syncStoreCatalog() {
    if (!fetchRootAndCategories()) return false;
    scanInstalledApps();
    rebuildFilterList();
    catalogLoaded = true;
    lastDrawnState = -1;
    return true;
}

bool AppStoreUI::fetchRootAndCategories() {
    if (!WiFiManager::isConnected() || WiFi.localIP() == IPAddress(0, 0, 0, 0)) {
        dialogMessage = "Please turn on WiFi first\nto access Kryon Store.";
        return false;
    }
    if (BluetoothEngine::isEnabled()) BluetoothEngine::disable();
    WiFi.setSleep(false);

    String host = TLSHelper::extractHost(INDEX_URL);
    IPAddress resolvedIP;
    bool dnsOk = false;
    for (int d = 0; d < 3; d++) {
        if (WiFi.hostByName(host.c_str(), resolvedIP)) { dnsOk = true; break; }
        vTaskDelay(pdMS_TO_TICKS(250));
        esp_task_wdt_reset();
    }
    if (!dnsOk) {
        dialogMessage = "DNS Lookup Failed!\nCannot resolve server.";
        return false;
    }

    EndsWhenSilent<WiFiClientSecure> secureClient;
    HTTPClient http;
    TLSHelper::configureTLS(secureClient, INDEX_URL);

    {
        TFT_eSPI* gfx = drawTarget();
        int sw = tftInstance->width(), sh = tftInstance->height();
        gfx->fillScreen(TFT_BLACK);
        gfx->setTextColor(TFT_WHITE, TFT_BLACK);
        gfx->setTextDatum(MC_DATUM);
        gfx->drawString("Syncing Kryon Store...", sw / 2, sh / 2 - 12, 2);
        lastDrawnState = -1;
    }

    String tmpRoot = "/tmp_index.json";
    if (!downloadWithClient(http, secureClient, true, INDEX_URL, tmpRoot,
                            false, nullptr, 0, 0, "", 0, 0, "", nullptr,
                            tftInstance, dialogMessage, drawInstallModal, ensureParentDirs)) {
        return false;
    }

    struct CatFetch {
        String runtime;
        String category;
        uint8_t urlIdx;
    };
    CatFetch queue[APPSTORE_MAX_CATEGORIES * 2];
    int queueCount = 0;
    allCategoryCount = 0;
    categoryUrlCount = 0;

    auto addUniqueCat = [&](const String& catName) {
        for (int i = 0; i < allCategoryCount; i++) {
            if (allCategories[i].equalsIgnoreCase(catName)) return;
        }
        if (allCategoryCount < APPSTORE_MAX_CATEGORIES) {
            allCategories[allCategoryCount++] = catName;
        }
    };

    {
        File file = LittleFS.open(tmpRoot, "r");
        if (!file) {
            dialogMessage = "Failed to open root index";
            return false;
        }
        JsonDocument rootDoc(&s_psramAlloc);
        DeserializationError err = deserializeJson(rootDoc, file);
        file.close();
        LittleFS.remove(tmpRoot);
        if (err) {
            dialogMessage = "Root JSON Parse Failed";
            return false;
        }

        if (rootDoc["runtimes"].is<JsonObject>()) {
            JsonObject runtimes = rootDoc["runtimes"];
            if (runtimes["wamr"].is<JsonObject>()) {
                JsonObject cats = runtimes["wamr"]["categories"];
                for (JsonPair catPair : cats) {
                    if (queueCount >= APPSTORE_MAX_CATEGORIES * 2) break;
                    String catName = catPair.key().c_str();
                    uint8_t uid = (uint8_t)categoryUrlCount;
                    categoryUrls[categoryUrlCount++] = catPair.value().as<String>();
                    queue[queueCount++] = { "wamr", catName, uid };
                    addUniqueCat(catName);
                }
            }
            if (runtimes["js"].is<JsonObject>()) {
                JsonObject cats = runtimes["js"]["categories"];
                for (JsonPair catPair : cats) {
                    if (queueCount >= APPSTORE_MAX_CATEGORIES * 2) break;
                    String catName = catPair.key().c_str();
                    uint8_t uid = (uint8_t)categoryUrlCount;
                    categoryUrls[categoryUrlCount++] = catPair.value().as<String>();
                    queue[queueCount++] = { "js", catName, uid };
                    addUniqueCat(catName);
                }
            }
        } else if (rootDoc["categories"].is<JsonObject>()) {
            JsonObject cats = rootDoc["categories"];
            for (JsonPair catPair : cats) {
                if (queueCount >= APPSTORE_MAX_CATEGORIES * 2) break;
                String catName = catPair.key().c_str();
                uint8_t uid = (uint8_t)categoryUrlCount;
                categoryUrls[categoryUrlCount++] = catPair.value().as<String>();
                queue[queueCount++] = { "js", catName, uid };
                addUniqueCat(catName);
            }
        }
    }

    for (int i = 0; i < allCategoryCount - 1; i++) {
        for (int j = 0; j < allCategoryCount - i - 1; j++) {
            String a = allCategories[j]; a.toLowerCase();
            String b = allCategories[j + 1]; b.toLowerCase();
            if (a.compareTo(b) > 0) {
                String t = allCategories[j];
                allCategories[j] = allCategories[j + 1];
                allCategories[j + 1] = t;
            }
        }
    }

    catalogCount = 0;
    int sw = tftInstance->width();
    int sh = tftInstance->height();
    int barW = min(220, sw - 48);
    int barX = (sw - barW) / 2;
    int barY = (sh / 2) + 8;

    for (int q = 0; q < queueCount; q++) {
        if (catalogCount >= APPSTORE_MAX_APPS) break;

        TFT_eSPI* gfx = drawTarget();
        gfx->fillRect(0, barY - 34, sw, 56, TFT_BLACK);
        gfx->setTextColor(TFT_WHITE, TFT_BLACK);
        gfx->setTextDatum(MC_DATUM);
        String msg = "Loading " + queue[q].runtime + " / " + queue[q].category + "...";
        gfx->drawString(msg, sw / 2, barY - 22, 2);
        gfx->drawRect(barX, barY, barW, 16, TFT_WHITE);
        int fillW = ((q + 1) * (barW - 4)) / max(1, queueCount);
        gfx->fillRect(barX + 2, barY + 2, fillW, 12, TFT_CYAN);

        String tmpCat = "/tmp_cat.json";
        if (!downloadWithClient(http, secureClient, true, categoryUrls[queue[q].urlIdx], tmpCat,
                                false, nullptr, 0, 0, "", 0, 0, "", nullptr,
                                tftInstance, dialogMessage, drawInstallModal, ensureParentDirs)) {
            continue;
        }

        File cf = LittleFS.open(tmpCat, "r");
        if (!cf) continue;

        JsonDocument catDoc(&s_psramAlloc);
        DeserializationError cerr = deserializeJson(catDoc, cf);
        cf.close();
        LittleFS.remove(tmpCat);
        if (cerr) continue;

        JsonObject apps = catDoc["apps"];
        for (JsonPair kv : apps) {
            if (catalogCount >= APPSTORE_MAX_APPS) break;
            JsonObject appData = kv.value().as<JsonObject>();

            int requiredApi = 1;
            if (appData["api_level"].is<int>()) requiredApi = appData["api_level"].as<int>();
            else if (appData["api_level"].is<const char*>()) requiredApi = String(appData["api_level"].as<const char*>()).toInt();
            else if (appData["api"].is<int>()) requiredApi = appData["api"].as<int>();
            else if (appData["api"].is<const char*>()) requiredApi = String(appData["api"].as<const char*>()).toInt();
            if (requiredApi <= 0) requiredApi = 1;
            if (requiredApi > KRYONOS_API_LEVEL) continue;

            AppStoreItem& item = catalogApps[catalogCount];
            memset(&item, 0, sizeof(AppStoreItem));
            copyStr(item.id, sizeof(item.id), kv.key().c_str());
            copyStr(item.packageName, sizeof(item.packageName), appData["packageName"] | item.id);
            copyStr(item.name, sizeof(item.name), item.id);

            String rt = appData["runtime"] | queue[q].runtime;
            rt.toLowerCase();
            copyStr(item.runtime, sizeof(item.runtime), rt.c_str());
            copyStr(item.category, sizeof(item.category), queue[q].category.c_str());
            item.api = requiredApi;
            copyStr(item.baseUrl, sizeof(item.baseUrl), appData["baseUrl"] | "");
            item.catUrlIdx = queue[q].urlIdx;

            copyStr(item.metaRel, sizeof(item.metaRel), appData["meta"] | "app.json");
            copyStr(item.appRel,  sizeof(item.appRel),  appData["app"]  | "main.js");
            copyStr(item.metaSha256, sizeof(item.metaSha256), appData["meta_sha256"] | (appData["metaSha256"] | ""));
            copyStr(item.appSha256,  sizeof(item.appSha256),  appData["app_sha256"]  | (appData["appSha256"]  | ""));

            uint32_t sumSz = 0;
            int fCnt = 0;
            if (appData["files"].is<JsonArray>()) {
                JsonArray filesArr = appData["files"];
                fCnt = filesArr.size();
                for (JsonObject fObj : filesArr) {
                    sumSz += (uint32_t)(fObj["size"] | 0);
                }
            }
            item.fileCount = fCnt;
            item.totalSize = sumSz;

            catalogCount++;
        }
    }

    secureClient.stop();

    // Sort: WAMR apps first, then JS, alphabetically within each runtime
    for (int i = 0; i < catalogCount - 1; i++) {
        for (int j = 0; j < catalogCount - i - 1; j++) {
            bool w1 = (strcmp(catalogApps[j].runtime, "wamr") == 0);
            bool w2 = (strcmp(catalogApps[j + 1].runtime, "wamr") == 0);
            bool swap = false;
            if (!w1 && w2) swap = true;
            else if (w1 == w2) {
                if (strcasecmp(catalogApps[j].name, catalogApps[j + 1].name) > 0) swap = true;
            }
            if (swap) {
                AppStoreItem tmp = catalogApps[j];
                catalogApps[j] = catalogApps[j + 1];
                catalogApps[j + 1] = tmp;
            }
        }
    }

    return true;
}

void AppStoreUI::requestRescan() {
    needsRescan = true;
}

void AppStoreUI::scanInstalledApps() {
    needsRescan = false;
    // Each folder is read once: to ask for every app of the catalog by itself takes nearly a second
    String folders[2];
    for (int fsIdx = 0; fsIdx < 2; fsIdx++) {
        if (fsIdx == 0 && !FileSystem::isSDMounted()) continue;
        File dir = FileSystem::openFile(fsIdx == 0 ? "/sd/apps" : "/local/apps");
        if (!dir) continue;
        for (String name = dir.getNextFileName(); name.length() > 0; name = dir.getNextFileName()) folders[fsIdx] += name + "/";
        folders[fsIdx].toLowerCase();   // an SD card does not tell capitals from small letters
    }

    for (int c = 0; c < catalogCount; c++) {
        catalogApps[c].installed = false;
        catalogApps[c].installedVersion[0] = '\0';
        catalogApps[c].hasUpdate = false;

        String pkg = String(catalogApps[c].packageName);
        String folder = "/" + pkg + "/";
        folder.toLowerCase();
        for (int fsIdx = 0; fsIdx < 2; fsIdx++) {
            if (folders[fsIdx].indexOf(folder) < 0) continue;
            String base = (fsIdx == 0 ? "/sd/apps/" : "/local/apps/") + pkg + "/";
            String jsonStr = FileSystem::readTextFile((base + "app.json").c_str());
            if (jsonStr.length() == 0) continue;

            catalogApps[c].installed = true;
            copyStr(catalogApps[c].installedVersion, sizeof(catalogApps[c].installedVersion),
                    FileSystem::parseJsonValue(jsonStr, "version").c_str());

            String mainEntry = FileSystem::parseJsonValue(jsonStr, "main");
            if (mainEntry.length() == 0) {
                mainEntry = (strcmp(catalogApps[c].runtime, "wamr") == 0) ? "main.wasm" : "main.js";
            }
            String mainPath = base + mainEntry;
            if (catalogApps[c].appSha256[0] != '\0') {
                String localHash = CryptoEngine::sha256File(mainPath.c_str());   // empty if there is no such file
                if (localHash.length() > 0 && !localHash.equalsIgnoreCase(catalogApps[c].appSha256)) {
                    catalogApps[c].hasUpdate = true;
                }
            }
            break;
        }
    }
}

int AppStoreUI::countUpdates() {
    int cnt = 0;
    for (int i = 0; i < catalogCount; i++) {
        if (catalogApps[i].hasUpdate) cnt++;
    }
    return cnt;
}

void AppStoreUI::rebuildFilterList() {
    filteredCount = 0;
    String qLower = searchQuery;
    qLower.toLowerCase();

    for (int i = 0; i < catalogCount; i++) {
        const AppStoreItem& item = catalogApps[i];

        if (activeTab == 1 && !item.hasUpdate) continue;
        if (activeTab == 2 && !item.installed) continue;

        if (runtimeFilter == 1 && strcmp(item.runtime, "wamr") != 0) continue;
        if (runtimeFilter == 2 && strcmp(item.runtime, "js") != 0) continue;

        if (categoryFilter > 0 && categoryFilter <= allCategoryCount) {
            if (!allCategories[categoryFilter - 1].equalsIgnoreCase(item.category)) continue;
        }

        if (qLower.length() > 0) {
            String nL = String(item.name); nL.toLowerCase();
            String pL = String(item.packageName); pL.toLowerCase();
            String cL = String(item.category); cL.toLowerCase();
            if (nL.indexOf(qLower) < 0 && pL.indexOf(qLower) < 0 && cL.indexOf(qLower) < 0) continue;
        }

        filteredIndices[filteredCount++] = i;
    }

    if (selectedIndex >= filteredCount) selectedIndex = max(0, filteredCount - 1);
    if (scrollOffset > selectedIndex) scrollOffset = selectedIndex;
    if (scrollOffset < 0) scrollOffset = 0;
}

bool AppStoreUI::loadAppFilesManifest(int catIdx) {
    selectedFileCount = 0;
    if (catIdx < 0 || catIdx >= catalogCount) return false;
    AppStoreItem& item = catalogApps[catIdx];
    String catUrl = getCategoryUrl(item);
    if (catUrl.length() == 0) return false;

    String tmpCat = "/tmp_detail_cat.json";
    if (!downloadFile(catUrl, tmpCat, "Loading manifest...")) return false;

    File cf = LittleFS.open(tmpCat, "r");
    if (!cf) return false;

    JsonDocument catDoc(&s_psramAlloc);
    DeserializationError err = deserializeJson(catDoc, cf);
    cf.close();
    LittleFS.remove(tmpCat);
    if (err) return false;

    JsonObject appData = catDoc["apps"][item.id];
    if (appData.isNull()) return false;

    if (appData["files"].is<JsonArray>()) {
        JsonArray filesArr = appData["files"];
        for (JsonObject fObj : filesArr) {
            if (selectedFileCount >= APPSTORE_MAX_FILES) break;
            copyStr(selectedFiles[selectedFileCount].path, sizeof(selectedFiles[selectedFileCount].path), fObj["path"] | "");
            selectedFiles[selectedFileCount].size = (uint32_t)(fObj["size"] | 0);
            copyStr(selectedFiles[selectedFileCount].sha256, sizeof(selectedFiles[selectedFileCount].sha256), fObj["sha256"] | "");
            selectedFileCount++;
        }
    }
    return true;
}

bool AppStoreUI::loadAppDetails(int catIdx) {
    if (catIdx < 0 || catIdx >= catalogCount) return false;
    AppStoreItem& item = catalogApps[catIdx];

    if (!WiFiManager::isConnected() || WiFi.localIP() == IPAddress(0, 0, 0, 0)) {
        return false;
    }
    if (BluetoothEngine::isEnabled()) BluetoothEngine::disable();
    WiFi.setSleep(false);

    tftInstance->resetViewport();
    tftInstance->setSwapBytes(false);
    tftInstance->fillScreen(TFT_BLACK);
    tftInstance->setTextColor(TFT_WHITE, TFT_BLACK);
    tftInstance->setTextDatum(MC_DATUM);
    tftInstance->drawString("Loading app details...", tftInstance->width() / 2, tftInstance->height() / 2, 2);

    String catUrl  = getCategoryUrl(item);
    String metaUrl = getMetaUrl(item);

    EndsWhenSilent<WiFiClientSecure> secureClient;
    HTTPClient http;
    TLSHelper::configureTLS(secureClient, metaUrl.length() > 0 ? metaUrl : catUrl);

    selectedFileCount = 0;
    if (catUrl.length() > 0) {
        String tmpCat = "/tmp_detail_cat.json";
        if (downloadWithClient(http, secureClient, true, catUrl, tmpCat,
                               false, nullptr, 0, 0, "", 0, 0, "", nullptr,
                               tftInstance, dialogMessage, drawInstallModal, ensureParentDirs)) {
            File cf = LittleFS.open(tmpCat, "r");
            if (cf) {
                JsonDocument catDoc(&s_psramAlloc);
                if (!deserializeJson(catDoc, cf)) {
                    JsonObject appData = catDoc["apps"][item.id];
                    if (!appData.isNull() && appData["files"].is<JsonArray>()) {
                        JsonArray filesArr = appData["files"];
                        for (JsonObject fObj : filesArr) {
                            if (selectedFileCount >= APPSTORE_MAX_FILES) break;
                            copyStr(selectedFiles[selectedFileCount].path, sizeof(selectedFiles[selectedFileCount].path), fObj["path"] | "");
                            selectedFiles[selectedFileCount].size = (uint32_t)(fObj["size"] | 0);
                            copyStr(selectedFiles[selectedFileCount].sha256, sizeof(selectedFiles[selectedFileCount].sha256), fObj["sha256"] | "");
                            selectedFileCount++;
                        }
                    }
                }
                cf.close();
            }
            LittleFS.remove(tmpCat);
        }
    }

    if (!item.metaLoaded && metaUrl.length() > 0) {
        String tmpMeta = "/tmp_meta.json";
        if (downloadWithClient(http, secureClient, true, metaUrl, tmpMeta,
                               false, nullptr, 0, 0, "", 0, 0, "", nullptr,
                               tftInstance, dialogMessage, drawInstallModal, ensureParentDirs)) {
            File mf = LittleFS.open(tmpMeta, "r");
            if (mf) {
                JsonDocument doc(&s_psramAlloc);
                if (!deserializeJson(doc, mf)) {
                    copyStr(item.name, sizeof(item.name), doc["name"] | item.name);
                    copyStr(item.description, sizeof(item.description), doc["description"] | "No description provided.");
                    copyStr(item.author, sizeof(item.author), doc["author"] | "Unknown");
                    copyStr(item.version, sizeof(item.version), doc["version"] | "1.0.0");
                    copyStr(item.changelog, sizeof(item.changelog), doc["changelog"] | "");
                    if (doc["api_level"].is<int>()) item.api = doc["api_level"].as<int>();
                    else if (doc["api"].is<int>()) item.api = doc["api"].as<int>();
                    item.metaLoaded = true;
                    if (item.installed && item.installedVersion[0] != '\0') {
                        if (compareVersions(String(item.version), String(item.installedVersion)) > 0) {
                            item.hasUpdate = true;
                        }
                    }
                }
                mf.close();
            }
            LittleFS.remove(tmpMeta);
        }
    }
    secureClient.stop();

    if (!item.metaLoaded && item.installed) {
        for (int fsIdx = 0; fsIdx < 2; fsIdx++) {
            if (fsIdx == 0 && !FileSystem::isSDMounted()) continue;
            String localJsonPath = (fsIdx == 0 ? "/sd/apps/" : "/local/apps/") + String(item.packageName) + "/app.json";
            if (!FileSystem::exists(localJsonPath.c_str())) continue;
            String txt = FileSystem::readTextFile(localJsonPath.c_str());
            JsonDocument doc(&s_psramAlloc);
            if (!deserializeJson(doc, txt)) {
                copyStr(item.name, sizeof(item.name), doc["name"] | item.name);
                copyStr(item.description, sizeof(item.description), doc["description"] | "No description provided.");
                copyStr(item.author, sizeof(item.author), doc["author"] | "Unknown");
                copyStr(item.version, sizeof(item.version), doc["version"] | "1.0.0");
                copyStr(item.changelog, sizeof(item.changelog), doc["changelog"] | "");
                if (doc["api_level"].is<int>()) item.api = doc["api_level"].as<int>();
                else if (doc["api"].is<int>()) item.api = doc["api"].as<int>();
                item.metaLoaded = true;
            }
            break;
        }
    }

    lastDrawnState = -1;
    return true;
}

// ============================================================
// Screen 1: Unified Browse UI (Flicker-Free Partial Redraw)
// ============================================================
void AppStoreUI::drawBrowse() {
    TFT_eSPI* gfx = drawTarget();
    int16_t sw = tftInstance->width();
    int16_t sh = tftInstance->height();
    gfx->resetViewport();
    gfx->setSwapBytes(false);
    if (lastDrawnState != 0) {
        gfx->fillScreen(TFT_BLACK);
        lastDrawnState = 0;
    }

    gfx->fillRect(0, 0, sw, 26, 0x10A3);
    gfx->drawFastHLine(0, 26, sw, TFT_GREEN);
    // Clear, slightly larger non-red EXIT button on top-left
    gfx->fillRoundRect(4, 3, 44, 20, 4, 0x2945);
    gfx->drawRoundRect(4, 3, 44, 20, 4, TFT_CYAN);
    gfx->setTextDatum(MC_DATUM);
    gfx->setTextColor(TFT_WHITE, 0x2945);
    gfx->drawString("EXIT", 26, 13, 1);

    gfx->setTextDatum(ML_DATUM);
    String title = (searchQuery.length() > 0) ? ("Find:" + searchQuery) : "Kryon Store";
    gfx->setTextColor(TFT_GREEN, 0x10A3);
    gfx->drawString(title.c_str(), 54, 13, 2);

    gfx->fillRoundRect(sw - 54, 4, 22, 18, 4, TFT_BLACK);
    drawSearchIcon(sw - 50, 6, (searchQuery.length() > 0) ? TFT_YELLOW : TFT_WHITE);
    gfx->fillRoundRect(sw - 28, 4, 22, 18, 4, TFT_BLACK);
    drawRefreshIcon(sw - 24, 6, TFT_CYAN);

    gfx->fillRect(0, 27, sw, 42, TFT_BLACK);
    const char* rtLabels[3] = { "All", "WAMR", "JS" };
    int rx = 6;
    for (int r = 0; r < 3; r++) {
        int pw = gfx->textWidth(rtLabels[r], 1) + 14;
        uint16_t bg = (runtimeFilter == r) ? TFT_CYAN : 0x18E3;
        uint16_t fg = (runtimeFilter == r) ? TFT_BLACK : TFT_WHITE;
        gfx->fillRoundRect(rx, 29, pw, 17, 4, bg);
        gfx->setTextColor(fg, bg);
        gfx->setTextDatum(MC_DATUM);
        gfx->drawString(rtLabels[r], rx + pw / 2, 38, 1);
        rx += pw + 5;
    }

    int updCnt = countUpdates();
    if (activeTab == 1 && updCnt > 0) {
        String uaTxt = "Update All (" + String(updCnt) + ")";
        int uw = gfx->textWidth(uaTxt.c_str(), 1) + 14;
        gfx->fillRoundRect(sw - uw - 6, 29, uw, 17, 4, TFT_ORANGE);
        gfx->setTextColor(TFT_BLACK, TFT_ORANGE);
        gfx->setTextDatum(MC_DATUM);
        gfx->drawString(uaTxt.c_str(), sw - uw / 2 - 6, 38, 1);
    }

    int cx = 6;
    int maxCatX = sw - 24;
    {
        int pw = 30;
        uint16_t bg = (categoryFilter == 0) ? TFT_GREEN : 0x18E3;
        uint16_t fg = (categoryFilter == 0) ? TFT_BLACK : TFT_WHITE;
        gfx->fillRoundRect(cx, 49, pw, 17, 4, bg);
        gfx->setTextColor(fg, bg);
        gfx->setTextDatum(MC_DATUM);
        gfx->drawString("All", cx + pw / 2, 58, 1);
        cx += pw + 4;
    }
    for (int i = catPillOffset; i < allCategoryCount; i++) {
        int pw = gfx->textWidth(allCategories[i].c_str(), 1) + 10;
        if (cx + pw > maxCatX) break;
        uint16_t bg = (categoryFilter == i + 1) ? TFT_GREEN : 0x18E3;
        uint16_t fg = (categoryFilter == i + 1) ? TFT_BLACK : TFT_WHITE;
        gfx->fillRoundRect(cx, 49, pw, 17, 4, bg);
        gfx->setTextColor(fg, bg);
        gfx->setTextDatum(MC_DATUM);
        gfx->drawString(allCategories[i].c_str(), cx + pw / 2, 58, 1);
        cx += pw + 4;
    }
    gfx->fillRoundRect(sw - 20, 49, 16, 17, 4, 0x2945);
    gfx->setTextColor(TFT_WHITE, 0x2945);
    gfx->setTextDatum(MC_DATUM);
    gfx->drawString(">", sw - 12, 58, 1);
    gfx->drawFastHLine(0, 69, sw, 0x3186);

    int listTop = 71;
    int listBot = sh - 29;
    gfx->fillRect(0, listTop - 1, sw, listBot - listTop + 2, TFT_BLACK);
    int rowH = 38;
    int rowsPerPage = max(1, (listBot - listTop) / rowH);
    bool hasScroll = (filteredCount > rowsPerPage);
    int cardRightMargin = hasScroll ? 14 : 4;

    if (filteredCount == 0) {
        gfx->setTextColor(TFT_LIGHTGREY, TFT_BLACK);
        gfx->setTextDatum(MC_DATUM);
        gfx->drawString("No matching apps found.", sw / 2, (listTop + listBot) / 2, 2);
    } else {
        for (int r = 0; r < rowsPerPage; r++) {
            int fIdx = scrollOffset + r;
            if (fIdx >= filteredCount) break;
            const AppStoreItem& item = catalogApps[filteredIndices[fIdx]];
            int ry = listTop + r * rowH;
            bool sel = (fIdx == selectedIndex);
            uint16_t cardBg = sel ? 0x1925 : 0x0841;
            int cardW = sw - 4 - cardRightMargin;

            gfx->fillRoundRect(4, ry + 2, cardW, rowH - 4, 5, cardBg);
            if (sel) gfx->drawRoundRect(4, ry + 2, cardW, rowH - 4, 5, TFT_CYAN);

            bool isWamr = (strcmp(item.runtime, "wamr") == 0);
            uint16_t iconCol = isWamr ? TFT_CYAN : TFT_YELLOW;
            gfx->fillRoundRect(9, ry + 6, 26, 26, 4, 0x10A3);
            gfx->drawRoundRect(9, ry + 6, 26, 26, 4, iconCol);
            gfx->setTextColor(iconCol, 0x10A3);
            gfx->setTextDatum(MC_DATUM);
            gfx->drawString(isWamr ? "W" : "JS", 22, ry + 19, 1);

            gfx->setTextDatum(TL_DATUM);
            gfx->setTextColor(TFT_WHITE, cardBg);
            String dispName = String(item.name);
            int maxNameChars = hasScroll ? 16 : 18;
            if ((int)dispName.length() > maxNameChars) dispName = dispName.substring(0, maxNameChars - 1) + ".";
            gfx->drawString(dispName.c_str(), 41, ry + 6, 2);

            int rightEdge = 4 + cardW - 6;
            String appUrlStr = getAppUrl(item);
            String rtBadge = isWamr ? (appUrlStr.endsWith(".aot") ? "[AOT]" : "[WASM]") : "[JS]";
            gfx->setTextDatum(TR_DATUM);
            gfx->setTextColor(iconCol, cardBg);
            gfx->drawString(rtBadge.c_str(), rightEdge, ry + 7, 1);

            gfx->setTextDatum(TL_DATUM);
            gfx->setTextColor(TFT_LIGHTGREY, cardBg);
            String sub = String(item.category) + " - " + formatSizeKB(item.totalSize);
            gfx->drawString(sub.c_str(), 41, ry + 24, 1);

            const char* actTxt = item.hasUpdate ? "Update" : (item.installed ? "Open" : "Install");
            uint16_t actBg = item.hasUpdate ? TFT_ORANGE : (item.installed ? TFT_GREEN : TFT_CYAN);
            int actW = 46;
            gfx->fillRoundRect(rightEdge - actW, ry + 20, actW, 14, 3, actBg);
            gfx->setTextColor(TFT_BLACK, actBg);
            gfx->setTextDatum(MC_DATUM);
            gfx->drawString(actTxt, rightEdge - actW / 2, ry + 27, 1);
        }

        // Touch Scrollbar on right edge
        if (hasScroll) {
            int sbX = sw - 10;
            int sbY = listTop + 2;
            int sbH = (listBot - listTop) - 4;
            gfx->fillRoundRect(sbX, sbY, 7, sbH, 3, 0x18E3);
            int thumbH = max(16, (sbH * rowsPerPage) / filteredCount);
            int maxOff = max(1, filteredCount - rowsPerPage);
            int thumbY = sbY + ((sbH - thumbH) * scrollOffset) / maxOff;
            gfx->fillRoundRect(sbX, thumbY, 7, thumbH, 3, TFT_CYAN);
        }
    }

    int tabY = sh - 27;
    gfx->fillRect(0, tabY, sw, 27, 0x10A3);
    gfx->drawFastHLine(0, tabY, sw, TFT_WHITE);
    String tabNames[3] = {
        "Explore",
        "Updates (" + String(updCnt) + ")",
        "My"
    };
    int tabW = sw / 3;
    for (int t = 0; t < 3; t++) {
        bool act = (activeTab == t);
        if (act) gfx->fillRect(t * tabW + 2, tabY + 2, tabW - 4, 23, TFT_GREEN);
        gfx->setTextColor(act ? TFT_BLACK : TFT_WHITE, act ? TFT_GREEN : 0x10A3);
        gfx->setTextDatum(MC_DATUM);
        gfx->drawString(tabNames[t].c_str(), t * tabW + tabW / 2, tabY + 14, 1);
    }
}

// ============================================================
// Screen 2: App Detail Screen
// ============================================================
void AppStoreUI::drawDetail() {
    if (selectedAppIdx < 0 || selectedAppIdx >= catalogCount) return;
    const AppStoreItem& item = catalogApps[selectedAppIdx];
    TFT_eSPI* gfx = drawTarget();
    int16_t sw = tftInstance->width();
    int16_t sh = tftInstance->height();
    gfx->resetViewport();
    gfx->setSwapBytes(false);
    gfx->fillScreen(TFT_BLACK);
    lastDrawnState = 1;

    gfx->fillRect(0, 0, sw, 26, 0x10A3);
    gfx->drawFastHLine(0, 26, sw, TFT_CYAN);
    gfx->setTextDatum(ML_DATUM);
    gfx->setTextColor(TFT_WHITE, 0x10A3);
    gfx->drawString("<- Back", 8, 13, 2);

    if (item.installed) {
        gfx->fillRoundRect(sw - 68, 4, 62, 18, 4, TFT_RED);
        gfx->setTextColor(TFT_WHITE, TFT_RED);
        gfx->setTextDatum(MC_DATUM);
        gfx->drawString("Uninstall", sw - 37, 13, 1);
    }

    bool isWamr = (strcmp(item.runtime, "wamr") == 0);
    uint16_t iconCol = isWamr ? TFT_CYAN : TFT_YELLOW;
    gfx->fillRoundRect(10, 32, 38, 38, 6, 0x10A3);
    gfx->drawRoundRect(10, 32, 38, 38, 6, iconCol);
    gfx->setTextColor(iconCol, 0x10A3);
    gfx->setTextDatum(MC_DATUM);
    gfx->drawString(isWamr ? "WAMR" : "JS", 29, 51, 1);

    gfx->setTextDatum(TL_DATUM);
    gfx->setTextColor(TFT_WHITE, TFT_BLACK);
    gfx->drawString(item.name, 56, 32, 2);
    gfx->setTextColor(TFT_LIGHTGREY, TFT_BLACK);
    gfx->drawString(item.packageName, 56, 50, 1);

    String verStr = (item.version[0] != '\0') ? String(item.version) : String("1.0.0");
    String badges = (isWamr ? "[WAMR] " : "[JS] ") + String("[API ") + String(item.api) + "] [v" + verStr + "]";
    gfx->setTextColor(iconCol, TFT_BLACK);
    gfx->drawString(badges.c_str(), 56, 61, 1);

    String btnLabel;
    uint16_t btnBg;
    if (item.hasUpdate) {
        btnLabel = "Update (" + formatSizeKB(item.totalSize) + ")";
        btnBg = TFT_ORANGE;
    } else if (item.installed) {
        btnLabel = "Open App";
        btnBg = TFT_GREEN;
    } else {
        btnLabel = "Install (" + formatSizeKB(item.totalSize) + ")";
        btnBg = TFT_CYAN;
    }
    gfx->fillRoundRect(10, 76, sw - 20, 24, 5, btnBg);
    gfx->setTextColor(TFT_BLACK, btnBg);
    gfx->setTextDatum(MC_DATUM);
    gfx->drawString(btnLabel.c_str(), sw / 2, 88, 2);

    int y = 106 - detailScroll * 12;
    int maxY = sh - 6;
    int totalLines = 0;
    gfx->setTextDatum(TL_DATUM);

    auto drawLineIfVis = [&](const String& txt, uint16_t col, int font) {
        if (y >= 104 && y <= maxY - 10) {
            gfx->setTextColor(col, TFT_BLACK);
            gfx->drawString(txt.c_str(), 10, y, font);
        }
        int step = (font == 2) ? 16 : 12;
        y += step;
        totalLines++;
    };

    int maxChars = max(22, (sw - 30) / 6);
    auto drawWrapped = [&](const String& text, uint16_t col) {
        int idx = 0;
        while (idx < (int)text.length()) {
            int end = min((int)text.length(), idx + maxChars);
            if (end < (int)text.length()) {
                int sp = text.lastIndexOf(' ', end);
                if (sp > idx) end = sp;
            }
            drawLineIfVis(text.substring(idx, end), col, 1);
            idx = end;
            if (idx < (int)text.length() && text[idx] == ' ') idx++;
        }
    };

    String metaLine = "Files: " + String(selectedFileCount > 0 ? selectedFileCount : item.fileCount) +
                      " | Cat: " + String(item.category);
    drawLineIfVis(metaLine, TFT_CYAN, 1);

    String desc = "About: " + ((item.description[0] != '\0') ? String(item.description) : String("No description."));
    drawWrapped(desc, TFT_WHITE);

    if (item.changelog[0] != '\0') {
        drawLineIfVis("What's new:", TFT_YELLOW, 1);
        drawWrapped("  " + String(item.changelog), TFT_LIGHTGREY);
    }

    if (selectedFileCount > 0) {
        drawLineIfVis("Package contents:", TFT_GREEN, 1);
        for (int f = 0; f < selectedFileCount; f++) {
            String fline = " - " + String(selectedFiles[f].path) + " (" + formatSizeKB(selectedFiles[f].size) + ")";
            if ((int)fline.length() > maxChars) fline = fline.substring(0, maxChars - 1) + ".";
            drawLineIfVis(fline, TFT_LIGHTGREY, 1);
        }
    }

    // Touch scrollbar for Detail screen when content overflows
    int visLines = max(1, (maxY - 106) / 12);
    if (totalLines > visLines) {
        int sbX = sw - 10;
        int sbY = 106;
        int sbH = (maxY - 106);
        gfx->fillRoundRect(sbX, sbY, 7, sbH, 3, 0x18E3);
        int thumbH = max(16, (sbH * visLines) / totalLines);
        int maxScr = max(1, totalLines - visLines);
        int clampedScr = min(detailScroll, maxScr);
        int thumbY = sbY + ((sbH - thumbH) * clampedScr) / maxScr;
        gfx->fillRoundRect(sbX, thumbY, 7, thumbH, 3, TFT_CYAN);
    }
}

// ============================================================
// Screen 3: Multi-File Download Modal
// ============================================================
void AppStoreUI::drawInstallModal(const String& appName, int fileIdx, int totalFiles,
                                  const String& curPath, uint32_t dlBytes, uint32_t totalBytes,
                                  const bool* verifiedFlags, int maxShow) {
    TFT_eSPI* gfx = drawTarget();
    int sw = tftInstance->width();
    int sh = tftInstance->height();
    int mW = min(280, sw - 24);
    int mH = min(204, sh - 20);
    int mX = (sw - mW) / 2;
    int mY = (sh - mH) / 2;

    if (lastDrawnState != 3) {
        gfx->fillScreen(TFT_BLACK);
        lastDrawnState = 3;
    }
    gfx->fillRoundRect(mX, mY, mW, mH, 8, 0x10A3);
    gfx->drawRoundRect(mX, mY, mW, mH, 8, TFT_CYAN);

    gfx->setTextDatum(MC_DATUM);
    gfx->setTextColor(TFT_WHITE, 0x10A3);
    String hdr = "Installing " + appName;
    gfx->drawString(hdr.c_str(), sw / 2, mY + 14, 2);

    gfx->setTextDatum(TL_DATUM);
    gfx->setTextColor(TFT_CYAN, 0x10A3);
    String fHdr = "File " + String(fileIdx + 1) + " of " + String(max(1, totalFiles)) + ": " + curPath;
    if ((int)fHdr.length() > 38) fHdr = fHdr.substring(0, 37) + ".";
    gfx->drawString(fHdr.c_str(), mX + 12, mY + 32, 1);

    int barX = mX + 12;
    int barY = mY + 46;
    int barW = mW - 56;
    int barH = 14;
    gfx->drawRect(barX, barY, barW, barH, TFT_WHITE);
    int pct = (totalBytes > 0) ? (int)min((uint32_t)100, (uint32_t)((dlBytes * 100ULL) / totalBytes)) : 0;
    int fillW = (pct * (barW - 4)) / 100;
    gfx->fillRect(barX + 2, barY + 2, fillW, barH - 4, TFT_GREEN);

    gfx->setTextDatum(MR_DATUM);
    gfx->setTextColor(TFT_WHITE, 0x10A3);
    gfx->drawString((String(pct) + "%").c_str(), mX + mW - 12, barY + 7, 1);

    gfx->setTextDatum(TL_DATUM);
    gfx->setTextColor(TFT_LIGHTGREY, 0x10A3);
    String szTxt = formatSizeKB(dlBytes) + " / " + formatSizeKB(totalBytes);
    gfx->drawString(szTxt.c_str(), mX + 12, mY + 66, 1);

    int startF = max(0, fileIdx - (maxShow - 1));
    int listY = mY + 84;
    for (int i = 0; i < maxShow; i++) {
        int fi = startF + i;
        if (fi >= selectedFileCount) break;
        int ry = listY + i * 22;
        bool ver = (verifiedFlags && verifiedFlags[fi]);
        if (ver) {
            drawCheckIcon(mX + 12, ry, TFT_GREEN);
            gfx->setTextColor(TFT_GREEN, 0x10A3);
            gfx->drawString((String(selectedFiles[fi].path) + " (verified)").c_str(), mX + 26, ry, 1);
        } else if (fi == fileIdx) {
            gfx->setTextColor(TFT_CYAN, 0x10A3);
            gfx->drawString((String("[..] ") + selectedFiles[fi].path).c_str(), mX + 12, ry, 1);
        } else {
            gfx->setTextColor(TFT_DARKGREY, 0x10A3);
            gfx->drawString((String("[  ] ") + selectedFiles[fi].path).c_str(), mX + 12, ry, 1);
        }
    }

    int cY = mY + mH - 28;
    gfx->fillRoundRect(sw / 2 - 48, cY, 96, 22, 5, TFT_RED);
    gfx->setTextColor(TFT_WHITE, TFT_RED);
    gfx->setTextDatum(MC_DATUM);
    gfx->drawString("Cancel", sw / 2, cY + 11, 1);
}

void AppStoreUI::drawDialog() {
    TFT_eSPI* gfx = drawTarget();
    int16_t sw = tftInstance->width();
    int16_t sh = tftInstance->height();
    gfx->resetViewport();
    gfx->setSwapBytes(false);
    gfx->fillScreen(TFT_BLACK);
    lastDrawnState = 2;
    gfx->fillRoundRect(20, 44, sw - 40, sh - 88, 8, 0x10A3);
    gfx->drawRoundRect(20, 44, sw - 40, sh - 88, 8, TFT_WHITE);

    gfx->setTextColor(TFT_WHITE, 0x10A3);
    gfx->setTextDatum(MC_DATUM);
    int yOff = sh / 2 - 22;
    int start = 0;
    while (start < (int)dialogMessage.length()) {
        int nl = dialogMessage.indexOf('\n', start);
        if (nl < 0) nl = dialogMessage.length();
        gfx->drawString(dialogMessage.substring(start, nl).c_str(), sw / 2, yOff, 2);
        yOff += 20;
        start = nl + 1;
    }

    int okY = sh - 42;
    gfx->fillRoundRect(sw / 2 - 45, okY, 90, 28, 6, TFT_GREEN);
    gfx->setTextColor(TFT_BLACK, TFT_GREEN);
    gfx->drawString("OK", sw / 2, okY + 14, 2);
}

void AppStoreUI::drawStoragePrompt() {
    TFT_eSPI* gfx = drawTarget();
    int16_t sw = tftInstance->width();
    int16_t sh = tftInstance->height();
    gfx->resetViewport();
    gfx->setSwapBytes(false);
    gfx->fillScreen(TFT_BLACK);
    lastDrawnState = 3;

    gfx->fillRoundRect(16, 36, sw - 32, sh - 72, 8, 0x10A3);
    gfx->drawRoundRect(16, 36, sw - 32, sh - 72, 8, TFT_ORANGE);

    gfx->setTextDatum(MC_DATUM);
    gfx->setTextColor(TFT_ORANGE, 0x10A3);
    gfx->drawString("Low LFS Storage", sw / 2, 56, 2);

    gfx->setTextColor(TFT_WHITE, 0x10A3);
    gfx->drawString(storagePromptLine1.c_str(), sw / 2, 86, 1);
    gfx->setTextColor(TFT_CYAN, 0x10A3);
    gfx->drawString(storagePromptLine2.c_str(), sw / 2, 104, 1);
    gfx->setTextColor(TFT_YELLOW, 0x10A3);
    gfx->drawString(storagePromptQuestion.c_str(), sw / 2, 128, 2);

    int btnY = sh - 76;
    int btnW = (sw - 68) / 2;
    gfx->fillRoundRect(24, btnY, btnW, 28, 6, TFT_GREEN);
    gfx->setTextColor(TFT_BLACK, TFT_GREEN);
    gfx->drawString("Yes (SD)", 24 + btnW / 2, btnY + 14, 2);

    gfx->fillRoundRect(sw - 24 - btnW, btnY, btnW, 28, 6, 0x2945);
    gfx->drawRoundRect(sw - 24 - btnW, btnY, btnW, 28, 6, TFT_WHITE);
    gfx->setTextColor(TFT_WHITE, 0x2945);
    gfx->drawString("No", sw - 24 - btnW / 2, btnY + 14, 2);
}

// ============================================================
// Multi-File Install, Update All, Launch & Uninstall
// ============================================================
bool AppStoreUI::installSingleAppDirect(int catIdx, bool useInstallerUI, bool forceMoveToSD) {
    if (catIdx < 0 || catIdx >= catalogCount) return false;
    AppStoreItem& item = catalogApps[catIdx];

    if (selectedFileCount == 0 && !loadAppFilesManifest(catIdx)) {
        dialogMessage = "Failed to load package\nfile manifest.";
        return false;
    }

    bool useSD = FileSystem::isSDMounted() && FileSystem::exists("/sd/");
    String destFolder = useSD ? "/sd/tmp_download/" : "/local/tmp_download/";
    cleanupDir(destFolder);
    FileSystem::mkdir(destFolder.c_str());

    uint32_t totalBytes = 0;
    for (int i = 0; i < selectedFileCount; i++) totalBytes += selectedFiles[i].size;
    if (totalBytes == 0) totalBytes = item.totalSize;

    bool verifiedFlags[APPSTORE_MAX_FILES];
    memset(verifiedFlags, 0, sizeof(verifiedFlags));

    uint32_t baseBytes = 0;
    uint32_t cancelFlag = 0;
    lastDrawnState = -1;

    EndsWhenSilent<WiFiClientSecure> secureClient;
    HTTPClient http;
    TLSHelper::configureTLS(secureClient, String(item.baseUrl));

    for (int i = 0; i < selectedFileCount; i++) {
        const AppStoreFileEntry& fe = selectedFiles[i];
        String fpath = String(fe.path);
        String url = fpath.startsWith("http") ? fpath : (String(item.baseUrl) + fpath);
        String destPath = destFolder + fpath;

        drawInstallModal(String(item.name), i, selectedFileCount, fpath,
                         baseBytes, totalBytes, verifiedFlags, 3);

        if (!downloadWithClient(http, secureClient, true, url, destPath, true, &cancelFlag,
                                baseBytes, totalBytes, String(item.name), i, selectedFileCount,
                                fpath, verifiedFlags, tftInstance, dialogMessage,
                                drawInstallModal, ensureParentDirs)) {
            secureClient.stop();
            cleanupDir(destFolder);
            return false;
        }

        size_t actualSize = FileSystem::getFileSize(destPath.c_str());
        if (fe.size > 0 && actualSize != fe.size) {
            secureClient.stop();
            cleanupDir(destFolder);
            dialogMessage = "Size mismatch on\n" + fpath;
            return false;
        }

        if (fe.sha256[0] != '\0') {
            String actualHash = CryptoEngine::sha256File(destPath.c_str());
            if (!actualHash.equalsIgnoreCase(fe.sha256)) {
                secureClient.stop();
                cleanupDir(destFolder);
                dialogMessage = "SHA-256 mismatch on\n" + fpath;
                return false;
            }
        }

        verifiedFlags[i] = true;
        baseBytes += fe.size;
        drawInstallModal(String(item.name), i, selectedFileCount, fpath,
                         baseBytes, totalBytes, verifiedFlags, 3);
    }
    secureClient.stop();

    if (useInstallerUI) {
        InstallerUI::autoInstallPath = destFolder;
        lastDrawnState = -1;
        currentState = STATE_INSTALLER;
        storeState = 0;
        return true;
    }

    String pkg = String(item.packageName);
    bool destIsSD = false;
    if (forceMoveToSD && FileSystem::isSDMounted() && FileSystem::exists("/sd/")) {
        destIsSD = true;
    } else if (FileSystem::isSDMounted() && FileSystem::exists(("/sd/apps/" + pkg + "/app.json").c_str())) {
        destIsSD = true;
    } else if (FileSystem::exists(("/local/apps/" + pkg + "/app.json").c_str())) {
        destIsSD = false;
    } else {
        destIsSD = (FileSystem::exists("/local/system/config_install_sd.txt") || FileSystem::exists("/local/config_install_sd.txt")) &&
                   FileSystem::isSDMounted() && FileSystem::exists("/sd/");
    }

    String appsBase = destIsSD ? "/sd/apps/" : "/local/apps/";
    String appDest = appsBase + pkg + "/";
    cleanupDir(appDest);
    FileSystem::mkdir(appsBase.c_str());
    bool copied = FileSystem::copyDirectory(destFolder.c_str(), appDest.c_str(), nullptr);
    cleanupDir(destFolder);
    if (!copied) {
        dialogMessage = "Failed to install\n" + String(item.name);
        return false;
    }
    if (forceMoveToSD && destIsSD) {
        String oldLocal = "/local/apps/" + pkg;
        if (FileSystem::exists(oldLocal.c_str())) {
            cleanupDir(oldLocal);
        }
    }
    item.installed = true;
    item.hasUpdate = false;
    return true;
}

static bool appIsDefaultSD() {
    return FileSystem::exists("/local/system/config_install_sd.txt") || FileSystem::exists("/local/config_install_sd.txt");
}

bool AppStoreUI::checkStorageForApp(int catIdx) {
    if (catIdx < 0 || catIdx >= catalogCount) return false;
    const AppStoreItem& item = catalogApps[catIdx];
    uint32_t totalBytes = item.totalSize > 0 ? item.totalSize : 32768;

    String pkg = String(item.packageName);
    bool sdMounted = FileSystem::isSDMounted() && FileSystem::exists("/sd/");
    bool onSD  = sdMounted && FileSystem::exists(("/sd/apps/" + pkg + "/app.json").c_str());
    bool onLFS = FileSystem::exists(("/local/apps/" + pkg + "/app.json").c_str());

    bool targetSD = false;
    if (item.installed && (onSD || onLFS)) {
        targetSD = onSD;
    } else {
        targetSD = appIsDefaultSD();
    }

    if (targetSD) {
        if (!sdMounted) {
            dialogMessage = "SD Card not mounted!\nCannot install to SD.";
            storeState = 2;
            drawDialog();
            return false;
        }
        uint64_t freeSD = FileSystem::getFreeSpace("/sd");
        uint32_t needSD = totalBytes + 16384;
        if (freeSD < needSD) {
            dialogMessage = "Low SD Storage!\nNeed: " + formatSizeKB(needSD) +
                            "\nSD Free: " + formatSizeKB(freeSD);
            storeState = 2;
            drawDialog();
            return false;
        }
        return true;
    }

    // Target is LittleFS (/local)
    size_t freeLFS = FileSystem::getFreeSpace("/local");
    uint32_t needLFS = sdMounted ? (totalBytes + 12288) : (totalBytes * 2 + 12288);
    if (freeLFS >= needLFS) {
        return true;
    }

    // LFS is low: check if SD card is available and has enough space
    if (sdMounted) {
        uint64_t freeSD = FileSystem::getFreeSpace("/sd");
        uint32_t needSD = totalBytes + 16384;
        if (freeSD >= needSD) {
            storagePromptLine1 = "LFS Free: " + formatSizeKB((uint32_t)freeLFS) + " (Need " + formatSizeKB(needLFS) + ")";
            storagePromptLine2 = "SD Card Free: " + formatSizeKB(freeSD);
            storagePromptQuestion = (item.installed && onLFS) ? "Move & update on SD Card?" : "Install on SD Card instead?";
            pendingStorageAction = 1;
            pendingStorageAppIdx = catIdx;
            storeState = 3;
            drawStoragePrompt();
            return false;
        }
    }

    dialogMessage = "Low LFS Storage!\nNeed: " + formatSizeKB(needLFS) +
                    "\nLFS Free: " + formatSizeKB((uint32_t)freeLFS) +
                    (sdMounted ? "\n(SD also low)" : "\n(No SD Card found)");
    storeState = 2;
    drawDialog();
    return false;
}

bool AppStoreUI::checkStorageForUpdateAll() {
    bool sdMounted = FileSystem::isSDMounted() && FileSystem::exists("/sd/");
    uint32_t sdBytes = 0, lfsBytes = 0, maxSingle = 0;

    for (int i = 0; i < catalogCount; i++) {
        if (!catalogApps[i].hasUpdate) continue;
        uint32_t sz = catalogApps[i].totalSize > 0 ? catalogApps[i].totalSize : 32768;
        if (sz > maxSingle) maxSingle = sz;
        String pkg = String(catalogApps[i].packageName);
        if (sdMounted && FileSystem::exists(("/sd/apps/" + pkg + "/app.json").c_str())) {
            sdBytes += sz;
        } else {
            lfsBytes += sz;
        }
    }

    if (sdBytes > 0) {
        if (!sdMounted || FileSystem::getFreeSpace("/sd") < sdBytes + 16384) {
            dialogMessage = "Low SD Storage!\nNeed: " + formatSizeKB(sdBytes + 16384);
            storeState = 2;
            drawDialog();
            return false;
        }
    }

    if (lfsBytes > 0) {
        size_t freeLFS = FileSystem::getFreeSpace("/local");
        uint32_t needLFS = sdMounted ? (lfsBytes + 12288) : (lfsBytes + maxSingle + 12288);
        if (freeLFS < needLFS) {
            if (sdMounted && FileSystem::getFreeSpace("/sd") >= (sdBytes + lfsBytes + 16384)) {
                storagePromptLine1 = "LFS Free: " + formatSizeKB((uint32_t)freeLFS) + " (Need " + formatSizeKB(needLFS) + ")";
                storagePromptLine2 = "SD Card Free: " + formatSizeKB(FileSystem::getFreeSpace("/sd"));
                storagePromptQuestion = "Move & update on SD Card?";
                pendingStorageAction = 2;
                pendingStorageAppIdx = -1;
                storeState = 3;
                drawStoragePrompt();
                return false;
            }
            dialogMessage = "Low LFS Storage!\nNeed: " + formatSizeKB(needLFS) +
                            "\nLFS Free: " + formatSizeKB((uint32_t)freeLFS);
            storeState = 2;
            drawDialog();
            return false;
        }
    }
    return true;
}

void AppStoreUI::performInstall(int catIdx, bool skipStorageCheck) {
    kryon_notifyLauncherActivity();
    if (!skipStorageCheck && !checkStorageForApp(catIdx)) {
        return;
    }
    selectedFileCount = 0;
    if (!installSingleAppDirect(catIdx, true)) {
        InstallerUI::overrideInstallTarget = 0;
        storeState = 2;
        drawDialog();
    }
    kryon_notifyLauncherActivity();
}

void AppStoreUI::performUpdateAll(bool forceMoveLfsToSd, bool skipStorageCheck) {
    kryon_notifyLauncherActivity();
    int totalUpd = countUpdates();
    if (totalUpd == 0) return;

    if (!skipStorageCheck && !checkStorageForUpdateAll()) {
        return;
    }

    int updated = 0;
    for (int i = 0; i < catalogCount; i++) {
        if (!catalogApps[i].hasUpdate) continue;
        selectedFileCount = 0;
        if (!installSingleAppDirect(i, false, forceMoveLfsToSd)) {
            storeState = 2;
            drawDialog();
            return;
        }
        updated++;
    }

    LauncherUI::requestRescan();
    scanInstalledApps();
    rebuildFilterList();
    kryon_notifyLauncherActivity();
    dialogMessage = "Updated " + String(updated) + " app(s)\nsuccessfully!";
    storeState = 2;
    drawDialog();
}

void AppStoreUI::launchInstalledApp(int catIdx) {
    if (catIdx < 0 || catIdx >= catalogCount) return;
    String pkg = String(catalogApps[catIdx].packageName);
    for (int fsIdx = 0; fsIdx < 2; fsIdx++) {
        if (fsIdx == 0 && !FileSystem::isSDMounted()) continue;
        String base = (fsIdx == 0 ? "/sd/apps/" : "/local/apps/") + pkg + "/";
        String jsonPath = base + "app.json";
        if (!FileSystem::exists(jsonPath.c_str())) continue;

        String jsonStr = FileSystem::readTextFile(jsonPath.c_str());
        String mainEntry = FileSystem::parseJsonValue(jsonStr, "main");
        if (mainEntry.length() == 0) {
            mainEntry = (strcmp(catalogApps[catIdx].runtime, "wamr") == 0) ? "main.wasm" : "main.js";
        }
        String mainPath = base + mainEntry;
        if (FileSystem::exists(mainPath.c_str())) {
            lastDrawnState = -1;
            tftInstance->resetViewport();
            tftInstance->setSwapBytes(false);
            tftInstance->fillScreen(TFT_BLACK);
            tftInstance->setTextDatum(TL_DATUM);
            tftInstance->setTextSize(1);
            HarixKernel::runFile(mainPath.c_str());
            tftInstance->resetViewport();
            tftInstance->setSwapBytes(false);
            tftInstance->setTextDatum(TL_DATUM);
            tftInstance->setTextSize(1);
            draw();
            return;
        }
    }
}

void AppStoreUI::uninstallApp(int catIdx) {
    if (catIdx < 0 || catIdx >= catalogCount) return;
    String pkg = String(catalogApps[catIdx].packageName);
    for (int fsIdx = 0; fsIdx < 2; fsIdx++) {
        if (fsIdx == 0 && !FileSystem::isSDMounted()) continue;
        String dir = (fsIdx == 0 ? "/sd/apps/" : "/local/apps/") + pkg;
        if (FileSystem::exists(dir.c_str())) {
            cleanupDir(dir);
        }
    }
    LauncherUI::requestRescan();
    catalogApps[catIdx].installed = false;
    catalogApps[catIdx].installedVersion[0] = '\0';
    catalogApps[catIdx].hasUpdate = false;
    rebuildFilterList();
}

// ============================================================
// Touch & Key Input
// ============================================================
static int  s_touchStartX = -1;
static int  s_touchStartY = -1;
static int  s_touchStartScroll = 0;
static bool s_isDragging = false;
static bool s_draggingScrollbar = false;

void AppStoreUI::handleTouch(uint16_t x, uint16_t y) {
    if (!tftInstance) return;
    int16_t sw = tftInstance->width();
    int16_t sh = tftInstance->height();
    s_touchStartX = -1;
    s_touchStartY = -1;
    s_isDragging = false;
    s_draggingScrollbar = false;

    if (storeState == 0) {
        if (y < 27) {
            if (x < 52) {
                lastDrawnState = -1;
                currentState = STATE_LAUNCHER;
                lastState = -1;
                return;
            }
            if (x >= sw - 56 && x < sw - 28) {
                searchQuery = MyKeyboard::getString(searchQuery, "Search Kryon Store", 24);
                lastDrawnState = -1;
                rebuildFilterList();
                drawBrowse();
                return;
            }
            if (x >= sw - 28) {
                lastDrawnState = -1;
                catalogLoaded = false;
                draw();
                return;
            }
            return;
        }

        if (y >= 28 && y < 48) {
            int updCnt = countUpdates();
            if (activeTab == 1 && updCnt > 0 && x >= sw - 100) {
                performUpdateAll();
                return;
            }
            const char* rtLabels[3] = { "All", "WAMR", "JS" };
            int rx = 6;
            for (int r = 0; r < 3; r++) {
                int pw = tftInstance->textWidth(rtLabels[r], 1) + 14;
                if (x >= rx && x <= rx + pw) {
                    runtimeFilter = r;
                    rebuildFilterList();
                    drawBrowse();
                    return;
                }
                rx += pw + 5;
            }
            return;
        }

        if (y >= 48 && y < 70) {
            if (x >= sw - 22) {
                catPillOffset = (catPillOffset + 1 < allCategoryCount) ? (catPillOffset + 1) : 0;
                drawBrowse();
                return;
            }
            int cx = 6;
            int maxCatX = sw - 24;
            if (x >= cx && x <= cx + 30) {
                categoryFilter = 0;
                rebuildFilterList();
                drawBrowse();
                return;
            }
            cx += 34;
            for (int i = catPillOffset; i < allCategoryCount; i++) {
                int pw = tftInstance->textWidth(allCategories[i].c_str(), 1) + 10;
                if (cx + pw > maxCatX) break;
                if (x >= cx && x <= cx + pw) {
                    categoryFilter = i + 1;
                    rebuildFilterList();
                    drawBrowse();
                    return;
                }
                cx += pw + 4;
            }
            return;
        }

        if (y >= sh - 28) {
            int tabW = sw / 3;
            int t = min(2, (int)x / max(1, tabW));
            if (activeTab != t) {
                activeTab = t;
                selectedIndex = 0;
                scrollOffset = 0;
                rebuildFilterList();
                drawBrowse();
            }
            return;
        }

        int listTop = 71;
        int listBot = sh - 29;
        int rowH = 38;
        int rowsPerPage = max(1, (listBot - listTop) / rowH);

        // Scrollbar track touch-down
        if (filteredCount > rowsPerPage && x >= sw - 24 && y >= listTop && y < listBot) {
            s_draggingScrollbar = true;
            int sbH = max(1, (listBot - listTop) - 4);
            int maxOff = max(1, filteredCount - rowsPerPage);
            int relY = max(0, min(sbH, (int)y - (listTop + 2)));
            int newOff = (relY * maxOff + sbH / 2) / sbH;
            if (newOff > maxOff) newOff = maxOff;
            if (newOff != scrollOffset) {
                scrollOffset = newOff;
                selectedIndex = scrollOffset;
                drawBrowse();
            }
            return;
        }

        // Record touch-down in app list; wait for release (if not dragged) before opening
        if (y >= listTop && y < listBot) {
            s_touchStartX = (int)x;
            s_touchStartY = (int)y;
            s_touchStartScroll = scrollOffset;
            s_isDragging = false;
        }
    } else if (storeState == 1) {
        if (y < 27) {
            if (x < 70) {
                storeState = 0;
                drawBrowse();
            } else if (x >= sw - 70 && selectedAppIdx >= 0 && catalogApps[selectedAppIdx].installed) {
                uninstallApp(selectedAppIdx);
                storeState = 0;
                drawBrowse();
            }
            return;
        }
        if (y >= 74 && y <= 102) {
            const AppStoreItem& item = catalogApps[selectedAppIdx];
            if (item.installed && !item.hasUpdate) {
                launchInstalledApp(selectedAppIdx);
            } else {
                performInstall(selectedAppIdx);
            }
            return;
        }
        if (y > 102) {
            s_touchStartX = (int)x;
            s_touchStartY = (int)y;
            s_touchStartScroll = detailScroll;
            s_isDragging = false;
            if (x >= sw - 24) s_draggingScrollbar = true;
        }
    } else if (storeState == 2) {
        int okY = sh - 42;
        if (x >= sw / 2 - 48 && x <= sw / 2 + 48 && y >= okY - 6 && y <= okY + 32) {
            lastDrawnState = -1;
            if (!catalogLoaded) {
                currentState = STATE_LAUNCHER;
                lastState = -1;
            } else {
                storeState = 0;
                drawBrowse();
            }
        }
    } else if (storeState == 3) {
        int btnY = sh - 76;
        int btnW = (sw - 68) / 2;
        if (y >= btnY - 6 && y <= btnY + 34) {
            if (x >= 20 && x <= 28 + btnW) { // Yes (SD)
                int act = pendingStorageAction;
                int appI = pendingStorageAppIdx;
                pendingStorageAction = 0;
                pendingStorageAppIdx = -1;
                if (act == 1 && appI >= 0) {
                    InstallerUI::overrideInstallTarget = 1;
                    performInstall(appI, true);
                } else if (act == 2) {
                    performUpdateAll(true, true);
                }
            } else if (x >= sw - 28 - btnW && x <= sw - 20) { // No
                pendingStorageAction = 0;
                pendingStorageAppIdx = -1;
                lastDrawnState = -1;
                storeState = 0;
                drawBrowse();
            }
        }
    }
}

void AppStoreUI::handleTouchMove(uint16_t x, uint16_t y) {
    if (!tftInstance) return;
    int16_t sw = tftInstance->width();
    int16_t sh = tftInstance->height();

    if (storeState == 0) {
        int listTop = 71;
        int listBot = sh - 29;
        int rowH = 38;
        int rowsPerPage = max(1, (listBot - listTop) / rowH);
        if (filteredCount <= rowsPerPage) return;
        int maxOff = max(1, filteredCount - rowsPerPage);

        if (s_draggingScrollbar) {
            int sbH = max(1, (listBot - listTop) - 4);
            int relY = max(0, min(sbH, (int)y - (listTop + 2)));
            int newOff = (relY * maxOff + sbH / 2) / sbH;
            if (newOff > maxOff) newOff = maxOff;
            if (newOff != scrollOffset) {
                scrollOffset = newOff;
                selectedIndex = scrollOffset;
                drawBrowse();
            }
        } else if (s_touchStartY >= listTop && s_touchStartY < listBot) {
            int dy = (int)y - s_touchStartY;
            if (abs(dy) >= 8) s_isDragging = true;
            if (s_isDragging) {
                int newOff = s_touchStartScroll - (dy / 24);
                if (newOff < 0) newOff = 0;
                if (newOff > maxOff) newOff = maxOff;
                if (newOff != scrollOffset) {
                    scrollOffset = newOff;
                    selectedIndex = scrollOffset;
                    drawBrowse();
                }
            }
        }
    } else if (storeState == 1 && s_touchStartY > 102) {
        int dy = (int)y - s_touchStartY;
        if (s_draggingScrollbar) {
            int sbH = max(1, (sh - 6) - 106);
            int relY = max(0, min(sbH, (int)y - 106));
            int newScr = (relY * 12) / sbH;
            if (newScr != detailScroll) {
                detailScroll = newScr;
                drawDetail();
            }
        } else {
            if (abs(dy) >= 8) s_isDragging = true;
            if (s_isDragging) {
                int newScr = max(0, s_touchStartScroll - (dy / 14));
                if (newScr != detailScroll) {
                    detailScroll = newScr;
                    drawDetail();
                }
            }
        }
    }
    (void)x;
}

void AppStoreUI::handleTouchRelease() {
    if (!tftInstance) return;
    int16_t sw = tftInstance->width();
    int16_t sh = tftInstance->height();

    if (storeState == 0 && !s_isDragging && !s_draggingScrollbar &&
        s_touchStartY >= 71 && s_touchStartY < sh - 29) {
        int listTop = 71;
        int rowH = 38;
        int relRow = (s_touchStartY - listTop) / rowH;
        int fIdx = scrollOffset + relRow;
        if (fIdx >= 0 && fIdx < filteredCount) {
            selectedIndex = fIdx;
            int catIdx = filteredIndices[fIdx];
            if (s_touchStartX >= sw - 74) {
                const AppStoreItem& item = catalogApps[catIdx];
                if (item.installed && !item.hasUpdate) {
                    launchInstalledApp(catIdx);
                } else {
                    performInstall(catIdx);
                }
            } else {
                selectedAppIdx = catIdx;
                detailScroll = 0;
                loadAppDetails(catIdx);
                storeState = 1;
                drawDetail();
            }
        }
    } else if (storeState == 1 && !s_isDragging && !s_draggingScrollbar && s_touchStartY > 102) {
        if (s_touchStartY > (sh + 102) / 2) detailScroll++;
        else if (detailScroll > 0) detailScroll--;
        drawDetail();
    }

    s_touchStartX = -1;
    s_touchStartY = -1;
    s_isDragging = false;
    s_draggingScrollbar = false;
}

void AppStoreUI::handleKey(uint8_t bk) {
    if (storeState == 0) {
        int sh = tftInstance ? tftInstance->height() : 240;
        int rowsPerPage = max(1, ((sh - 29) - 71) / 38);

        if (bk == BOARD_KEY_UP) {
            if (selectedIndex > 0) {
                selectedIndex--;
                if (selectedIndex < scrollOffset) scrollOffset--;
                drawBrowse();
            }
        } else if (bk == BOARD_KEY_DOWN) {
            if (selectedIndex + 1 < filteredCount) {
                selectedIndex++;
                if (selectedIndex >= scrollOffset + rowsPerPage) scrollOffset = selectedIndex - (rowsPerPage - 1);
                drawBrowse();
            }
        } else if (bk == BOARD_KEY_LEFT) {
            runtimeFilter = (runtimeFilter + 2) % 3;
            rebuildFilterList();
            drawBrowse();
        } else if (bk == BOARD_KEY_RIGHT) {
            runtimeFilter = (runtimeFilter + 1) % 3;
            rebuildFilterList();
            drawBrowse();
        } else if (bk == BOARD_KEY_ENTER) {
            if (selectedIndex >= 0 && selectedIndex < filteredCount) {
                selectedAppIdx = filteredIndices[selectedIndex];
                detailScroll = 0;
                loadAppDetails(selectedAppIdx);
                storeState = 1;
                drawDetail();
            }
        } else if (bk == BOARD_KEY_ESC || bk == BOARD_KEY_BACK || bk == BOARD_KEY_DEL) {
            lastDrawnState = -1;
            currentState = STATE_LAUNCHER;
            lastState = -1;
        }
    } else if (storeState == 1) {
        if (bk == BOARD_KEY_UP && detailScroll > 0) {
            detailScroll--;
            drawDetail();
        } else if (bk == BOARD_KEY_DOWN) {
            detailScroll++;
            drawDetail();
        } else if (bk == BOARD_KEY_ENTER) {
            const AppStoreItem& item = catalogApps[selectedAppIdx];
            if (item.installed && !item.hasUpdate) launchInstalledApp(selectedAppIdx);
            else performInstall(selectedAppIdx);
        } else if (bk == BOARD_KEY_ESC || bk == BOARD_KEY_BACK || bk == BOARD_KEY_DEL) {
            storeState = 0;
            drawBrowse();
        }
    } else if (storeState == 2) {
        if (bk == BOARD_KEY_ENTER || bk == BOARD_KEY_ESC || bk == BOARD_KEY_BACK) {
            lastDrawnState = -1;
            if (!catalogLoaded) {
                currentState = STATE_LAUNCHER;
                lastState = -1;
            } else {
                storeState = 0;
                drawBrowse();
            }
        }
    } else if (storeState == 3) {
        if (bk == BOARD_KEY_ENTER) {
            int act = pendingStorageAction;
            int appI = pendingStorageAppIdx;
            pendingStorageAction = 0;
            pendingStorageAppIdx = -1;
            if (act == 1 && appI >= 0) {
                InstallerUI::overrideInstallTarget = 1;
                performInstall(appI, true);
            } else if (act == 2) {
                performUpdateAll(true, true);
            }
        } else if (bk == BOARD_KEY_ESC || bk == BOARD_KEY_BACK || bk == BOARD_KEY_DEL) {
            pendingStorageAction = 0;
            pendingStorageAppIdx = -1;
            lastDrawnState = -1;
            storeState = 0;
            drawBrowse();
        }
    }
}
