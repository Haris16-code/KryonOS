#include "KryonCloudManager.h"
#include "../../WiFiManager.h"
#include "../../../FileSystem/FileSystem.h"
#include "../Network/TLSHelper.h"
#include "../../../Hal/Crypto/CryptoEngine.h"
#include <esp_random.h>
#include <esp_task_wdt.h>
#include "mbedtls/sha256.h"

const char* KryonCloudManager::BASE_URL = "https://kryonos.harislab.tech";
Preferences KryonCloudManager::prefs;
bool KryonCloudManager::pairedCache = false;
String KryonCloudManager::cachedToken = "";
String KryonCloudManager::cachedUserName = "";
String KryonCloudManager::cachedBeamHandle = "";
String KryonCloudManager::cachedAccountEmail = "";
String KryonCloudManager::cachedDeviceId = "";
String KryonCloudManager::cachedDeviceName = "";
String KryonCloudManager::cachedUserId = "";
CloudLimits KryonCloudManager::cachedLimits;
CloudBanStatus KryonCloudManager::cachedBanStatus;
String KryonCloudManager::lastInboxEtag = "";
unsigned long KryonCloudManager::lastTelemetryPingTime = 0;
bool KryonCloudManager::bootPingSent = false;

const CloudBanStatus& KryonCloudManager::getBanStatus() {
    return cachedBanStatus;
}

const char* KryonCloudManager::getBaseUrl() {
    return BASE_URL;
}

void KryonCloudManager::init() {
    loadCredentialsFromNVS();
    Serial.printf("[KryonCloud] Initialized. Paired: %s (User: %s, Handle: %s)\n",
                  pairedCache ? "YES" : "NO",
                  cachedUserName.c_str(),
                  cachedBeamHandle.c_str());
}

bool KryonCloudManager::isConnected() {
    return WiFi.status() == WL_CONNECTED;
}

void KryonCloudManager::loadCredentialsFromNVS() {
    prefs.begin("kryon_auth", true); // Read-only open
    cachedToken = prefs.getString("token", "");
    cachedUserName = prefs.getString("userName", "");
    cachedBeamHandle = prefs.getString("beamHandle", "");
    cachedAccountEmail = prefs.getString("email", "");
    cachedDeviceId = prefs.getString("deviceId", "");
    cachedDeviceName = prefs.getString("deviceName", "");
    cachedUserId = prefs.getString("userId", "");
    prefs.end();

    pairedCache = (cachedToken.length() > 0);
}

bool KryonCloudManager::isPaired() {
    return pairedCache && (cachedToken.length() > 0);
}

String KryonCloudManager::getAuthToken() {
    return cachedToken;
}

String KryonCloudManager::getUserName() {
    return cachedUserName;
}

String KryonCloudManager::getBeamHandle() {
    return cachedBeamHandle;
}

String KryonCloudManager::getAccountEmail() {
    return cachedAccountEmail;
}

String KryonCloudManager::getDeviceId() {
    return cachedDeviceId;
}

String KryonCloudManager::getDeviceName() {
    return cachedDeviceName;
}

String KryonCloudManager::getUserId() {
    return cachedUserId;
}

const CloudLimits& KryonCloudManager::getLimits() {
    return cachedLimits;
}

void KryonCloudManager::saveCredentials(const String& token, const String& userName, 
                                        const String& beamHandle, const String& email, 
                                        const String& deviceId, const String& deviceName, 
                                        const String& userId) {
    // Update in-memory cache
    cachedToken = token;
    cachedUserName = userName;
    cachedBeamHandle = beamHandle;
    cachedAccountEmail = email;
    cachedDeviceId = deviceId;
    cachedDeviceName = deviceName;
    cachedUserId = userId;
    pairedCache = (token.length() > 0);

    // Commit strictly to NVS on state transition only (wear-leveling safe)
    prefs.begin("kryon_auth", false); // Read-write open
    prefs.putString("token", token);
    prefs.putString("userName", userName);
    prefs.putString("beamHandle", beamHandle);
    prefs.putString("email", email);
    prefs.putString("deviceId", deviceId);
    prefs.putString("deviceName", deviceName);
    prefs.putString("userId", userId);
    prefs.end();

    Serial.printf("[KryonCloud] NVS credentials saved for %s (%s)\n", userName.c_str(), beamHandle.c_str());
}

void KryonCloudManager::unpair() {
    cachedToken = "";
    cachedUserName = "";
    cachedBeamHandle = "";
    cachedAccountEmail = "";
    cachedDeviceId = "";
    cachedDeviceName = "";
    cachedUserId = "";
    pairedCache = false;
    lastInboxEtag = "";

    // Clear NVS partition on explicit unpair
    prefs.begin("kryon_auth", false);
    prefs.clear();
    prefs.end();

    Serial.println("[KryonCloud] Device successfully unpaired. NVS cleared.");
}

// ============================================================================
// HARDWARE TELEMETRY & HEARTBEAT (PAIRED ONLY - NO ZERO-AUTH BEACONS)
// ============================================================================
bool KryonCloudManager::sendTelemetryPing() {
    if (!isConnected() || !isPaired()) return false;
    return syncHeartbeat();
}

bool KryonCloudManager::sendBootTelemetry() {
    if (!isConnected() || !isPaired()) return false;
    return syncHeartbeat();
}

bool KryonCloudManager::syncAllFreshData() {
    if (!isConnected()) return false;
    if (isPaired()) {
        syncHeartbeat();
        fetchAccountLimits();
        CloudBanStatus ban;
        checkBanStatus(ban);
        return true;
    }
    return false;
}

// ============================================================================
// REVERSE LONG-POLLING PAIRING WIZARD
// ============================================================================
bool KryonCloudManager::initPairingSession(String& outPairingCode, String& outPairingId, 
                                          String& outChallenge, int& outExpiresIn) {
    if (!isConnected()) return false;

    String url = String(BASE_URL) + "/api/devices/pair/init";
    WiFiClientSecure client;
    TLSHelper::configureTLS(client, url);

    HTTPClient http;
    http.begin(client, url);
    http.addHeader("Content-Type", "application/json");
    http.setTimeout(10000);

    String formattedVer = String(KRYONOS_VERSION);
    if (!formattedVer.startsWith("v") && !formattedVer.startsWith("V")) {
        formattedVer = "v" + formattedVer;
    }

    JsonDocument doc;
    JsonObject specs = doc["specs"].to<JsonObject>();
    specs["chipModel"] = ESP.getChipModel();
    specs["chipRevision"] = String(ESP.getChipRevision());
    specs["ramKb"] = ESP.getHeapSize() / 1024;
    specs["flashMb"] = (ESP.getFlashChipSize() / (1024 * 1024));
    specs["firmwareVersion"] = formattedVer;
    specs["osVersion"] = formattedVer;
    specs["deviceName"] = "KryonOS ESP32";

    String requestBody;
    serializeJson(doc, requestBody);

    vTaskDelay(pdMS_TO_TICKS(1));
    int httpCode = http.POST(requestBody);

    if (httpCode == 200) {
        String resp = http.getString();
        JsonDocument respDoc;
        DeserializationError err = deserializeJson(respDoc, resp);
        if (!err && respDoc["success"].as<bool>()) {
            outPairingCode = respDoc["pairingCode"].as<String>();
            outPairingId = respDoc["pairingId"].as<String>();
            outChallenge = respDoc["deviceChallenge"].as<String>();
            outExpiresIn = respDoc["expiresIn"] | 1200;
            http.end();
            return true;
        }
    } else {
        Serial.printf("[KryonCloud] Pair init failed: HTTP %d\n", httpCode);
    }

    http.end();
    return false;
}

bool KryonCloudManager::pollPairingWait(const String& pairingCode, unsigned long timeoutMs) {
    if (!isConnected() || pairingCode.length() == 0) return false;

    String url = String(BASE_URL) + "/api/devices/pair/wait?code=" + pairingCode;
    WiFiClientSecure client;
    TLSHelper::configureTLS(client, url);

    HTTPClient http;
    http.begin(client, url);
    http.addHeader("Accept", "application/json");
    http.setTimeout(timeoutMs);

    vTaskDelay(pdMS_TO_TICKS(1)); // TWDT yield
    int httpCode = http.GET();

    if (httpCode == 200) {
        String resp = http.getString();
        JsonDocument doc;
        DeserializationError err = deserializeJson(doc, resp);
        if (!err) {
            String status = doc["status"].as<String>();
            if (status == "success" || status == "PAIRING_COMPLETE" || doc["success"].as<bool>()) {
                String token = doc["token"] | doc["deviceCredential"] | "";
                String userName = doc["userName"] | "Kryon User";
                String beamHandle = doc["beamHandle"] | "@kryon-node";
                String email = doc["accountEmail"] | "";
                String devId = doc["deviceId"] | "";
                String devName = doc["deviceName"] | "ESP32 Device";
                String userId = doc["userId"] | "";

                if (token.length() > 0) {
                    saveCredentials(token, userName, beamHandle, email, devId, devName, userId);
                    http.end();
                    return true;
                }
            } else if (doc["timeout"].as<bool>()) {
                // Cycle timeout, still waiting
                http.end();
                return false;
            }
        }
    }

    http.end();
    return false;
}

// ============================================================================
// ACCOUNT LIMITS & TELEMETRY SYNC
// ============================================================================
bool KryonCloudManager::syncHeartbeat() {
    if (!isPaired() || !isConnected()) return false;

    String url = String(BASE_URL) + "/api/devices/sync";
    WiFiClientSecure client;
    TLSHelper::configureTLS(client, url);

    HTTPClient http;
    http.begin(client, url);
    http.addHeader("Content-Type", "application/json");
    http.addHeader("X-Device-Credential", cachedToken);
    http.setTimeout(8000);

    String formattedVer = String(KRYONOS_VERSION);
    if (!formattedVer.startsWith("v") && !formattedVer.startsWith("V")) {
        formattedVer = "v" + formattedVer;
    }

    JsonDocument doc;
    doc["freeHeapBytes"] = ESP.getFreeHeap();
    doc["ramTotalKb"] = ESP.getHeapSize() / 1024;
    doc["firmwareVersion"] = formattedVer;
    doc["osVersion"] = formattedVer;

    String requestBody;
    serializeJson(doc, requestBody);

    vTaskDelay(pdMS_TO_TICKS(1));
    int httpCode = http.POST(requestBody);

    if (httpCode == 200) {
        String resp = http.getString();
        JsonDocument respDoc;
        DeserializationError err = deserializeJson(respDoc, resp);
        if (!err && respDoc["success"].as<bool>()) {
            if (respDoc["isBanned"] == true || respDoc["banned"] == true) {
                cachedBanStatus.isBanned = true;
                cachedBanStatus.banReason = respDoc["banReason"] | (respDoc["reason"] | "Suspended");
            }
            JsonObject limits = respDoc["cloudLimits"].as<JsonObject>();
            if (!limits.isNull()) {
                cachedLimits.dailyAiUsed = limits["dailyAiUsed"] | 0;
                cachedLimits.dailyAiLimit = limits["dailyAiLimit"] | 100;
                cachedLimits.dailyAiRemaining = limits["dailyAiRemaining"] | 100;
                cachedLimits.storageUsedBytes = limits["storageUsedBytes"] | 0;
                cachedLimits.storageQuotaMb = limits["storageQuotaMb"] | 50;
                cachedLimits.isAiExhausted = (cachedLimits.dailyAiRemaining <= 0);
            }
            http.end();
            return true;
        }
    } else if (httpCode == 403 || httpCode == 401) {
        String resp = http.getString();
        JsonDocument respDoc;
        if (!deserializeJson(respDoc, resp)) {
            cachedBanStatus.isBanned = true;
            cachedBanStatus.accountBanned = respDoc["accountBanned"] | (respDoc["scope"] == "account");
            cachedBanStatus.deviceBanned = respDoc["deviceBanned"] | (!cachedBanStatus.accountBanned);
            cachedBanStatus.banReason = respDoc["banReason"] | (respDoc["reason"] | (respDoc["message"] | "Device or Account Suspended (HTTP 403)"));
        } else {
            cachedBanStatus.isBanned = true;
            cachedBanStatus.deviceBanned = true;
            cachedBanStatus.banReason = "Suspended by Server (HTTP 403)";
        }
    }

    http.end();
    return false;
}

bool KryonCloudManager::fetchAccountLimits() {
    if (!isPaired() || !isConnected()) return false;

    String url = String(BASE_URL) + "/api/account/limits";
    WiFiClientSecure client;
    TLSHelper::configureTLS(client, url);

    HTTPClient http;
    http.begin(client, url);
    http.addHeader("X-Device-Credential", cachedToken);
    http.addHeader("Authorization", "Bearer " + cachedToken);
    http.setTimeout(8000);

    vTaskDelay(pdMS_TO_TICKS(1));
    int httpCode = http.GET();

    if (httpCode == 200) {
        String resp = http.getString();
        JsonDocument doc;
        DeserializationError err = deserializeJson(doc, resp);
        if (!err && doc["success"].as<bool>()) {
            if (doc["isBanned"] == true || doc["banned"] == true) {
                cachedBanStatus.isBanned = true;
                cachedBanStatus.banReason = doc["banReason"] | (doc["reason"] | "Suspended");
            }
            JsonObject st = doc["storage"].as<JsonObject>();
            if (!st.isNull()) {
                cachedLimits.storageUsedBytes = st["usedBytes"] | 0;
                cachedLimits.storageQuotaMb = st["quotaMb"] | 50;
                cachedLimits.storageQuotaBytes = st["quotaBytes"] | 52428800;
                cachedLimits.storageRemainingBytes = st["remainingBytes"] | 52428800;
                cachedLimits.isStorageFull = st["isFull"] | false;
            }
            JsonObject ai = doc["ai"].as<JsonObject>();
            if (!ai.isNull()) {
                cachedLimits.dailyAiUsed = ai["usedToday"] | 0;
                cachedLimits.dailyAiLimit = ai["dailyLimit"] | 100;
                cachedLimits.dailyAiRemaining = ai["remainingToday"] | 100;
                cachedLimits.isAiExhausted = ai["isExhausted"] | false;
            }
            http.end();
            return true;
        }
    } else if (httpCode == 403 || httpCode == 401) {
        String resp = http.getString();
        JsonDocument doc;
        if (!deserializeJson(doc, resp)) {
            cachedBanStatus.isBanned = true;
            cachedBanStatus.accountBanned = doc["accountBanned"] | (doc["scope"] == "account");
            cachedBanStatus.deviceBanned = doc["deviceBanned"] | (!cachedBanStatus.accountBanned);
            cachedBanStatus.banReason = doc["banReason"] | (doc["reason"] | (doc["message"] | "Device or Account Suspended (HTTP 403)"));
        } else {
            cachedBanStatus.isBanned = true;
            cachedBanStatus.deviceBanned = true;
            cachedBanStatus.banReason = "Suspended by Server (HTTP 403)";
        }
    }

    http.end();
    return false;
}

// ============================================================================
// CLOUD STORAGE FILE OPERATIONS
// ============================================================================
bool KryonCloudManager::fetchStorageManifest(std::vector<CloudFileItem>& sharedFiles, 
                                            std::vector<CloudFileItem>& deviceFiles) {
    if (!isPaired() || !isConnected()) return false;

    sharedFiles.clear();
    deviceFiles.clear();

    String url = String(BASE_URL) + "/api/services/storage/manifest";
    WiFiClientSecure client;
    TLSHelper::configureTLS(client, url);

    HTTPClient http;
    http.begin(client, url);
    http.addHeader("X-Device-Credential", cachedToken);
    http.setTimeout(10000);

    vTaskDelay(pdMS_TO_TICKS(1));
    int httpCode = http.GET();

    if (httpCode == 200) {
        String resp = http.getString();
        JsonDocument doc;
        DeserializationError err = deserializeJson(doc, resp);
        if (!err && doc["success"].as<bool>()) {
            // Parse shared files
            JsonArray sharedArr = doc["shared"].as<JsonArray>();
            for (JsonObject obj : sharedArr) {
                CloudFileItem item;
                item.id = obj["id"].as<String>();
                item.filename = obj["filename"].as<String>();
                item.fileSize = obj["fileSize"] | 0;
                item.mimeType = obj["mimeType"].as<String>();
                item.path = obj["path"].as<String>();
                item.scope = "shared";
                item.sha256 = obj["sha256"].as<String>();
                item.downloadUrl = obj["downloadUrl"].as<String>();
                item.updatedAt = obj["updatedAt"].as<String>();
                sharedFiles.push_back(item);
            }

            // Parse device files
            JsonArray devArr = doc["devices"].as<JsonArray>();
            for (JsonObject obj : devArr) {
                CloudFileItem item;
                item.id = obj["id"].as<String>();
                item.filename = obj["filename"].as<String>();
                item.fileSize = obj["fileSize"] | 0;
                item.mimeType = obj["mimeType"].as<String>();
                item.path = obj["path"].as<String>();
                item.scope = "device";
                item.sha256 = obj["sha256"].as<String>();
                item.downloadUrl = obj["downloadUrl"].as<String>();
                item.updatedAt = obj["updatedAt"].as<String>();
                deviceFiles.push_back(item);
            }

            http.end();
            return true;
        }
    }

    http.end();
    return false;
}

bool KryonCloudManager::downloadCloudFile(const String& remotePath, const String& localPath,
                                          const String& scope, CloudUploadProgressCb progress) {
    if (!isPaired() || !isConnected()) return false;

    String url;
    if (remotePath.startsWith("http://") || remotePath.startsWith("https://")) {
        url = remotePath;
    } else if (remotePath.startsWith("/api/")) {
        url = String(BASE_URL) + remotePath;
    } else {
        String cleanSubpath = remotePath;
        if (cleanSubpath.startsWith("/")) cleanSubpath = cleanSubpath.substring(1);
        if (cleanSubpath.startsWith("shared/")) cleanSubpath = cleanSubpath.substring(7);
        if (cleanSubpath.startsWith("device/")) cleanSubpath = cleanSubpath.substring(7);
        url = String(BASE_URL) + "/api/services/storage/" + scope + "/" + cleanSubpath;
    }

    WiFiClientSecure client;
    TLSHelper::configureTLS(client, url);

    HTTPClient http;
    http.begin(client, url);
    http.addHeader("X-Device-Credential", cachedToken);
    
    const char* headerKeys[] = {"X-Checksum-SHA256", "Content-Length"};
    http.collectHeaders(headerKeys, 2);
    http.setTimeout(30000);

    vTaskDelay(pdMS_TO_TICKS(1));
    int httpCode = http.GET();

    if (httpCode != 200) {
        Serial.printf("[KryonCloud] Download failed: HTTP %d (%s)\n", httpCode, url.c_str());
        http.end();
        return false;
    }

    String expectedSha = http.header("X-Checksum-SHA256");
    int hdrLen = http.getSize();
    if (hdrLen <= 0) {
        String cl = http.header("Content-Length");
        if (cl.length() > 0) hdrLen = cl.toInt();
    }
    size_t expectedTotal = (hdrLen > 0) ? (size_t)hdrLen : 0;
    String tmpPath = localPath + ".tmp";

    File tmpFile = FileSystem::openFile(tmpPath.c_str(), FILE_WRITE);
    if (!tmpFile) {
        Serial.println("[KryonCloud] Failed to create temp file");
        http.end();
        return false;
    }

    mbedtls_sha256_context sha_ctx;
    mbedtls_sha256_init(&sha_ctx);
    mbedtls_sha256_starts(&sha_ctx, 0);

    WiFiClient* stream = http.getStreamPtr();
    uint8_t buffer[2048];
    size_t totalBytes = 0;
    size_t lastReported = 0;
    unsigned long lastReadTime = millis();
    if (progress) progress(0, expectedTotal);

    while (http.connected() || stream->available()) {
        size_t availableBytes = stream->available();
        if (availableBytes > 0) {
            size_t readSize = (availableBytes > sizeof(buffer)) ? sizeof(buffer) : availableBytes;
            int bytesRead = stream->readBytes(buffer, readSize);
            if (bytesRead > 0) {
                tmpFile.write(buffer, bytesRead);
                mbedtls_sha256_update(&sha_ctx, buffer, bytesRead);
                totalBytes += (size_t)bytesRead;
                lastReadTime = millis();
                if (progress && (totalBytes - lastReported >= 4096 || (expectedTotal > 0 && totalBytes >= expectedTotal))) {
                    lastReported = totalBytes;
                    progress(totalBytes, expectedTotal);
                }
                esp_task_wdt_reset();
            }
        } else {
            if (expectedTotal > 0 && totalBytes >= expectedTotal) break;
            if (millis() - lastReadTime > 15000) {
                Serial.println("[KryonCloud] Stream stall timeout");
                break;
            }
            vTaskDelay(pdMS_TO_TICKS(1)); // TWDT yield
        }
    }
    if (progress) progress(totalBytes, expectedTotal > 0 ? expectedTotal : totalBytes);

    tmpFile.close();
    http.end();

    unsigned char sha256Output[32];
    mbedtls_sha256_finish(&sha_ctx, sha256Output);
    mbedtls_sha256_free(&sha_ctx);

    char computedHex[65];
    for (int i = 0; i < 32; i++) {
        sprintf(&computedHex[i * 2], "%02x", sha256Output[i]);
    }
    computedHex[64] = '\0';

    // Verify Checksum & commit atomically
    if (expectedSha.length() == 0 || expectedSha.equalsIgnoreCase(computedHex)) {
        FileSystem::deleteFile(localPath.c_str());
        FileSystem::renameFile(tmpPath.c_str(), localPath.c_str());
        Serial.printf("[KryonCloud] Downloaded %s (%d bytes, SHA OK)\n", localPath.c_str(), totalBytes);
        return true;
    } else {
        FileSystem::deleteFile(tmpPath.c_str());
        Serial.printf("[KryonCloud] Checksum mismatch on %s\n", localPath.c_str());
        return false;
    }
}

namespace {
class ProgressStream : public Stream {
public:
    ProgressStream(Stream& inner, size_t total, CloudUploadProgressCb cb)
        : _inner(inner), _total(total), _sent(0), _lastReported(0), _cb(cb) {}

    int available() override { return _inner.available(); }
    int read() override {
        int b = _inner.read();
        if (b >= 0) advance(1);
        return b;
    }
    int peek() override { return _inner.peek(); }
    size_t readBytes(char* buffer, size_t length) override {
        size_t n = _inner.readBytes(buffer, length);
        if (n > 0) advance(n);
        return n;
    }
    size_t write(uint8_t) override { return 0; }

private:
    Stream& _inner;
    size_t _total;
    size_t _sent;
    size_t _lastReported;
    CloudUploadProgressCb _cb;

    void advance(size_t n) {
        _sent += n;
        if (_cb && (_sent - _lastReported >= 4096 || _sent >= _total)) {
            _lastReported = _sent;
            _cb(_sent, _total);
        }
        esp_task_wdt_reset();
    }
};

class MemoryStream : public Stream {
public:
    MemoryStream(const uint8_t* data, size_t len) : _data(data), _len(len), _pos(0) {}
    int available() override { return (_pos < _len) ? (int)(_len - _pos) : 0; }
    int read() override { return (_pos < _len) ? (int)_data[_pos++] : -1; }
    int peek() override { return (_pos < _len) ? (int)_data[_pos] : -1; }
    size_t readBytes(char* buffer, size_t length) override {
        size_t rem = (_pos < _len) ? (_len - _pos) : 0;
        size_t toCopy = (length < rem) ? length : rem;
        if (toCopy > 0) {
            memcpy(buffer, _data + _pos, toCopy);
            _pos += toCopy;
        }
        return toCopy;
    }
    size_t write(uint8_t) override { return 0; }

private:
    const uint8_t* _data;
    size_t _len;
    size_t _pos;
};
} // namespace

bool KryonCloudManager::uploadCloudStream(Stream& stream, size_t totalSize, const String& remotePath,
                                          const String& scope, CloudUploadProgressCb progress) {
    if (!isPaired() || !isConnected() || totalSize == 0) return false;

    String url = String(BASE_URL) + "/api/services/storage/upload";
    WiFiClientSecure client;
    TLSHelper::configureTLS(client, url);

    HTTPClient http;
    http.begin(client, url);
    http.addHeader("Content-Type", "application/octet-stream");
    http.addHeader("X-Device-Credential", cachedToken);
    http.addHeader("X-Target-Path", remotePath);
    http.addHeader("X-Target-Scope", scope);
    http.setTimeout(60000);

    ProgressStream wrapped(stream, totalSize, progress);
    if (progress) progress(0, totalSize);

    vTaskDelay(pdMS_TO_TICKS(1));
    int httpCode = http.sendRequest("POST", &wrapped, totalSize);
    http.end();

    return (httpCode == 200);
}

bool KryonCloudManager::uploadCloudBuffer(const uint8_t* data, size_t len, const String& remotePath,
                                          const String& scope, CloudUploadProgressCb progress) {
    if (!data || len == 0) return false;
    MemoryStream mem(data, len);
    return uploadCloudStream(mem, len, remotePath, scope, progress);
}

bool KryonCloudManager::uploadCloudFile(const String& localPath, const String& remotePath,
                                        const String& scope, CloudUploadProgressCb progress) {
    if (!isPaired() || !isConnected()) return false;

    File localFile = FileSystem::openFile(localPath.c_str(), FILE_READ);
    if (!localFile) {
        Serial.printf("[KryonCloud] Local file %s not found\n", localPath.c_str());
        return false;
    }

    size_t fsz = localFile.size();
    bool ok = uploadCloudStream(localFile, fsz, remotePath, scope, progress);
    localFile.close();
    return ok;
}

bool KryonCloudManager::deleteCloudFile(const String& remotePath, const String& scope) {
    if (!isPaired() || !isConnected()) return false;

    String url;
    if (remotePath.startsWith("http://") || remotePath.startsWith("https://")) {
        url = remotePath;
    } else if (remotePath.startsWith("/api/")) {
        url = String(BASE_URL) + remotePath;
    } else {
        String cleanPath = remotePath;
        if (cleanPath.startsWith("/")) cleanPath = cleanPath.substring(1);
        if (cleanPath.startsWith("shared/")) cleanPath = cleanPath.substring(7);
        if (cleanPath.startsWith("device/")) cleanPath = cleanPath.substring(7);
        url = String(BASE_URL) + "/api/services/storage/" + scope + "/" + cleanPath;
    }

    WiFiClientSecure client;
    TLSHelper::configureTLS(client, url);

    HTTPClient http;
    http.begin(client, url);
    http.addHeader("X-Device-Credential", cachedToken);
    http.setTimeout(12000);

    vTaskDelay(pdMS_TO_TICKS(1));
    int httpCode = http.sendRequest("DELETE");
    if (httpCode != 200 && httpCode != 204) {
        Serial.printf("[KryonCloud] Delete failed: HTTP %d (%s)\n", httpCode, url.c_str());
    }
    http.end();

    return (httpCode == 200 || httpCode == 204);
}

bool KryonCloudManager::createCloudFolder(const String& folderPath, const String& scope) {
    if (!isPaired() || !isConnected()) return false;

    String url = String(BASE_URL) + "/api/services/storage/folder";
    WiFiClientSecure client;
    TLSHelper::configureTLS(client, url);

    HTTPClient http;
    http.begin(client, url);
    http.addHeader("Content-Type", "application/json");
    http.addHeader("X-Device-Credential", cachedToken);
    http.setTimeout(8000);

    JsonDocument doc;
    doc["scope"] = scope;
    doc["path"] = folderPath;

    String body;
    serializeJson(doc, body);

    vTaskDelay(pdMS_TO_TICKS(1));
    int httpCode = http.POST(body);
    http.end();

    return (httpCode == 200);
}

bool KryonCloudManager::deleteCloudFolder(const String& folderPath, const String& scope) {
    if (!isPaired() || !isConnected()) return false;

    String url = String(BASE_URL) + "/api/services/storage/folder";
    WiFiClientSecure client;
    TLSHelper::configureTLS(client, url);

    HTTPClient http;
    http.begin(client, url);
    http.addHeader("Content-Type", "application/json");
    http.addHeader("X-Device-Credential", cachedToken);
    http.setTimeout(8000);

    JsonDocument doc;
    doc["scope"] = scope;
    doc["path"] = folderPath;

    String body;
    serializeJson(doc, body);

    vTaskDelay(pdMS_TO_TICKS(1));
    int httpCode = http.sendRequest("DELETE", (uint8_t*)body.c_str(), body.length());
    http.end();

    return (httpCode == 200);
}

// ============================================================================
// KRYONBEAM MESH MESSAGING & PUBLIC CHANNEL
// ============================================================================
bool KryonCloudManager::broadcastPublicBeam(const String& content, const String& channel) {
    if (!isPaired() || !isConnected()) return false;

    String url = String(BASE_URL) + "/api/services/beam/public";
    WiFiClientSecure client;
    TLSHelper::configureTLS(client, url);

    HTTPClient http;
    http.begin(client, url);
    http.addHeader("Content-Type", "application/json");
    http.addHeader("X-Device-Credential", cachedToken);
    http.addHeader("Authorization", "Bearer " + cachedToken);
    http.setTimeout(10000);

    JsonDocument doc;
    doc["channel"] = channel.length() > 0 ? channel : "public";
    doc["content"] = content;

    String body;
    serializeJson(doc, body);

    vTaskDelay(pdMS_TO_TICKS(1));
    int httpCode = http.POST(body);
    bool ok = (httpCode == 200);

    if (ok) {
        Serial.printf("[KryonBeam] Broadcast to #%s sent successfully\n", doc["channel"].as<const char*>());
    } else {
        Serial.printf("[KryonBeam] Public broadcast failed: HTTP %d\n", httpCode);
    }

    http.end();
    return ok;
}

bool KryonCloudManager::pollPublicBeamMessages(std::vector<BeamMessage>& outMessages, const String& channel, int limit, int page) {
    if (!isConnected()) return false;

    outMessages.clear();

    String cleanChan = (channel.startsWith("#") || channel.startsWith("@")) ? channel.substring(1) : channel;
    if (cleanChan.length() == 0) cleanChan = "public";

    String url = String(BASE_URL) + "/api/services/beam/public?channel=" + cleanChan + "&limit=" + String(limit) + "&page=" + String(page);
    WiFiClientSecure client;
    TLSHelper::configureTLS(client, url);

    HTTPClient http;
    http.begin(client, url);
    if (isPaired()) {
        http.addHeader("X-Device-Credential", cachedToken);
        http.addHeader("Authorization", "Bearer " + cachedToken);
    }
    http.addHeader("Accept", "application/json");
    http.setTimeout(10000);

    vTaskDelay(pdMS_TO_TICKS(1));
    int httpCode = http.GET();

    if (httpCode == 200) {
        String payload = http.getString();
        JsonDocument doc;
        DeserializationError err = deserializeJson(doc, payload);

        if (!err && doc["messages"].is<JsonArray>()) {
            JsonArray msgs = doc["messages"].as<JsonArray>();
            for (JsonObject m : msgs) {
                BeamMessage msg;
                msg.id = m["id"] | "";
                msg.senderHandle = m["senderHandle"] | "@node";
                msg.senderDeviceName = m["senderName"] | (m["senderModel"] | "Hardware Node");
                msg.content = m["content"] | "";
                msg.msgType = "PUBLIC";
                msg.createdAt = m["createdAt"] | "";

                outMessages.push_back(msg);
            }
            http.end();
            return true;
        }
    } else {
        Serial.printf("[KryonBeam] Public poll HTTP %d\n", httpCode);
    }

    http.end();
    return false;
}

bool KryonCloudManager::sendBeamMessage(const String& targetHandle, const String& content, const String& msgType) {
    if (!isPaired() || !isConnected()) return false;

    if (targetHandle == "#public" || targetHandle == "@public" || targetHandle == "public") {
        return broadcastPublicBeam(content, "public");
    }

    String url = String(BASE_URL) + "/api/services/beam/send";
    WiFiClientSecure client;
    TLSHelper::configureTLS(client, url);

    HTTPClient http;
    http.begin(client, url);
    http.addHeader("Content-Type", "application/json");
    http.addHeader("X-Device-Credential", cachedToken);
    http.addHeader("Authorization", "Bearer " + cachedToken);
    http.setTimeout(10000);

    JsonDocument doc;
    doc["target"] = targetHandle;
    doc["content"] = content;
    doc["msgType"] = msgType;

    String body;
    serializeJson(doc, body);

    vTaskDelay(pdMS_TO_TICKS(1));
    int httpCode = http.POST(body);
    bool ok = (httpCode == 200);

    if (ok) {
        Serial.printf("[KryonBeam] Message sent to %s successfully\n", targetHandle.c_str());
    } else {
        Serial.printf("[KryonBeam] Send failed: HTTP %d\n", httpCode);
    }

    http.end();
    return ok;
}

bool KryonCloudManager::pollBeamInbox(std::vector<BeamMessage>& outMessages, int pollTimeoutSec) {
    if (!isPaired() || !isConnected()) return false;

    outMessages.clear();

    String url = String(BASE_URL) + "/api/services/beam/inbox";
    WiFiClientSecure client;
    TLSHelper::configureTLS(client, url);

    HTTPClient http;
    http.begin(client, url);
    http.addHeader("X-Device-Credential", cachedToken);
    http.addHeader("X-Poll-Timeout", String(pollTimeoutSec));
    if (lastInboxEtag.length() > 0) {
        http.addHeader("If-None-Match", lastInboxEtag);
    }
    http.setTimeout((pollTimeoutSec + 5) * 1000);

    vTaskDelay(pdMS_TO_TICKS(1));
    int httpCode = http.GET();

    if (httpCode == 304) {
        // 304 Not Modified: inbox empty during poll window
        http.end();
        return true;
    }

    if (httpCode == 200) {
        if (http.hasHeader("ETag")) {
            lastInboxEtag = http.header("ETag");
        }

        String payload = http.getString();
        JsonDocument doc;
        DeserializationError err = deserializeJson(doc, payload);

        if (!err && doc["messages"].is<JsonArray>()) {
            JsonArray msgs = doc["messages"].as<JsonArray>();
            std::vector<String> ackList;

            for (JsonObject m : msgs) {
                BeamMessage msg;
                msg.id = m["id"].as<String>();
                msg.senderHandle = m["senderHandle"].as<String>();
                msg.senderDeviceName = m["senderDeviceName"].as<String>();
                msg.content = m["content"].as<String>();
                msg.msgType = m["msgType"] | "TEXT";
                msg.createdAt = m["createdAt"].as<String>();

                outMessages.push_back(msg);
                ackList.push_back(msg.id);
            }

            if (!ackList.empty()) {
                acknowledgeBeamMessages(ackList);
            }
            http.end();
            return true;
        }
    }

    http.end();
    return false;
}

bool KryonCloudManager::acknowledgeBeamMessages(const std::vector<String>& ackIds) {
    if (!isPaired() || !isConnected() || ackIds.empty()) return false;

    String url = String(BASE_URL) + "/api/services/beam/inbox";
    WiFiClientSecure client;
    TLSHelper::configureTLS(client, url);

    HTTPClient http;
    http.begin(client, url);
    http.addHeader("Content-Type", "application/json");
    http.addHeader("X-Device-Credential", cachedToken);
    http.setTimeout(5000);

    JsonDocument doc;
    JsonArray arr = doc["ackIds"].to<JsonArray>();
    for (const String& id : ackIds) {
        arr.add(id);
    }

    String body;
    serializeJson(doc, body);

    vTaskDelay(pdMS_TO_TICKS(1));
    int httpCode = http.POST(body);
    http.end();

    return (httpCode == 200);
}

// ============================================================================
// DEVICE CLOUD BACKUP & RESTORE (AES-256 ENCRYPTED)
// ============================================================================
bool KryonCloudManager::createDeviceBackup(void (*progressCb)(const String& msg, int pct)) {
    if (!isPaired() || !isConnected()) {
        if (progressCb) progressCb("Device not paired / online", 0);
        return false;
    }

    if (progressCb) progressCb("Starting Backup...", 10);

    bool anyBackedUp = false;

    // 1. Check & upload encrypted WiFi credentials
    const char* encWifiPath = "/local/system/wifi_credentials.enc";
    if (FileSystem::exists(encWifiPath)) {
        if (progressCb) progressCb("Uploading encrypted credentials...", 30);
        bool ok = uploadCloudFile(encWifiPath, "wifi_credentials.enc", "device");
        if (ok) {
            Serial.println("[KryonCloud] Backup: wifi_credentials.enc uploaded (AES-256 encrypted)");
            anyBackedUp = true;
        }
    }

    vTaskDelay(pdMS_TO_TICKS(10));

    // 2. Check & upload touch calibration
    if (FileSystem::exists("/touch_cal_p.bin")) {
        if (progressCb) progressCb("Uploading touch calibration...", 70);
        bool ok = uploadCloudFile("/touch_cal_p.bin", "touch_cal_p.bin", "device");
        if (ok) {
            Serial.println("[KryonCloud] Backup: touch_cal_p.bin uploaded");
            anyBackedUp = true;
        }
    } else if (FileSystem::exists("touch_cal_p.bin")) {
        if (progressCb) progressCb("Uploading touch calibration...", 70);
        bool ok = uploadCloudFile("touch_cal_p.bin", "touch_cal_p.bin", "device");
        if (ok) anyBackedUp = true;
    }

    if (progressCb) progressCb(anyBackedUp ? "Backup Complete!" : "No config files found", 100);
    return anyBackedUp;
}

bool KryonCloudManager::restoreDeviceBackup(void (*progressCb)(const String& msg, int pct)) {
    if (!isPaired() || !isConnected()) {
        if (progressCb) progressCb("Device not paired / online", 0);
        return false;
    }

    if (progressCb) progressCb("Fetching Cloud Manifest...", 15);

    std::vector<CloudFileItem> sharedList;
    std::vector<CloudFileItem> deviceList;
    bool mfOk = fetchStorageManifest(sharedList, deviceList);

    if (!mfOk || deviceList.empty()) {
        if (progressCb) progressCb("No device backup found in cloud", 0);
        return false;
    }

    bool anyRestored = false;

    for (const auto& f : deviceList) {
        if (f.filename == "wifi_credentials.enc") {
            if (progressCb) progressCb("Restoring encrypted credentials...", 45);
            bool ok = downloadCloudFile(f.path, "/local/system/wifi_credentials.enc", "device");
            if (ok) {
                Serial.println("[KryonCloud] Restored wifi_credentials.enc");
                anyRestored = true;
            }
        } else if (f.filename == "touch_cal_p.bin") {
            if (progressCb) progressCb("Restoring touch calibration...", 80);
            bool ok = downloadCloudFile(f.path, "/touch_cal_p.bin", "device");
            if (ok) {
                Serial.println("[KryonCloud] Restored touch_cal_p.bin");
                anyRestored = true;
            }
        }
    }

    if (progressCb) progressCb(anyRestored ? "Restore Complete! (Reboot advised)" : "No backup items matched", 100);
    return anyRestored;
}

// ============================================================================
// BAN STATUS & APPEAL
// ============================================================================
bool KryonCloudManager::checkBanStatus(CloudBanStatus& outStatus) {
    if (!isConnected()) return false;

    String url = String(BASE_URL) + "/api/devices/ban-status";
    WiFiClientSecure client;
    TLSHelper::configureTLS(client, url);

    HTTPClient http;
    http.begin(client, url);
    if (isPaired()) {
        http.addHeader("X-Device-Credential", cachedToken);
        http.addHeader("Authorization", "Bearer " + cachedToken);
    }
    if (cachedDeviceId.length() > 0) {
        http.addHeader("X-Device-Id", cachedDeviceId);
    }
    http.addHeader("Accept", "application/json");
    http.setTimeout(8000);

    vTaskDelay(pdMS_TO_TICKS(1));
    int httpCode = http.GET();

    if (httpCode == 200 || httpCode == 403 || httpCode == 401) {
        String resp = http.getString();
        JsonDocument doc;
        DeserializationError err = deserializeJson(doc, resp);
        if (!err) {
            bool banned = doc["isBanned"] | (doc["banned"] | (doc["is_banned"] | (httpCode == 403)));
            if (doc.containsKey("status") && String(doc["status"].as<const char*>()).equalsIgnoreCase("banned")) {
                banned = true;
            }
            if (doc.containsKey("error") && String(doc["error"].as<const char*>()).indexOf("BANNED") >= 0) {
                banned = true;
            }

            outStatus.isBanned = banned;
            outStatus.accountBanned = doc["accountBanned"] | (doc["scope"] == "account" || doc["type"] == "ACCOUNT_BAN");
            outStatus.deviceBanned = doc["deviceBanned"] | (doc["scope"] == "device" || doc["type"] == "DEVICE_BAN" || !outStatus.accountBanned);
            outStatus.banReason = doc["banReason"] | (doc["reason"] | (doc["message"] | (doc["error"] | "Device suspended by administrator")));
            outStatus.appealStatus = doc["appealStatus"] | (doc["appeal_status"] | "NONE");
            cachedBanStatus = outStatus;
            http.end();
            return true;
        } else if (httpCode == 403) {
            outStatus.isBanned = true;
            outStatus.deviceBanned = true;
            outStatus.banReason = "Suspended by Server (HTTP 403)";
            cachedBanStatus = outStatus;
            http.end();
            return true;
        }
    }

    http.end();
    return false;
}

bool KryonCloudManager::submitBanAppeal(const String& statement) {
    if (!isConnected()) return false;

    String url = String(BASE_URL) + "/api/devices/appeal";
    WiFiClientSecure client;
    TLSHelper::configureTLS(client, url);

    HTTPClient http;
    http.begin(client, url);
    http.addHeader("Content-Type", "application/json");
    if (isPaired()) {
        http.addHeader("Authorization", "Bearer " + cachedToken);
    }
    http.setTimeout(8000);

    JsonDocument doc;
    doc["statement"] = statement;

    String body;
    serializeJson(doc, body);

    vTaskDelay(pdMS_TO_TICKS(1));
    int httpCode = http.POST(body);
    http.end();

    return (httpCode == 200);
}
