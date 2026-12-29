#include "BackupManager.h"
#include "FileSystem.h"
#include "../Hal/Crypto/CryptoEngine.h"
#include "../Hal/Boards/Board.h"
#include <LittleFS.h>
#include <SD.h>
#include <ArduinoJson.h>
#include <esp_task_wdt.h>
#include <mbedtls/md.h>
#include <mbedtls/sha256.h>

static const char* MAGIC_HEADER = "KRYON_BKP_01"; // 12 bytes exactly

static uint8_t* allocStreamBuffer(size_t& bufferSize) {
    uint8_t* buf = nullptr;
#if defined(CONFIG_SPIRAM) || defined(BOARD_HAS_PSRAM)
    buf = (uint8_t*)heap_caps_malloc(4096, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (buf) { bufferSize = 4096; return buf; }
#endif
    buf = (uint8_t*)heap_caps_malloc(2048, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    if (buf) { bufferSize = 2048; return buf; }
    bufferSize = 1024;
    return (uint8_t*)malloc(bufferSize);
}

static void freeStreamBuffer(uint8_t* buf) {
    if (buf) free(buf);
}

bool BackupManager::isSafePath(const String& rawPath) {
    if (rawPath.length() == 0 || rawPath.length() > 256) return false;

    // Prevent null-byte injection (mismatch between String length and C-string length)
    if (rawPath.length() != strlen(rawPath.c_str())) return false;

    // Normalize path by stripping leading slashes and dot-slashes
    String path = rawPath;
    while (path.startsWith("/") || path.startsWith("\\")) {
        path = path.substring(1);
    }
    while (path.startsWith("./") || path.startsWith(".\\")) {
        path = path.substring(2);
    }
    if (path.length() == 0) return false;

    // Check for directory traversal sequences (".." segments)
    if (path == ".." || path.startsWith("../") || path.startsWith("..\\") ||
        path.indexOf("/../") != -1 || path.indexOf("\\..\\") != -1 ||
        path.indexOf("/..\\") != -1 || path.indexOf("\\../") != -1 ||
        path.endsWith("/..") || path.endsWith("\\..")) {
        return false;
    }

    // Prevent drive letter traversal like "C:" or "D:"
    if (path.length() >= 2 && path.charAt(1) == ':') return false;

    return true;
}

void BackupManager::ensureParentDirsExist(const String& path) {
    int slashIdx = path.lastIndexOf('/');
    if (slashIdx <= 0) return;

    String dir = path.substring(0, slashIdx);
    int start = 0;
    while (start < dir.length()) {
        int nextSlash = dir.indexOf('/', start + 1);
        String sub = (nextSlash == -1) ? dir : dir.substring(0, nextSlash);
        if (!sub.startsWith("/")) sub = "/" + sub;
        if (!LittleFS.exists(sub.c_str())) {
            LittleFS.mkdir(sub.c_str());
        }
        if (nextSlash == -1) break;
        start = nextSlash;
    }
}

static void collectFilesRecursive(fs::FS& fs, const String& dirPath, std::vector<String>& files) {
    File dir = fs.open(dirPath);
    if (!dir || !dir.isDirectory()) return;

    File file = dir.openNextFile();
    while (file) {
        String path = file.path();
        if (file.isDirectory()) {
            if (path != "/tmp_download" && !path.endsWith("/tmp_download")) {
                collectFilesRecursive(fs, path, files);
            }
        } else {
            // Strip leading '/'
            String rel = path;
            while (rel.startsWith("/")) rel = rel.substring(1);
            if (rel.length() > 0 && !rel.startsWith("tmp_download/")) {
                files.push_back(rel);
            }
        }
        file = dir.openNextFile();
    }
}

static void computeManifestHmac(const uint8_t k_mac[32], const char* magic, uint32_t len, const uint8_t* jsonBytes, uint8_t outHmac[32]) {
    mbedtls_md_context_t mdCtx;
    mbedtls_md_init(&mdCtx);
    mbedtls_md_setup(&mdCtx, mbedtls_md_info_from_type(MBEDTLS_MD_SHA256), 1);
    mbedtls_md_hmac_starts(&mdCtx, k_mac, 32);
    mbedtls_md_hmac_update(&mdCtx, (const unsigned char*)magic, 12);
    mbedtls_md_hmac_update(&mdCtx, (const unsigned char*)&len, 4);
    mbedtls_md_hmac_update(&mdCtx, jsonBytes, len);
    mbedtls_md_hmac_finish(&mdCtx, outHmac);
    mbedtls_md_free(&mdCtx);
}

static String getDeviceFingerprint() {
    uint8_t devKey[32];
    if (!CryptoEngine::getDeviceKey(devKey)) return "unknown";
    uint8_t hash[32];
    CryptoEngine::sha256Raw(devKey, 32, hash);
    return CryptoEngine::bytesToHex(hash, 8); // 16 hex chars
}

static String getLegacyDeviceFingerprint() {
    uint8_t devKey[32];
    if (!CryptoEngine::getLegacyNVSKey(devKey)) return "";
    uint8_t hash[32];
    CryptoEngine::sha256Raw(devKey, 32, hash);
    return CryptoEngine::bytesToHex(hash, 8); // 16 hex chars
}

BackupResult BackupManager::createBackup(BackupMode mode, const String& passphrase,
                                         BackupProgressCb progress,
                                         const String& destDir, String* outCreatedPath) {
    bool useLocal = destDir.startsWith("/local");
    String fsDir = destDir;
    if (useLocal) {
        fsDir = destDir.substring(6); // strip "/local"
        if (fsDir.length() == 0) fsDir = "/tmp_download";
    } else {
        if (!FileSystem::isSDMounted()) {
            if (!FileSystem::mountSD()) return BACKUP_ERR_NO_SD;
        }
        if (fsDir.startsWith("/sd")) fsDir = fsDir.substring(3);
        if (fsDir.length() == 0) fsDir = "/backups";
    }
    fs::FS& targetFS = useLocal ? (fs::FS&)LittleFS : (fs::FS&)SD_CARD;

    if (!targetFS.exists(fsDir.c_str())) {
        targetFS.mkdir(fsDir.c_str());
    }

    std::vector<String> files;
    collectFilesRecursive(LittleFS, "/", files);
    if (files.empty()) return BACKUP_ERR_NO_FILES;

    // Master Key & Subkeys Derivation
    uint8_t masterKey[32];
    uint8_t salt[16] = {0};
    String saltHex = "";

    if (mode == BACKUP_MODE_DEVICE) {
        if (!CryptoEngine::getDeviceKey(masterKey)) {
            return BACKUP_ERR_KEY_DERIVATION;
        }
    } else {
        esp_fill_random(salt, sizeof(salt));
        saltHex = CryptoEngine::bytesToHex(salt, sizeof(salt));
        if (!CryptoEngine::pbkdf2HmacSha256(passphrase, salt, sizeof(salt), 10000, masterKey)) {
            return BACKUP_ERR_KEY_DERIVATION;
        }
    }

    uint8_t k_enc[32], k_mac[32];
    CryptoEngine::deriveBackupSubkeys(masterKey, k_enc, k_mac);

    // Build Manifest JSON
    JsonDocument doc;
    doc["version"] = 1;
    doc["mode"] = (mode == BACKUP_MODE_DEVICE) ? "device" : "passphrase";
    if (mode == BACKUP_MODE_PASSPHRASE) {
        doc["salt"] = saltHex;
    }
    
    time_t now = time(nullptr);
    doc["timestamp"] = (uint32_t)now;

    char dateBuf[32];
    if (now > 100000) {
        struct tm timeinfo;
        localtime_r(&now, &timeinfo);
        strftime(dateBuf, sizeof(dateBuf), "%Y-%m-%d %H:%M:%S", &timeinfo);
    } else {
        snprintf(dateBuf, sizeof(dateBuf), "KryonOS Boot Session");
    }
    doc["date_str"] = dateBuf;

#if defined(LILYGO_T_DECK) || defined(BOARD_HAS_KEYBOARD)
    doc["board"] = "LilyGO T-Deck Plus";
#elif defined(CYD_ESP32_2432S028R)
    doc["board"] = "ESP32-2432S028R";
#else
    doc["board"] = "ESP32";
#endif
    doc["os_version"] = "3.0.0";
    doc["api_level"] = 3;
    doc["device_fingerprint"] = getDeviceFingerprint();
    doc["file_count"] = (int)files.size();

    size_t totalUncompressed = 0;
    JsonArray entries = doc["entries"].to<JsonArray>();

    size_t currentOffset = 0;
    for (const String& path : files) {
        JsonObject entry = entries.add<JsonObject>();
        entry["path"] = path;
        
        bool isEnc = path.startsWith("system/") || FileSystem::isSystemPath(("/" + path).c_str());
        entry["enc"] = isEnc;

        File f = LittleFS.open("/" + path, "r");
        size_t origSize = f ? f.size() : 0;
        if (f) f.close();

        entry["orig_size"] = origSize;
        totalUncompressed += origSize;

        if (isEnc) {
            size_t padLen = 16 - (origSize % 16);
            size_t cipherSize = origSize + padLen;
            entry["ciphertext_size"] = cipherSize;
            size_t storedSpan = 16 + cipherSize + 32; // 16B IV + Cipher + 32B HMAC
            entry["stored_span"] = storedSpan;
            entry["offset"] = currentOffset;
            currentOffset += storedSpan;
        } else {
            size_t storedSpan = origSize + 32; // Raw bytes + 32B SHA-256
            entry["stored_span"] = storedSpan;
            entry["offset"] = currentOffset;
            currentOffset += storedSpan;
        }
    }
    doc["total_uncompressed_bytes"] = totalUncompressed;

    String manifestJson;
    serializeJson(doc, manifestJson);
    uint32_t manifestLen = manifestJson.length();

    uint8_t manifestHmac[32];
    computeManifestHmac(k_mac, MAGIC_HEADER, manifestLen, (const uint8_t*)manifestJson.c_str(), manifestHmac);

    if (useLocal) {
        size_t totalArchiveBytes = 12 + 4 + 32 + manifestLen + currentOffset;
        size_t freeLfs = (LittleFS.totalBytes() > LittleFS.usedBytes())
                             ? (LittleFS.totalBytes() - LittleFS.usedBytes())
                             : 0;
        if (freeLfs < totalArchiveBytes + 32768) {
            return BACKUP_ERR_INSUFFICIENT_STORAGE;
        }
    }

    // Generate output file names
    char baseName[48];
    if (now > 100000) {
        struct tm timeinfo;
        localtime_r(&now, &timeinfo);
        strftime(baseName, sizeof(baseName), "kryon_backup_%Y%m%d_%H%M%S.kbf", &timeinfo);
    } else {
        snprintf(baseName, sizeof(baseName), "kryon_backup_%lu.kbf", (unsigned long)millis());
    }
    String finalFsPath = fsDir + "/" + String(baseName);
    String tmpFsPath   = fsDir + "/kryon_backup.tmp";

    if (targetFS.exists(tmpFsPath.c_str())) targetFS.remove(tmpFsPath.c_str());

    File out = targetFS.open(tmpFsPath.c_str(), FILE_WRITE);
    if (!out) return BACKUP_ERR_SD_WRITE;

    // 1. Magic Identifier (12 bytes)
    out.write((const uint8_t*)MAGIC_HEADER, 12);
    // 2. Manifest Length (4 bytes uint32_t)
    out.write((const uint8_t*)&manifestLen, 4);
    // 3. Manifest HMAC (32 bytes)
    out.write(manifestHmac, 32);
    // 4. Manifest JSON (manifestLen bytes)
    out.write((const uint8_t*)manifestJson.c_str(), manifestLen);

    // 5. Data Payload Stream
    size_t streamBufSize = 4096;
    uint8_t* streamBuffer = allocStreamBuffer(streamBufSize);
    if (!streamBuffer) {
        out.close();
        targetFS.remove(tmpFsPath.c_str());
        return BACKUP_ERR_INSUFFICIENT_STORAGE;
    }

    int fileIdx = 0;
    int totalFiles = files.size();

    for (const String& path : files) {
        if (progress) progress(fileIdx++, totalFiles, path);
        esp_task_wdt_reset();

        bool isEnc = path.startsWith("system/") || FileSystem::isSystemPath(("/" + path).c_str());
        File in = LittleFS.open("/" + path, "r");
        if (!in) continue;

        size_t fileSize = in.size();

        if (isEnc) {
            // Read full system file into memory
            std::vector<uint8_t> plain(fileSize);
            if (fileSize > 0) in.read(plain.data(), fileSize);
            in.close();

            // 16-byte random IV
            uint8_t iv[16];
            esp_fill_random(iv, 16);

            // AES-256-CBC Encrypt
            std::vector<uint8_t> cipher;
            if (!CryptoEngine::aesCbcEncryptRaw(plain.data(), fileSize, k_enc, iv, cipher)) {
                freeStreamBuffer(streamBuffer);
                out.close();
                targetFS.remove(tmpFsPath.c_str());
                return BACKUP_ERR_FILE_INTEGRITY;
            }

            // HMAC-SHA256 of IV || Ciphertext
            uint8_t fileHmac[32];
            mbedtls_md_context_t mdCtx;
            mbedtls_md_init(&mdCtx);
            mbedtls_md_setup(&mdCtx, mbedtls_md_info_from_type(MBEDTLS_MD_SHA256), 1);
            mbedtls_md_hmac_starts(&mdCtx, k_mac, 32);
            mbedtls_md_hmac_update(&mdCtx, iv, 16);
            mbedtls_md_hmac_update(&mdCtx, cipher.data(), cipher.size());
            mbedtls_md_hmac_finish(&mdCtx, fileHmac);
            mbedtls_md_free(&mdCtx);

            // Write IV + Ciphertext + HMAC
            out.write(iv, 16);
            out.write(cipher.data(), cipher.size());
            out.write(fileHmac, 32);
        } else {
            // Plaintext Stream with SHA-256 Checksum
            mbedtls_sha256_context shaCtx;
            mbedtls_sha256_init(&shaCtx);
            mbedtls_sha256_starts(&shaCtx, 0);

            while (in.available()) {
                size_t toRead = std::min((size_t)in.available(), streamBufSize);
                size_t n = in.read(streamBuffer, toRead);
                if (n > 0) {
                    out.write(streamBuffer, n);
                    mbedtls_sha256_update(&shaCtx, streamBuffer, n);
                }
            }
            in.close();

            uint8_t fileHash[32];
            mbedtls_sha256_finish(&shaCtx, fileHash);
            mbedtls_sha256_free(&shaCtx);

            out.write(fileHash, 32);
        }
        out.flush();
    }

    freeStreamBuffer(streamBuffer);
    out.close();

    if (targetFS.exists(finalFsPath.c_str())) targetFS.remove(finalFsPath.c_str());
    targetFS.rename(tmpFsPath.c_str(), finalFsPath.c_str());

    if (outCreatedPath) {
        *outCreatedPath = useLocal ? ("/local" + finalFsPath) : ("/sd" + finalFsPath);
    }

    // Also update "kryon_backup_latest.kbf" pointer on SD backups
    if (!useLocal && fsDir == "/backups") {
        const char* latestPath = "/backups/kryon_backup_latest.kbf";
        if (SD_CARD.exists(latestPath)) SD_CARD.remove(latestPath);
        FileSystem::copyFile(finalFsPath.c_str(), latestPath);
    }

    if (progress) progress(totalFiles, totalFiles, "Done!");
    return BACKUP_SUCCESS;
}

// ============================================================================
// BackupKbfStream (Direct Stream & PSRAM Buffer Builder)
// ============================================================================
struct BackupKbfStreamImpl {
    std::vector<String> files;
    std::vector<size_t> origSizes;
    std::vector<bool>   isEncList;
    uint8_t k_enc[32];
    uint8_t k_mac[32];

    std::vector<uint8_t> headerBuf;
    size_t headerPos = 0;

    int fileIdx = 0;
    bool fileOpened = false;
    bool inTrailer = false;

    // Encrypted entry buffer
    std::vector<uint8_t> encBuf;
    size_t encPos = 0;

    // Plaintext entry state
    File inFile;
    size_t remPlain = 0;
    mbedtls_sha256_context shaCtx;
    bool shaInit = false;
    uint8_t tailHash[32];
    size_t tailPos = 0;

    BackupProgressCb progress;
};

BackupKbfStream::BackupKbfStream() : _impl(nullptr), _totalSize(0) {}

BackupKbfStream::~BackupKbfStream() {
    if (_impl) {
        BackupKbfStreamImpl* st = (BackupKbfStreamImpl*)_impl;
        if (st->inFile) st->inFile.close();
        if (st->shaInit) mbedtls_sha256_free(&st->shaCtx);
        delete st;
        _impl = nullptr;
    }
}

bool BackupKbfStream::begin(BackupMode mode, const String& passphrase, BackupResult& outErr,
                            BackupProgressCb progress) {
    if (_impl) {
        delete (BackupKbfStreamImpl*)_impl;
        _impl = nullptr;
    }
    _totalSize = 0;
    _filename = "";

    BackupKbfStreamImpl* st = new BackupKbfStreamImpl();
    if (!st) {
        outErr = BACKUP_ERR_INSUFFICIENT_STORAGE;
        return false;
    }
    st->progress = progress;

    collectFilesRecursive(LittleFS, "/", st->files);
    if (st->files.empty()) {
        delete st;
        outErr = BACKUP_ERR_NO_FILES;
        return false;
    }

    uint8_t masterKey[32];
    uint8_t salt[16] = {0};
    String saltHex = "";

    if (mode == BACKUP_MODE_DEVICE) {
        if (!CryptoEngine::getDeviceKey(masterKey)) {
            delete st;
            outErr = BACKUP_ERR_KEY_DERIVATION;
            return false;
        }
    } else {
        esp_fill_random(salt, sizeof(salt));
        saltHex = CryptoEngine::bytesToHex(salt, sizeof(salt));
        if (!CryptoEngine::pbkdf2HmacSha256(passphrase, salt, sizeof(salt), 10000, masterKey)) {
            delete st;
            outErr = BACKUP_ERR_KEY_DERIVATION;
            return false;
        }
    }

    CryptoEngine::deriveBackupSubkeys(masterKey, st->k_enc, st->k_mac);

    JsonDocument doc;
    doc["version"] = 1;
    doc["mode"] = (mode == BACKUP_MODE_DEVICE) ? "device" : "passphrase";
    if (mode == BACKUP_MODE_PASSPHRASE) doc["salt"] = saltHex;

    time_t now = time(nullptr);
    doc["timestamp"] = (uint32_t)now;
    char dateBuf[32];
    if (now > 100000) {
        struct tm timeinfo;
        localtime_r(&now, &timeinfo);
        strftime(dateBuf, sizeof(dateBuf), "%Y-%m-%d %H:%M:%S", &timeinfo);
    } else {
        snprintf(dateBuf, sizeof(dateBuf), "KryonOS Boot Session");
    }
    doc["date_str"] = dateBuf;

#if defined(LILYGO_T_DECK) || defined(BOARD_HAS_KEYBOARD)
    doc["board"] = "LilyGO T-Deck Plus";
#elif defined(CYD_ESP32_2432S028R)
    doc["board"] = "ESP32-2432S028R";
#else
    doc["board"] = "ESP32";
#endif
    doc["os_version"] = "3.0.0";
    doc["api_level"] = 3;
    doc["device_fingerprint"] = getDeviceFingerprint();
    doc["file_count"] = (int)st->files.size();

    size_t totalUncompressed = 0;
    size_t currentOffset = 0;
    JsonArray entries = doc["entries"].to<JsonArray>();

    st->origSizes.reserve(st->files.size());
    st->isEncList.reserve(st->files.size());

    for (const String& path : st->files) {
        JsonObject entry = entries.add<JsonObject>();
        entry["path"] = path;
        bool isEnc = path.startsWith("system/") || FileSystem::isSystemPath(("/" + path).c_str());
        entry["enc"] = isEnc;

        File f = LittleFS.open("/" + path, "r");
        size_t origSize = f ? f.size() : 0;
        if (f) f.close();

        st->origSizes.push_back(origSize);
        st->isEncList.push_back(isEnc);
        entry["orig_size"] = origSize;
        totalUncompressed += origSize;

        size_t storedSpan = isEnc ? (16 + origSize + (16 - (origSize % 16)) + 32) : (origSize + 32);
        if (isEnc) entry["ciphertext_size"] = origSize + (16 - (origSize % 16));
        entry["stored_span"] = storedSpan;
        entry["offset"] = currentOffset;
        currentOffset += storedSpan;
    }
    doc["total_uncompressed_bytes"] = totalUncompressed;

    String manifestJson;
    serializeJson(doc, manifestJson);
    uint32_t manifestLen = manifestJson.length();
    uint8_t manifestHmac[32];
    computeManifestHmac(st->k_mac, MAGIC_HEADER, manifestLen, (const uint8_t*)manifestJson.c_str(), manifestHmac);

    st->headerBuf.resize(12 + 4 + 32 + manifestLen);
    memcpy(st->headerBuf.data(), MAGIC_HEADER, 12);
    memcpy(st->headerBuf.data() + 12, &manifestLen, 4);
    memcpy(st->headerBuf.data() + 16, manifestHmac, 32);
    memcpy(st->headerBuf.data() + 48, manifestJson.c_str(), manifestLen);

    char baseName[48];
    if (now > 100000) {
        struct tm timeinfo;
        localtime_r(&now, &timeinfo);
        strftime(baseName, sizeof(baseName), "kryon_backup_%Y%m%d_%H%M%S.kbf", &timeinfo);
    } else {
        snprintf(baseName, sizeof(baseName), "kryon_backup_%lu.kbf", (unsigned long)millis());
    }
    _filename = String(baseName);
    _totalSize = st->headerBuf.size() + currentOffset;
    _impl = st;
    outErr = BACKUP_SUCCESS;
    return true;
}

int BackupKbfStream::available() {
    if (!_impl) return 0;
    BackupKbfStreamImpl* st = (BackupKbfStreamImpl*)_impl;
    if (st->headerPos < st->headerBuf.size()) return (int)(st->headerBuf.size() - st->headerPos);
    if (st->fileIdx < (int)st->files.size()) return 1;
    return 0;
}

int BackupKbfStream::read() {
    uint8_t b = 0;
    return (readBytes((char*)&b, 1) == 1) ? (int)b : -1;
}

int BackupKbfStream::peek() {
    return -1;
}

size_t BackupKbfStream::readBytes(char* buffer, size_t length) {
    if (!_impl || !buffer || length == 0) return 0;
    BackupKbfStreamImpl* st = (BackupKbfStreamImpl*)_impl;
    size_t written = 0;

    while (written < length) {
        esp_task_wdt_reset();
        if (st->headerPos < st->headerBuf.size()) {
            size_t avail = st->headerBuf.size() - st->headerPos;
            size_t n = std::min(avail, length - written);
            memcpy(buffer + written, st->headerBuf.data() + st->headerPos, n);
            st->headerPos += n;
            written += n;
            continue;
        }

        if (st->fileIdx >= (int)st->files.size()) break;

        if (!st->fileOpened) {
            if (st->progress) st->progress(st->fileIdx, (int)st->files.size(), st->files[st->fileIdx]);
            const String& path = st->files[st->fileIdx];
            size_t origSize = st->origSizes[st->fileIdx];
            bool isEnc = st->isEncList[st->fileIdx];

            if (isEnc) {
                std::vector<uint8_t> plain(origSize);
                File in = LittleFS.open("/" + path, "r");
                if (in && origSize > 0) {
                    size_t rd = in.read(plain.data(), origSize);
                    if (rd < origSize) memset(plain.data() + rd, 0, origSize - rd);
                }
                if (in) in.close();

                uint8_t iv[16];
                esp_fill_random(iv, 16);
                std::vector<uint8_t> cipher;
                CryptoEngine::aesCbcEncryptRaw(plain.data(), origSize, st->k_enc, iv, cipher);

                uint8_t fileHmac[32];
                mbedtls_md_context_t mdCtx;
                mbedtls_md_init(&mdCtx);
                mbedtls_md_setup(&mdCtx, mbedtls_md_info_from_type(MBEDTLS_MD_SHA256), 1);
                mbedtls_md_hmac_starts(&mdCtx, st->k_mac, 32);
                mbedtls_md_hmac_update(&mdCtx, iv, 16);
                mbedtls_md_hmac_update(&mdCtx, cipher.data(), cipher.size());
                mbedtls_md_hmac_finish(&mdCtx, fileHmac);
                mbedtls_md_free(&mdCtx);

                st->encBuf.resize(16 + cipher.size() + 32);
                memcpy(st->encBuf.data(), iv, 16);
                memcpy(st->encBuf.data() + 16, cipher.data(), cipher.size());
                memcpy(st->encBuf.data() + 16 + cipher.size(), fileHmac, 32);
                st->encPos = 0;
            } else {
                st->inFile = LittleFS.open("/" + path, "r");
                st->remPlain = origSize;
                mbedtls_sha256_init(&st->shaCtx);
                mbedtls_sha256_starts(&st->shaCtx, 0);
                st->shaInit = true;
                st->inTrailer = false;
                st->tailPos = 0;
            }
            st->fileOpened = true;
        }

        if (st->isEncList[st->fileIdx]) {
            size_t avail = st->encBuf.size() - st->encPos;
            size_t n = std::min(avail, length - written);
            if (n > 0) {
                memcpy(buffer + written, st->encBuf.data() + st->encPos, n);
                st->encPos += n;
                written += n;
            }
            if (st->encPos >= st->encBuf.size()) {
                std::vector<uint8_t>().swap(st->encBuf);
                st->fileOpened = false;
                st->fileIdx++;
            }
        } else {
            if (!st->inTrailer) {
                if (st->remPlain > 0) {
                    size_t n = std::min(st->remPlain, length - written);
                    size_t rd = st->inFile ? st->inFile.read((uint8_t*)(buffer + written), n) : 0;
                    if (rd < n) memset(buffer + written + rd, 0, n - rd);
                    mbedtls_sha256_update(&st->shaCtx, (const uint8_t*)(buffer + written), n);
                    st->remPlain -= n;
                    written += n;
                }
                if (st->remPlain == 0) {
                    if (st->inFile) st->inFile.close();
                    mbedtls_sha256_finish(&st->shaCtx, st->tailHash);
                    mbedtls_sha256_free(&st->shaCtx);
                    st->shaInit = false;
                    st->inTrailer = true;
                    st->tailPos = 0;
                }
            } else {
                size_t avail = 32 - st->tailPos;
                size_t n = std::min(avail, length - written);
                if (n > 0) {
                    memcpy(buffer + written, st->tailHash + st->tailPos, n);
                    st->tailPos += n;
                    written += n;
                }
                if (st->tailPos >= 32) {
                    st->fileOpened = false;
                    st->inTrailer = false;
                    st->fileIdx++;
                }
            }
        }
    }
    return written;
}

BackupResult BackupManager::estimateBackupSize(BackupMode mode, size_t& outArchiveBytes) {
    outArchiveBytes = 0;
    std::vector<String> files;
    collectFilesRecursive(LittleFS, "/", files);
    if (files.empty()) return BACKUP_ERR_NO_FILES;

    size_t payloadBytes = 0;
    for (const String& path : files) {
        bool isEnc = path.startsWith("system/") || FileSystem::isSystemPath(("/" + path).c_str());
        File f = LittleFS.open("/" + path, "r");
        size_t origSize = f ? f.size() : 0;
        if (f) f.close();
        payloadBytes += isEnc ? (16 + origSize + (16 - (origSize % 16)) + 32) : (origSize + 32);
    }
    // Conservative manifest estimate: ~160B per entry + 512B base header/HMAC
    (void)mode;
    outArchiveBytes = 512 + files.size() * 160 + payloadBytes;
    return BACKUP_SUCCESS;
}

BackupResult BackupManager::createBackupToBuffer(BackupMode mode, const String& passphrase,
                                                 uint8_t** outBuf, size_t* outSize,
                                                 String* outFilename, BackupProgressCb progress) {
    if (!outBuf || !outSize) return BACKUP_ERR_INSUFFICIENT_STORAGE;
    *outBuf = nullptr;
    *outSize = 0;

    BackupKbfStream stream;
    BackupResult err = BACKUP_SUCCESS;
    if (!stream.begin(mode, passphrase, err, progress)) return err;

    size_t total = stream.totalSize();
    uint8_t* buf = (uint8_t*)heap_caps_malloc(total, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!buf) return BACKUP_ERR_INSUFFICIENT_STORAGE;

    size_t off = 0;
    while (off < total) {
        size_t chunk = std::min((size_t)4096, total - off);
        size_t n = stream.readBytes((char*)(buf + off), chunk);
        if (n == 0) {
            free(buf);
            return BACKUP_ERR_FILE_INTEGRITY;
        }
        off += n;
    }

    *outBuf = buf;
    *outSize = total;
    if (outFilename) *outFilename = stream.filename();
    if (progress) progress(1, 1, "Done!");
    return BACKUP_SUCCESS;
}

int BackupManager::scanBackups(std::vector<BackupInfo>& outList) {
    outList.clear();
    if (!FileSystem::isSDMounted()) {
        if (!FileSystem::mountSD()) return 0;
    }

    String myFingerprint = getDeviceFingerprint();
    String myLegacyFingerprint = getLegacyDeviceFingerprint();

    auto scanDir = [&](const char* dirPath) {
        File dir = SD_CARD.open(dirPath);
        if (!dir || !dir.isDirectory()) return;

        File f = dir.openNextFile();
        while (f) {
            String name = f.name();
            if (!f.isDirectory() && name.endsWith(".kbf") && !name.endsWith("latest.kbf")) {
                String fullPath = String(dirPath);
                if (!fullPath.endsWith("/")) fullPath += "/";
                fullPath += name;

                File bkp = SD_CARD.open(fullPath, "r");
                if (bkp) {
                    char magic[13] = {0};
                    bkp.read((uint8_t*)magic, 12);
                    if (strcmp(magic, MAGIC_HEADER) == 0) {
                        uint32_t manifestLen = 0;
                        bkp.read((uint8_t*)&manifestLen, 4);

                        if (manifestLen > 0 && manifestLen <= 65536) {
                            bkp.seek(12 + 4 + 32); // skip magic + len + hmac to manifest json
                            std::vector<uint8_t> mBuf(manifestLen + 1);
                            bkp.read(mBuf.data(), manifestLen);
                            mBuf[manifestLen] = '\0';

                            JsonDocument doc;
                            if (!deserializeJson(doc, (const char*)mBuf.data())) {
                                BackupInfo info;
                                info.filename = name;
                                info.fullPath = fullPath;
                                info.dateStr = doc["date_str"] | "Unknown Date";
                                info.timestamp = doc["timestamp"] | 0;
                                info.board = doc["board"] | "Unknown Board";
                                info.osVersion = doc["os_version"] | "3.0.0";
                                const char* mStr = doc["mode"] | "device";
                                info.mode = (strcmp(mStr, "passphrase") == 0) ? BACKUP_MODE_PASSPHRASE : BACKUP_MODE_DEVICE;
                                info.fileCount = doc["file_count"] | 0;
                                info.totalBytes = doc["total_uncompressed_bytes"] | 0;

                                String devFp = doc["device_fingerprint"] | "";
                                info.isDeviceMatch = (devFp == myFingerprint || (!myLegacyFingerprint.isEmpty() && devFp == myLegacyFingerprint));

                                outList.push_back(info);
                            }
                        }
                    }
                    bkp.close();
                }
            }
            f = dir.openNextFile();
        }
    };

    scanDir("/backups");
    if (outList.empty()) scanDir("/");

    // Sort by timestamp descending (newest first). If timestamps match, sort by filename descending.
    std::sort(outList.begin(), outList.end(), [](const BackupInfo& a, const BackupInfo& b) {
        if (a.timestamp != b.timestamp) return a.timestamp > b.timestamp;
        return a.filename > b.filename;
    });

    return (int)outList.size();
}

bool BackupManager::getLatestBackup(BackupInfo& outInfo) {
    std::vector<BackupInfo> list;
    if (scanBackups(list) > 0) {
        outInfo = list[0];
        return true;
    }
    return false;
}

bool BackupManager::deleteBackup(const String& kbfPath) {
    if (!FileSystem::isSDMounted()) {
        if (!FileSystem::mountSD()) return false;
    }
    if (kbfPath.isEmpty() || !kbfPath.endsWith(".kbf")) return false;
    if (SD_CARD.exists(kbfPath)) {
        return SD_CARD.remove(kbfPath);
    }
    return false;
}

BackupResult BackupManager::restoreBackup(const String& kbfPath, const String& passphrase, BackupProgressCb progress) {
    File bkp;
    if (kbfPath.startsWith("/local/")) {
        String rel = kbfPath.substring(6); // strip "/local"
        bkp = LittleFS.open(rel.c_str(), "r");
    } else {
        if (!FileSystem::isSDMounted()) {
            if (!FileSystem::mountSD()) return BACKUP_ERR_NO_SD;
        }
        String sdPath = kbfPath.startsWith("/sd/") ? kbfPath.substring(3) : kbfPath;
        bkp = SD_CARD.open(sdPath.c_str(), "r");
    }
    if (!bkp) return BACKUP_ERR_FILE_NOT_FOUND;

    // 1. Read & verify Magic Header (12 bytes)
    char magic[13] = {0};
    bkp.read((uint8_t*)magic, 12);
    if (strcmp(magic, MAGIC_HEADER) != 0) {
        bkp.close();
        return BACKUP_ERR_INVALID_MAGIC;
    }

    // 2. Read Manifest Length (4 bytes) & Stored Manifest HMAC (32 bytes)
    uint32_t manifestLen = 0;
    bkp.read((uint8_t*)&manifestLen, 4);
    if (manifestLen == 0 || manifestLen > 65536) {
        bkp.close();
        return BACKUP_ERR_CORRUPT_HEADER;
    }

    uint8_t storedManifestHmac[32];
    bkp.read(storedManifestHmac, 32);

    // 3. Read Manifest JSON
    std::vector<uint8_t> mBuf(manifestLen + 1);
    bkp.read(mBuf.data(), manifestLen);
    mBuf[manifestLen] = '\0';

    // 4. Parse JSON
    JsonDocument doc;
    DeserializationError jsonErr = deserializeJson(doc, (const char*)mBuf.data());
    if (jsonErr) {
        bkp.close();
        return BACKUP_ERR_JSON_PARSE;
    }

    // 5. Derive Master Key & Subkeys
    const char* modeStr = doc["mode"] | "device";
    bool isPassphraseMode = (strcmp(modeStr, "passphrase") == 0);

    if (isPassphraseMode && passphrase.length() == 0) {
        bkp.close();
        return BACKUP_ERR_WRONG_PASSWORD;
    }

    uint8_t masterKey[32];
    uint8_t k_enc[32], k_mac[32];
    uint8_t calcHmac[32];
    bool verified = false;

    if (isPassphraseMode) {
        String saltHex = doc["salt"] | "";
        std::vector<uint8_t> saltBytes;
        if (!CryptoEngine::hexToBytes(saltHex, saltBytes) || saltBytes.size() != 16) {
            bkp.close();
            return BACKUP_ERR_KEY_DERIVATION;
        }
        if (!CryptoEngine::pbkdf2HmacSha256(passphrase, saltBytes.data(), saltBytes.size(), 10000, masterKey)) {
            bkp.close();
            return BACKUP_ERR_KEY_DERIVATION;
        }
        CryptoEngine::deriveBackupSubkeys(masterKey, k_enc, k_mac);
        computeManifestHmac(k_mac, MAGIC_HEADER, manifestLen, mBuf.data(), calcHmac);
        if (memcmp(calcHmac, storedManifestHmac, 32) == 0) {
            verified = true;
        }
    } else {
        // 1. Try Hardware Silicon Root Key (permanent, survives full flash erase)
        if (CryptoEngine::getDeviceKey(masterKey)) {
            CryptoEngine::deriveBackupSubkeys(masterKey, k_enc, k_mac);
            computeManifestHmac(k_mac, MAGIC_HEADER, manifestLen, mBuf.data(), calcHmac);
            if (memcmp(calcHmac, storedManifestHmac, 32) == 0) {
                verified = true;
            }
        }
        // 2. Fallback to Legacy NVS Key if available
        if (!verified) {
            uint8_t legacyKey[32];
            if (CryptoEngine::getLegacyNVSKey(legacyKey)) {
                CryptoEngine::deriveBackupSubkeys(legacyKey, k_enc, k_mac);
                computeManifestHmac(k_mac, MAGIC_HEADER, manifestLen, mBuf.data(), calcHmac);
                if (memcmp(calcHmac, storedManifestHmac, 32) == 0) {
                    verified = true;
                    Serial.println("[BackupManager] Verified backup using legacy NVS key fallback");
                }
            }
        }
    }

    // 6. Verify Manifest HMAC
    if (!verified) {
        bkp.close();
        if (isPassphraseMode) {
            return BACKUP_ERR_WRONG_PASSWORD; // Specifically wrong password entered!
        }
        return BACKUP_ERR_MANIFEST_HMAC; // Tamper detected or wrong device / password!
    }

    // 7. Pre-flight Storage Check
    size_t totalNeeded = doc["total_uncompressed_bytes"] | 0;
    size_t freeBytes = LittleFS.totalBytes() - LittleFS.usedBytes();
    if (freeBytes < totalNeeded + (32 * 1024)) {
        bkp.close();
        return BACKUP_ERR_INSUFFICIENT_STORAGE;
    }

    // 8. Stream & Extract Each Entry
    size_t streamBufSize = 4096;
    uint8_t* streamBuffer = allocStreamBuffer(streamBufSize);
    if (!streamBuffer) {
        bkp.close();
        return BACKUP_ERR_INSUFFICIENT_STORAGE;
    }

    JsonArray entries = doc["entries"].as<JsonArray>();
    int totalEntries = entries.size();
    int currentEntry = 0;

    size_t dataPayloadStart = 12 + 4 + 32 + manifestLen;
    bkp.seek(dataPayloadStart);

    for (JsonObject entry : entries) {
        String rawPath = entry["path"].as<String>();
        if (!isSafePath(rawPath)) {
            Serial.printf("[BackupManager] Security violation on entry path: '%s'\n", rawPath.c_str());
            freeStreamBuffer(streamBuffer);
            bkp.close();
            return BACKUP_ERR_SECURITY_VIOLATION;
        }

        // Normalize path to relative (strip any leading slashes)
        String path = rawPath;
        while (path.startsWith("/") || path.startsWith("\\")) {
            path = path.substring(1);
        }

        if (progress) progress(currentEntry++, totalEntries, path);
        esp_task_wdt_reset();

        bool isEnc = entry["enc"] | false;
        size_t origSize = entry["orig_size"] | 0;
        size_t storedSpan = entry["stored_span"] | 0;

        ensureParentDirsExist("/" + path);

        if (isEnc) {
            size_t cipherSize = entry["ciphertext_size"] | 0;
            if (cipherSize == 0 || (cipherSize % 16 != 0)) {
                freeStreamBuffer(streamBuffer);
                bkp.close();
                return BACKUP_ERR_FILE_INTEGRITY;
            }

            uint8_t iv[16];
            bkp.read(iv, 16);

            std::vector<uint8_t> cipher(cipherSize);
            bkp.read(cipher.data(), cipherSize);

            uint8_t storedFileHmac[32];
            bkp.read(storedFileHmac, 32);

            // Verify File HMAC
            uint8_t calcFileHmac[32];
            mbedtls_md_context_t mdCtx;
            mbedtls_md_init(&mdCtx);
            mbedtls_md_setup(&mdCtx, mbedtls_md_info_from_type(MBEDTLS_MD_SHA256), 1);
            mbedtls_md_hmac_starts(&mdCtx, k_mac, 32);
            mbedtls_md_hmac_update(&mdCtx, iv, 16);
            mbedtls_md_hmac_update(&mdCtx, cipher.data(), cipher.size());
            mbedtls_md_hmac_finish(&mdCtx, calcFileHmac);
            mbedtls_md_free(&mdCtx);

            if (memcmp(calcFileHmac, storedFileHmac, 32) != 0) {
                freeStreamBuffer(streamBuffer);
                bkp.close();
                return BACKUP_ERR_FILE_INTEGRITY;
            }

            // Decrypt Payload
            std::vector<uint8_t> plain;
            if (!CryptoEngine::aesCbcDecryptRaw(cipher.data(), cipherSize, k_enc, iv, plain)) {
                freeStreamBuffer(streamBuffer);
                bkp.close();
                return BACKUP_ERR_FILE_INTEGRITY;
            }

            File out = LittleFS.open("/" + path, FILE_WRITE);
            if (out) {
                if (!plain.empty()) out.write(plain.data(), plain.size());
                out.close();
            }
        } else {
            // Plaintext with SHA-256 Checksum Verification
            mbedtls_sha256_context shaCtx;
            mbedtls_sha256_init(&shaCtx);
            mbedtls_sha256_starts(&shaCtx, 0);

            File out = LittleFS.open("/" + path, FILE_WRITE);
            size_t remaining = origSize;

            while (remaining > 0) {
                size_t toRead = std::min(remaining, streamBufSize);
                size_t n = bkp.read(streamBuffer, toRead);
                if (n == 0) break;

                mbedtls_sha256_update(&shaCtx, streamBuffer, n);
                if (out) out.write(streamBuffer, n);
                remaining -= n;
            }
            if (out) out.close();

            uint8_t storedHash[32];
            bkp.read(storedHash, 32);

            uint8_t calcHash[32];
            mbedtls_sha256_finish(&shaCtx, calcHash);
            mbedtls_sha256_free(&shaCtx);

            if (memcmp(calcHash, storedHash, 32) != 0) {
                freeStreamBuffer(streamBuffer);
                bkp.close();
                return BACKUP_ERR_FILE_INTEGRITY;
            }
        }
    }

    freeStreamBuffer(streamBuffer);
    bkp.close();

    if (progress) progress(totalEntries, totalEntries, "Restore complete!");
    return BACKUP_SUCCESS;
}

void BackupManager::executeAtomicReboot(int countdownSec) {
    // Unmount LittleFS & SD cleanly
    LittleFS.end();
    SD_CARD.end();

    for (int i = countdownSec; i > 0; i--) {
        delay(1000);
    }
    esp_restart();
}
