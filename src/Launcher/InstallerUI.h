#ifndef INSTALLER_UI_H
#define INSTALLER_UI_H

#include <TFT_eSPI.h>
#include <Arduino.h>
#include <vector>
#include "../FileSystem/FileSystem.h"

struct AppMetadata {
    String name;
    String packageName;
    String version;
    int api;
    String author;
    String type;
    String category;
    String description;
    String changelog;
    String folderPath; // Full path to the app folder (e.g. /sd/Downloads/Calculator/)
    std::vector<String> permissions;
    bool valid;
};

class InstallerUI {
private:
    static TFT_eSPI *tftInstance;
    // The lists are there while this page is open. Each has room for MAX_FILES entries.
    static const int MAX_FILES = 200;
    static FileEntry* files;
    static int fileCount;
    static String currentPath;
    
    // Scrolling states
    static int scrollOffset;
    static int selectedIndex;
    
    static String selectedFile;
    static bool showActionDialog;
    
    // App metadata cache for display names on root items
    static String* displayNames;
    static bool* isAppPackage;

    static void scanSD();
    static void drawFileList();
    static void drawActionDialog();
    static void drawHelp();
    static void drawInstallProgress(int current, int total);
    static AppMetadata parseAppJson(const String& folderPath);
    static void performInstall(const String& srcFolder, const String& appName, bool overwrite);

public:
    static String autoInstallPath;
    static int overrideInstallTarget; // 0: default setting, 1: force SD, 2: force LFS
    static void init(TFT_eSPI *tft);
    static void draw();
    static void handleTouch(uint16_t x, uint16_t y);
    static void handleKey(uint8_t key);
    static void close(); // another page is shown
};

#endif // INSTALLER_UI_H
