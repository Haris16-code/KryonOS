#ifndef FILE_SYSTEM_H
#define FILE_SYSTEM_H

#include <Arduino.h>
#include <FS.h>
#include <LittleFS.h>
#include <SPI.h>
#include "SDCard.h"

struct FileEntry {
    String name;
    String path;
    bool isDir;
};

class FileSystem {
public:
    static bool init();
    static File openFile(const char* path, const char* mode = "r");
    static String readTextFile(const char* path);
    static bool writeTextFile(const char* path, const char* content);
    static bool exists(const char* path);
    static int listDir(const char* dirPath, String* resultFiles, int maxFiles);
    static int listDirectory(const char* dirPath, FileEntry* entries, int maxEntries);
    static bool copyFile(const char* srcPath, const char* dstPath);
    static bool copyDirectory(const char* srcDir, const char* destDir, void (*progressCb)(int current, int total) = nullptr);
    static int countFilesInDir(const char* dirPath);
    static String parseJsonValue(const String& json, const char* key);
    static bool deleteFile(const char* path);
    static bool formatLittleFS();
    static bool readCalData(uint16_t* calData);
    static bool writeCalData(uint16_t* calData);
    
    // Mutex Synchronization
    static void lock();
    static void unlock();

    // Directory Operations
    static bool mkdir(const char* path);
    static bool rmdir(const char* path, bool recursive = false, int depth = 0);
    static bool isDirectory(const char* path);
    static bool isFile(const char* path);
    
    // Advanced File Operations
    static bool appendTextFile(const char* path, const char* content);
    static bool renameFile(const char* pathFrom, const char* pathTo);
    static size_t getFileSize(const char* path);
    static time_t getLastModified(const char* path);
    
    // Metrics
    static uint64_t getTotalSpace(const char* drive);
    static uint64_t getUsedSpace(const char* drive);
    static uint64_t getFreeSpace(const char* drive);
    
    // Security & Protected Paths
    static bool isSystemPath(const char* path);
    static void migrateSystemFiles();
    
    // Cryptography
    static String getFileMD5(const char* path);
    
    // Mounting/Formatting
    static bool isSDMounted();
    static bool mountSD();
    static void unmountSD();
    static bool formatSD();
};

struct FSLockGuard {
    FSLockGuard() { FileSystem::lock(); }
    ~FSLockGuard() { FileSystem::unlock(); }
};

#endif // FILE_SYSTEM_H
