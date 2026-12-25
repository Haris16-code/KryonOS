#ifndef WAMR_BINDINGS_H
#define WAMR_BINDINGS_H

#include <Arduino.h>
#include <TFT_eSPI.h>
#include <vector>
#include "../iwasm/include/wasm_export.h"

struct HomeLauncherInfo {
    String id;
    String name;
    String description;
    String entryPath;
};

class WAMRBindings {
public:
    static void registerAll(TFT_eSPI* tft);
    static void cleanup();
    static void setSandboxRoot(const String& root);
    static String getSandboxRoot();
    static void setActiveFilePath(const char* path);
    static String getActiveFilePath();
    static TFT_eSPI* getTFT() { return s_tft; }
    static TFT_eSprite* getActiveSprite();
    static void waitForDisplay(); // JSBindings::waitForDisplay() waits for both runtimes
    static bool checkSandboxPath(const char* rawPath, String& outResolved);

    // Home Launcher Role Registry (WAMR .wasm only)
    static String getDefaultHomeId();
    static void setDefaultHomeId(const String& id);
    static bool resolveHomeLauncherPath(String& outPath);
    static void scanHomeLaunchers(std::vector<HomeLauncherInfo>& outList);
    static bool promptSetHomeLauncher(const String& appId, const String& appName);
    static bool isCallerHomeLauncher();
    static void refreshCallerHomeRole();
    static void setPendingLaunch(const String& target, const String& argsJson);
    static bool consumePendingLaunch(String& outTarget, String& outArgsJson);
    static void precacheAppsList();
    static void invalidateAppsCache();

private:
    static TFT_eSPI* s_tft;
    static TFT_eSprite* s_sprite;
    static bool s_useSprite;
    static String s_sandboxRoot;
    static String s_activeFilePath;

    // Subsystem registration helpers
    static void registerCoreSymbols();
    static void registerHardwareSymbols();
    static void registerDisplaySymbols();
    static void registerSystemSymbols();
    static void registerEngineSymbols();
    static void registerHomeSymbols();

    friend void wamr_display_cleanup();
    friend void wamr_system_cleanup();
    friend void wamr_engines_cleanup();
};

#endif // WAMR_BINDINGS_H
