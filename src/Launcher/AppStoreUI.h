#ifndef APP_STORE_UI_H
#define APP_STORE_UI_H

#include <Arduino.h>
#include <TFT_eSPI.h>

#define APPSTORE_MAX_APPS       80
#define APPSTORE_MAX_CATEGORIES 20
#define APPSTORE_MAX_FILES      32

struct AppStoreFileEntry {
    char path[64];
    uint32_t size;
    char sha256[65];
};

// Plain-old-data struct stored entirely in PSRAM (0 bytes Internal DRAM)
struct AppStoreItem {
    char id[40];
    char packageName[48];
    char name[40];
    char runtime[8];        // "js" or "wamr"
    char category[20];
    int  api;
    char baseUrl[144];
    uint8_t catUrlIdx;      // Index into categoryUrls[]
    char metaRel[24];
    char appRel[32];
    char metaSha256[65];
    char appSha256[65];
    int  fileCount;
    uint32_t totalSize;
    char description[200];
    char author[24];
    char version[16];
    char changelog[128];
    bool metaLoaded;
    bool installed;
    char installedVersion[16];
    bool hasUpdate;
};

class AppStoreUI {
public:
    static void init(TFT_eSPI *tft);
    static void draw();
    static void handleTouch(uint16_t x, uint16_t y);
    static void handleTouchMove(uint16_t x, uint16_t y);
    static void handleTouchRelease();
    static void handleKey(uint8_t bk);
    static void requestRescan();   // an app was installed or deleted: the next draw() looks which ones are there

    // States:
    // 0: Unified Browse Screen (Explore / Updates / My)
    // 1: App Detail Screen
    // 2: Dialog (Error / Info)
    // 3: Storage Fallback Prompt (Yes SD / No)
    static int storeState;
    static bool isUpdateMode;

private:
    static TFT_eSPI *tftInstance;

    // Unified Catalog (PSRAM-backed)
    static AppStoreItem* catalogApps;
    static int catalogCount;
    static bool catalogLoaded;
    static bool needsRescan;

    // Discovered unique categories (sorted) & category JSON URLs
    static String allCategories[APPSTORE_MAX_CATEGORIES];
    static int allCategoryCount;
    static String categoryUrls[APPSTORE_MAX_CATEGORIES * 2];
    static int categoryUrlCount;

    // Filtered view indices into catalogApps
    static int filteredIndices[APPSTORE_MAX_APPS];
    static int filteredCount;

    // Selected App's file manifest (loaded on-demand for Detail / Install)
    static AppStoreFileEntry* selectedFiles; // room for APPSTORE_MAX_FILES, allocated together with the catalog
    static int selectedFileCount;

    // Browse UI State
    static int activeTab;       // 0: Explore, 1: Updates, 2: My
    static int runtimeFilter;   // 0: All, 1: WAMR, 2: JS
    static int categoryFilter;  // 0: All, 1..N: allCategories[i-1]
    static int catPillOffset;   // Horizontal scroll offset for category pills
    static String searchQuery;
    static int selectedIndex;
    static int scrollOffset;
    static int selectedAppIdx;  // Index in catalogApps
    static int detailScroll;

    // Modal / Dialog State
    static String dialogMessage;
    static String storagePromptLine1;
    static String storagePromptLine2;
    static String storagePromptQuestion;
    static int pendingStorageAction; // 0: none, 1: single install/update, 2: update all
    static int pendingStorageAppIdx;
    static int lastDrawnState;
    static TFT_eSPI* drawTarget();
    static void flushSprite();

    // Helpers
    static String getMetaUrl(const AppStoreItem& item);
    static String getAppUrl(const AppStoreItem& item);
    static String getCategoryUrl(const AppStoreItem& item);
    static void drawBrowse();
    static void drawDetail();
    static void drawDialog();
    static void drawStoragePrompt();
    static void drawSearchIcon(int x, int y, uint16_t col);
    static void drawRefreshIcon(int x, int y, uint16_t col);
    static void drawCheckIcon(int x, int y, uint16_t col);
    static void drawInstallModal(const String& appName, int fileIdx, int totalFiles,
                                 const String& curPath, uint32_t dlBytes, uint32_t totalBytes,
                                 const bool* verifiedFlags, int maxShow);

    // Data & Filtering
    static void ensureCatalogAllocated();
    static void freeCatalog();
    static void rebuildFilterList();
    static void scanInstalledApps();
    static int  countUpdates();
    static bool syncStoreCatalog();
    static bool fetchRootAndCategories();
    static bool loadAppDetails(int catIdx);
    static bool loadAppFilesManifest(int catIdx);
    static int  compareVersions(const String& v1, const String& v2);
    static String formatSizeKB(uint64_t bytes);

    // Networking & Install
    static bool downloadFile(const String& url, const String& destPath, const String& loadingMsg,
                             bool modalMode = false, uint32_t* outCancelFlag = nullptr,
                             uint32_t baseBytes = 0, uint32_t totalBytes = 0,
                             const String& appName = "", int fileIdx = 0, int totalFiles = 0,
                             const String& curPath = "", const bool* verifiedFlags = nullptr);
    static bool ensureParentDirs(const String& fullPath);
    static void cleanupDir(const String& dirPath);
    static void performInstall(int catIdx, bool skipStorageCheck = false);
    static void performUpdateAll(bool forceMoveLfsToSd = false, bool skipStorageCheck = false);
    static bool checkStorageForApp(int catIdx);
    static bool checkStorageForUpdateAll();
    static bool installSingleAppDirect(int catIdx, bool useInstallerUI, bool forceMoveToSD = false);
    static void launchInstalledApp(int catIdx);
    static void uninstallApp(int catIdx);
};

#endif // APP_STORE_UI_H
