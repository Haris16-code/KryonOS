#include "WiFiManager.h"
#include "TimeManager.h"
#include "../FileSystem/FileSystem.h"
#include "../WebManager/WebManager.h"
#include "../Hal/Crypto/CryptoEngine.h"
#include "../Hal/Bluetooth/BluetoothEngine.h"
#include <HTTPClient.h>
#include <ArduinoJson.h>
#include <esp_heap_caps.h>
#include <esp_netif.h>
#include <esp_task_wdt.h>
#include <esp_wifi.h>
#include <lwip/dns.h>
#include <algorithm>

std::vector<SavedNetwork> WiFiManager::savedNetworks;
WiFiInternetState WiFiManager::currentState = WIFI_STATE_DISCONNECTED;
unsigned long WiFiManager::lastInternetCheck = 0;
unsigned long WiFiManager::lastReconnectAttempt = 0;
bool WiFiManager::internetReachable = false;

static const char* WIFI_CREDS_ENC_LOCAL = "/local/system/wifi_credentials.enc";
static const char* WIFI_CREDS_ENC_SD    = "/sd/system/wifi_credentials.enc";
static const char* CAPTIVE_PORTAL_URL   = "http://connectivitycheck.gstatic.com/generate_204";

void WiFiManager::init() {
    autoMigrateLegacyCredentials();
    loadKnownNetworks();

    if (!isEnabled()) {
        currentState = WIFI_STATE_DISABLED;
        return;
    }

    // Explicitly disable WiFi modem sleep when Bluetooth is off to guarantee maximum throughput,
    // prevent external TCP SYN packet drops on Web Server (port 80),
    // and eliminate packet drop during TLS handshakes and DNS lookups.
    WiFi.setSleep(BluetoothEngine::isEnabled());
    if (!BluetoothEngine::isEnabled()) {
        esp_wifi_set_ps(WIFI_PS_NONE);
    }

    // Attempt initial smart auto connect
    smartAutoConnect();
}

// The file is looked for only once, because loop() asks this on every pass
static int8_t s_enabled = -1;

bool WiFiManager::isEnabled() {
    if (s_enabled < 0) s_enabled = FileSystem::exists("/local/nowifi.txt") ? 0 : 1;
    return s_enabled == 1;
}

void WiFiManager::setEnabled(bool enable) {
    s_enabled = enable ? 1 : 0;
    if (enable) {
        if (FileSystem::exists("/local/nowifi.txt")) {
            FileSystem::deleteFile("/local/nowifi.txt");
        }
        currentState = WIFI_STATE_DISCONNECTED;
        WiFi.setSleep(BluetoothEngine::isEnabled());
    } else {
        FileSystem::writeTextFile("/local/nowifi.txt", "1");
        WiFi.disconnect(true);
        WiFi.mode(WIFI_OFF);
        currentState = WIFI_STATE_DISABLED;
        internetReachable = false;
    }
}

bool WiFiManager::isConnected() {
    if (!isEnabled()) return false;
    return (WiFi.status() == WL_CONNECTED && WiFi.localIP() != IPAddress(0, 0, 0, 0));
}

// The first use of WiFi starts TCP/IP. A socket that is opened before stops the whole system, and one that is opened after
// a start without enough internal memory waits for ever: the task that should answer does not exist.
bool WiFiManager::startTcpIp() {
    static const size_t TASK_BYTES = 8192; // with some room for the first socket
    static bool started = false;
    if (!started && heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT) < TASK_BYTES) return false;
    started = esp_netif_init() == ESP_OK;
    return started;
}

bool WiFiManager::hasInternet() {
    if (!isConnected()) return false;
    // Cache result for 30 seconds to avoid flooding check server
    if (lastInternetCheck == 0 || millis() - lastInternetCheck > 30000) {
        internetReachable = checkInternetConnectivity(2500);
        lastInternetCheck = millis();
        if (internetReachable) {
            currentState = WIFI_STATE_ONLINE;
        } else if (isConnected()) {
            currentState = WIFI_STATE_LOCAL_ONLY;
        }
    }
    return internetReachable;
}

// Asks both name servers once a second for the host of CAPTIVE_PORTAL_URL, until one of them has its address.
// HTTPClient alone finds out only after 14 to 19 s that none of them answers.
static bool nameServerKnowsHost(uint32_t timeoutMs) {
    // The question: number "KO", recursion wanted, one question and no answers, the name in parts with their lengths, type A, class IN
    static const char QUESTION[] = "KO" "\1\0" "\0\1" "\0\0\0\0\0\0" "\21connectivitycheck" "\7gstatic" "\3com" "\0" "\0\1" "\0\1";
    WiFiUDP udp;
    udp.begin(0);
    const unsigned long start = millis();
    for (unsigned long asked = 0; millis() - start < timeoutMs; vTaskDelay(pdMS_TO_TICKS(20))) {
        if (udp.parsePacket() > 0) {
            uint8_t answer[8] = {0};
            udp.read(answer, sizeof(answer));
            udp.flush(); // the next answer is taken only when nothing of this one is left
            const bool noError = (answer[3] & 0x0F) == 0;
            const bool hasAddress = answer[6] != 0 || answer[7] != 0;
            if (noError && hasAddress) return true;
        }
        if (millis() - start < asked * 1000) continue;
        asked++;
        for (int i = 0; i < 2; i++) {
            const IPAddress server = WiFi.dnsIP(i);
            if (server == IPAddress(0, 0, 0, 0)) continue;
            udp.beginPacket(server, 53);
            udp.write((const uint8_t*)QUESTION, sizeof(QUESTION) - 1);
            udp.endPacket();
        }
    }
    return false;
}

bool WiFiManager::checkInternetConnectivity(uint32_t timeoutMs) {
    if (WiFi.status() != WL_CONNECTED || WiFi.localIP() == IPAddress(0, 0, 0, 0)) return false;
    const unsigned long start = millis();
    if (!nameServerKnowsHost(timeoutMs)) return false;

    // Up to 2 attempts with brief gap to absorb initial DNS / ARP latency
    for (int attempt = 0; attempt < 2; attempt++) {
        HTTPClient http;
        http.setTimeout(timeoutMs);
        http.setReuse(false);
        http.begin(CAPTIVE_PORTAL_URL);

        int httpCode = http.GET();
        http.end();

        // 204 No Content is standard Google captive portal success, 200 OK also indicates WAN access
        if (httpCode == 204 || httpCode == 200) {
            return true;
        }
        if (millis() - start > timeoutMs) return false; // nobody is there: a second attempt would only take as long again
        if (attempt == 0) {
            vTaskDelay(pdMS_TO_TICKS(250));
        }
    }
    return false;
}

String WiFiManager::getSSID() {
    if (isConnected()) {
        return WiFi.SSID();
    }
    return "";
}

String WiFiManager::getIP() {
    if (isConnected()) {
        return WiFi.localIP().toString();
    }
    return "0.0.0.0";
}

int8_t WiFiManager::getRSSI() {
    if (isConnected()) {
        return (int8_t)WiFi.RSSI();
    }
    return -100;
}

int WiFiManager::getSignalBars() {
    if (!isConnected()) return 0;
    int8_t rssi = getRSSI();
    if (rssi >= -55) return 4;
    if (rssi >= -65) return 3;
    if (rssi >= -75) return 2;
    if (rssi >= -85) return 1;
    return 1;
}

WiFiInternetState WiFiManager::getState() {
    if (!isEnabled()) return WIFI_STATE_DISABLED;
    if (!isConnected()) return WIFI_STATE_DISCONNECTED;
    return internetReachable ? WIFI_STATE_ONLINE : WIFI_STATE_LOCAL_ONLY;
}

String WiFiManager::getStatusString() {
    switch (getState()) {
        case WIFI_STATE_DISABLED: return "DISABLED";
        case WIFI_STATE_DISCONNECTED: return "DISCONNECTED";
        case WIFI_STATE_CONNECTING: return "CONNECTING";
        case WIFI_STATE_LOCAL_ONLY: return "LOCAL_ONLY";
        case WIFI_STATE_ONLINE: return "ONLINE";
        default: return "UNKNOWN";
    }
}

std::vector<SavedNetwork> WiFiManager::getSavedNetworks() {
    return savedNetworks;
}

bool WiFiManager::saveNetwork(const String& ssid, const String& password) {
    if (ssid.length() == 0) return false;

    // Check if network already exists, update password if so
    bool found = false;
    for (auto& net : savedNetworks) {
        if (net.ssid.equalsIgnoreCase(ssid)) {
            net.password = password;
            net.lastConnected = millis();
            found = true;
            break;
        }
    }

    if (!found) {
        SavedNetwork net;
        net.ssid = ssid;
        net.password = password;
        net.lastConnected = millis();
        savedNetworks.push_back(net);
    }

    persistKnownNetworks();
    return true;
}

bool WiFiManager::forgetNetwork(const String& ssid) {
    for (size_t i = 0; i < savedNetworks.size(); i++) {
        if (savedNetworks[i].ssid.equalsIgnoreCase(ssid)) {
            savedNetworks.erase(savedNetworks.begin() + i);
            persistKnownNetworks();
            
            // If currently connected to this network, disconnect
            if (isConnected() && WiFi.SSID().equalsIgnoreCase(ssid)) {
                WiFi.disconnect();
                currentState = WIFI_STATE_DISCONNECTED;
                internetReachable = false;
            }
            return true;
        }
    }
    return false;
}

void WiFiManager::forgetAll() {
    savedNetworks.clear();
    persistKnownNetworks();
    if (isConnected()) {
        WiFi.disconnect();
        currentState = WIFI_STATE_DISCONNECTED;
        internetReachable = false;
    }
}

bool WiFiManager::connectTo(const String& ssid, const String& password, uint32_t timeoutMs) {
    if (!isEnabled()) return false;

    currentState = WIFI_STATE_CONNECTING;
    WiFi.disconnect();
    vTaskDelay(pdMS_TO_TICKS(50));
    WiFi.mode(WIFI_STA);

    // Keep WiFi modem sleep disabled when Bluetooth is off
    WiFi.setSleep(BluetoothEngine::isEnabled());

    if (password.length() > 0) {
        WiFi.begin(ssid.c_str(), password.c_str());
    } else {
        WiFi.begin(ssid.c_str());
    }

    // Wait until 802.11 link is established AND valid DHCP IPv4 address is assigned
    unsigned long start = millis();
    while ((WiFi.status() != WL_CONNECTED || WiFi.localIP() == IPAddress(0, 0, 0, 0)) && (millis() - start) < timeoutMs) {
        vTaskDelay(pdMS_TO_TICKS(100));
        esp_task_wdt_reset();
    }

    if (WiFi.status() == WL_CONNECTED && WiFi.localIP() != IPAddress(0, 0, 0, 0)) {
        // Safely register Google (8.8.8.8) fallback DNS server at secondary index 1 (DNS_MAX_SERVERS == 2 in lwIP)
        ip_addr_t dns1;
        IP_ADDR4(&dns1, 8, 8, 8, 8);
        dns_setserver(1, &dns1);

        // Keep modem active for responsive HTTP server & client operations (unless Bluetooth coexistence is active)
        WiFi.setSleep(BluetoothEngine::isEnabled());
        if (!BluetoothEngine::isEnabled()) {
            esp_wifi_set_ps(WIFI_PS_NONE);
        }

        // Save/update in known networks
        saveNetwork(ssid, password);
        internetReachable = checkInternetConnectivity(3500);
        lastInternetCheck = millis();
        currentState = internetReachable ? WIFI_STATE_ONLINE : WIFI_STATE_LOCAL_ONLY;
        if (internetReachable) {
            TimeManager::syncNTP();
        }
        return true;
    }

    currentState = WIFI_STATE_DISCONNECTED;
    return false;
}

struct CandidateAP {
    String ssid;
    String password;
    int rssi;
    unsigned long lastConnected;
};

// Listens on every channel for one or two of the beacons that an access point sends ten times a second. WiFi.scanNetworks(async)
// asks for them, but on the channels 12 to 14 nobody may ask, and version 2 of the Arduino core leaves open how long to listen
// there: networks were not found, or the search took up to 4.5 s longer.
int WiFiManager::scanNetworks(bool async) {
    return WiFi.scanNetworks(async, false, true, 200);
}

// WiFi.encryptionType() alone is not enough: the hotspot of a Linux computer offers WPA, WPA2 and WPA3 together, and version 2 of
// the Arduino core calls that an open network. It does know the cipher, and an open network has none.
bool WiFiManager::isOpenNetwork(int index) {
    const wifi_ap_record_t* network = (const wifi_ap_record_t*)WiFi.getScanInfoByIndex(index);
    return network && network->authmode == WIFI_AUTH_OPEN && network->pairwise_cipher == WIFI_CIPHER_TYPE_NONE;
}

bool WiFiManager::smartAutoConnect() {
    if (!isEnabled() || savedNetworks.empty()) {
        return false;
    }

    Serial.println("[WiFiManager] Starting 2.4GHz scan for known networks...");
    WiFi.mode(WIFI_STA);
    WiFi.disconnect();
    vTaskDelay(pdMS_TO_TICKS(100));

    int numScanned = scanNetworks(false);
    if (numScanned <= 0) {
        Serial.println("[WiFiManager] No APs discovered in scan.");
        currentState = WIFI_STATE_DISCONNECTED;
        return false;
    }

    // Match scanned APs against savedNetworks
    std::vector<CandidateAP> candidates;
    for (int i = 0; i < numScanned; i++) {
        String scannedSSID = WiFi.SSID(i);
        int scannedRSSI = WiFi.RSSI(i);

        for (const auto& saved : savedNetworks) {
            if (saved.ssid.equalsIgnoreCase(scannedSSID)) {
                CandidateAP cand;
                cand.ssid = saved.ssid;
                cand.password = saved.password;
                cand.rssi = scannedRSSI;
                cand.lastConnected = saved.lastConnected;
                candidates.push_back(cand);
                break;
            }
        }
    }

    if (candidates.empty()) {
        Serial.println("[WiFiManager] No saved networks detected in range.");
        currentState = WIFI_STATE_DISCONNECTED;
        return false;
    }

    // Sort candidate list: highest RSSI first (and lastConnected as secondary tiebreaker)
    std::sort(candidates.begin(), candidates.end(), [](const CandidateAP& a, const CandidateAP& b) {
        if (a.rssi != b.rssi) return a.rssi > b.rssi;
        return a.lastConnected > b.lastConnected;
    });

    Serial.printf("[WiFiManager] Found %d matching candidates. Evaluating in order...\n", (int)candidates.size());

    // Two-phase sequential candidate evaluation
    for (size_t c = 0; c < candidates.size(); c++) {
        const auto& cand = candidates[c];
        Serial.printf("[WiFiManager] Attempting candidate #%d: '%s' (RSSI: %d dBm)\n", 
                      (int)c + 1, cand.ssid.c_str(), cand.rssi);

        bool connected = connectTo(cand.ssid, cand.password, 10000);
        if (!connected) {
            Serial.printf("[WiFiManager] Association failed for '%s'. Trying next candidate...\n", cand.ssid.c_str());
            continue;
        }

        // connectTo() has just tested WAN internet connectivity
        if (internetReachable) {
            Serial.printf("[WiFiManager] Online WAN connectivity confirmed on '%s'!\n", cand.ssid.c_str());
            currentState = WIFI_STATE_ONLINE;
            saveNetwork(cand.ssid, cand.password);
            return true;
        }

        // If WAN check failed on this AP, only disconnect if there is another AP in range that was actually scanned
        if (c + 1 < candidates.size()) {
            Serial.printf("[WiFiManager] '%s' has NO WAN internet. Trying next candidate...\n", 
                          cand.ssid.c_str());
            WiFi.disconnect();
            vTaskDelay(pdMS_TO_TICKS(100));
            continue;
        }

        // Last or only candidate: remain connected in local-only mode
        Serial.printf("[WiFiManager] Connected to '%s' in LOCAL_ONLY mode.\n", cand.ssid.c_str());
        internetReachable = false;
        currentState = WIFI_STATE_LOCAL_ONLY;
        saveNetwork(cand.ssid, cand.password);
        return true;
    }

    currentState = WIFI_STATE_DISCONNECTED;
    return false;
}

void WiFiManager::backgroundLoop() {
    if (!isEnabled()) return;

    // Check if WiFi disconnected unexpectedly or lost IP lease
    if (currentState != WIFI_STATE_DISABLED && currentState != WIFI_STATE_CONNECTING) {
        if (WiFi.status() != WL_CONNECTED || WiFi.localIP() == IPAddress(0, 0, 0, 0)) {
            if (currentState != WIFI_STATE_DISCONNECTED) {
                currentState = WIFI_STATE_DISCONNECTED;
                internetReachable = false;
                lastInternetCheck = 0; // ask again as soon as the link is back
                Serial.println("[WiFiManager] WiFi link or IP lease lost.");
                if (WebManager::isServerRunning()) {
                    WebManager::stopServer();
                }
            }
        } else {
            // Connected with valid IP: if user has enabled Web Server and it's not yet started, launch it.
            // Once a second is enough, because looking for a file takes longer than the rest of loop()
            static unsigned long lastLook = 0;
            if (!WebManager::isServerRunning() && millis() - lastLook > 1000) {
                lastLook = millis();
                if (FileSystem::exists("/local/web_on.txt")) WebManager::startServer();
            }
        }
    }
}

void WiFiManager::autoMigrateLegacyCredentials() {
    const char* legacyJsonPaths[] = { "/local/known_networks.json", "/known_networks.json", "/sd/known_networks.json" };
    const char* legacyTxtPaths[] = { "/local/wifi.txt", "/sd/wifi.txt" };

    // If encrypted credentials already exist, securely purge any stale cleartext files
    if (FileSystem::exists(WIFI_CREDS_ENC_LOCAL) || FileSystem::exists(WIFI_CREDS_ENC_SD)) {
        for (const char* path : legacyJsonPaths) {
            if (FileSystem::exists(path)) {
                FileSystem::deleteFile(path);
                Serial.printf("[WiFiManager] Purged stale cleartext legacy file: %s\n", path);
            }
        }
        for (const char* path : legacyTxtPaths) {
            if (FileSystem::exists(path)) {
                FileSystem::deleteFile(path);
                Serial.printf("[WiFiManager] Purged stale cleartext legacy file: %s\n", path);
            }
        }
        return;
    }

    // 1. Check legacy JSON files on updated devices
    for (const char* path : legacyJsonPaths) {
        if (FileSystem::exists(path)) {
            String json = FileSystem::readTextFile(path);
            if (json.length() > 0) {
                JsonDocument doc;
                DeserializationError err = deserializeJson(doc, json);
                if (!err) {
                    JsonArray arr = doc.as<JsonArray>();
                    for (JsonObject obj : arr) {
                        SavedNetwork net;
                        net.ssid = obj["ssid"] | "";
                        net.password = obj["password"] | "";
                        net.lastConnected = obj["lastConnected"] | 0;
                        if (net.ssid.length() > 0) {
                            savedNetworks.push_back(net);
                        }
                    }
                    if (!savedNetworks.empty()) {
                        Serial.printf("[WiFiManager] Migrated %d networks from legacy JSON: %s\n", (int)savedNetworks.size(), path);
                        persistKnownNetworks();
                        FileSystem::deleteFile(path);
                        break;
                    }
                }
            }
        }
    }

    // 2. Check legacy wifi.txt if still empty
    if (savedNetworks.empty()) {
        for (const char* path : legacyTxtPaths) {
            if (FileSystem::exists(path)) {
                String content = FileSystem::readTextFile(path);
                int nlIdx = content.indexOf('\n');
                if (nlIdx != -1) {
                    String ssid = content.substring(0, nlIdx);
                    String pass = content.substring(nlIdx + 1);
                    ssid.trim();
                    pass.trim();

                    if (ssid.length() > 0) {
                        Serial.printf("[WiFiManager] Migrating legacy credentials for '%s' to encrypted storage...\n", ssid.c_str());
                        SavedNetwork net;
                        net.ssid = ssid;
                        net.password = pass;
                        net.lastConnected = millis();
                        savedNetworks.push_back(net);
                        persistKnownNetworks();
                        FileSystem::deleteFile(path);
                        break;
                    }
                }
            }
        }
    }
}

void WiFiManager::loadKnownNetworks() {
    savedNetworks.clear();
    String filePath = "";

    if (FileSystem::exists(WIFI_CREDS_ENC_LOCAL)) {
        filePath = WIFI_CREDS_ENC_LOCAL;
    } else if (FileSystem::exists(WIFI_CREDS_ENC_SD)) {
        filePath = WIFI_CREDS_ENC_SD;
    }

    if (filePath.length() == 0) return;

    String encJson = FileSystem::readTextFile(filePath.c_str());
    if (encJson.length() == 0) return;

    String decryptedJson = CryptoEngine::deviceDecrypt(encJson);
    if (decryptedJson.length() == 0) {
        Serial.printf("[WiFiManager] Failed to decrypt %s\n", filePath.c_str());
        return;
    }

    JsonDocument doc;
    DeserializationError err = deserializeJson(doc, decryptedJson);
    if (err) {
        Serial.printf("[WiFiManager] Failed to parse decrypted credentials: %s\n", err.c_str());
        return;
    }

    JsonArray arr = doc.as<JsonArray>();
    for (JsonObject obj : arr) {
        SavedNetwork net;
        net.ssid = obj["ssid"] | "";
        net.password = obj["password"] | "";
        net.lastConnected = obj["lastConnected"] | 0;
        if (net.ssid.length() > 0) {
            savedNetworks.push_back(net);
        }
    }

    Serial.printf("[WiFiManager] Loaded %d known networks from encrypted storage.\n", (int)savedNetworks.size());
}

void WiFiManager::persistKnownNetworks() {
    JsonDocument doc;
    JsonArray arr = doc.to<JsonArray>();

    for (const auto& net : savedNetworks) {
        JsonObject obj = arr.add<JsonObject>();
        obj["ssid"] = net.ssid;
        obj["password"] = net.password;
        obj["lastConnected"] = net.lastConnected;
    }

    String rawJson;
    serializeJson(doc, rawJson);

    String encryptedEnvelope = CryptoEngine::deviceEncrypt(rawJson);
    if (encryptedEnvelope.length() == 0) {
        Serial.println("[WiFiManager] Error: Failed to encrypt WiFi credentials!");
        return;
    }

    // Save to encrypted file in LittleFS system folder
    FileSystem::writeTextFile(WIFI_CREDS_ENC_LOCAL, encryptedEnvelope.c_str());

    // Also mirror to SD if mounted
    if (FileSystem::isSDMounted()) {
        FileSystem::writeTextFile(WIFI_CREDS_ENC_SD, encryptedEnvelope.c_str());
    }
}
