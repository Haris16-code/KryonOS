#ifndef LAUNCHER_UI_H
#define LAUNCHER_UI_H

#include <TFT_eSPI.h>
#include <Arduino.h>

class LauncherUI {
public:
    static void init(TFT_eSPI *tft);
    static void draw();
    static void updateStatusBar();
    static void tickAnimation();
    static bool isAnimatingOrDragging();
    static void handleTouch(uint16_t x, uint16_t y);
    static void handleTouchMove(uint16_t x, uint16_t y);
    static void handleTouchRelease();
    static void handleKey(uint8_t bk);
    static void requestRescan();
    static void scanLocalApps();
    static void freeRenderCache();
    static void drawGridPage(TFT_eSprite* spr, uint16_t* sprBuf, int sprW, int sprH, int page);
    static const uint16_t* getSystemAppIcon(const char* appId);
    static bool needsRescan;

private:
    static TFT_eSPI *tftInstance;

    static String appPaths[50];
    static String appNames[50];
    static String appIconPaths[50];
    static uint16_t appIconBg[50];
    static bool   appHasIconBg[50];
    static bool   appIsFolder[50];
    static int appCount;
    static int selectedIndex;
    static int currentPage;

    static void drawGridFrame(bool drawTopBar, bool drawDock = true);
    static void launchItem(int itemIdx);
};

#endif // LAUNCHER_UI_H
