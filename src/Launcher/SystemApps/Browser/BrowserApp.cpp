#include "BrowserApp.h"
#include "BrowserWasm.h"
#include "../../LauncherUI.h"
#include "../../../Runtime/wamr/WAMRRuntime.h"
#include "../../../Kernel/Services/IPCManager.h"
#include "../../../FileSystem/FileSystem.h"
#include "../../../Settings/TouchDriver.h"
#include <SD.h>
#include <esp_task_wdt.h>

extern int currentState;
extern int lastState;

void BrowserApp::launch(TFT_eSPI* tft) {
    if (!tft) return;

    currentState = 2; // STATE_RUN_APP
    LauncherUI::freeRenderCache();

    tft->fillScreen(TFT_BLACK);
    tft->setTextDatum(TL_DATUM);

    // Prioritize SD card for browser_data when available; otherwise fall back to LittleFS.
    bool sdAvailable = (SD_CARD.cardType() != CARD_NONE) && (FileSystem::getTotalSpace("/sd") > 0);
    const char* sandboxVirtualPath = sdAvailable ? "/sd/browser_data/main.wasm"
                                                 : "/local/browser_data/main.wasm";
    const char* dataDir = sdAvailable ? "/sd/browser_data" : "/local/browser_data";
    if (!FileSystem::exists(dataDir)) {
        FileSystem::mkdir(dataDir);
    }

    IPCManager::setCurrentAppId("com.kryonos.proxybrowser.wasm");

    const char* sdOverride    = "/sd/browser_data/main.wasm";
    const char* localOverride = "/local/browser_data/main.wasm";

    if (sdAvailable && FileSystem::exists(sdOverride)) {
        WAMRRuntime::runFile(sdOverride, tft);
    } else if (FileSystem::exists(localOverride)) {
        WAMRRuntime::runFile(localOverride, tft);
    } else {
        WAMRRuntime::runBuffer(BROWSER_WASM, BROWSER_WASM_LEN, sandboxVirtualPath, tft);
    }

    if (WAMRRuntime::wasProgrammaticExit()) {
        uint16_t ftx = 0, fty = 0;
        while (TouchDriver::getTouch(&ftx, &fty)) {
            delay(10);
            esp_task_wdt_reset();
        }
        currentState = 0;
        lastState = -1;
        return;
    }

    int16_t sw = tft->width();
    tft->fillRoundRect(sw - 40, 0, 40, 30, 5, TFT_RED);
    tft->setTextColor(TFT_WHITE, TFT_RED);
    tft->setTextDatum(MC_DATUM);
    tft->drawString("X", sw - 20, 15, 2);

    uint16_t ftx = 0, fty = 0;
    while (TouchDriver::getTouch(&ftx, &fty)) {
        delay(10);
        esp_task_wdt_reset();
    }
    delay(60);
    while (TouchDriver::getTouch(&ftx, &fty)) {
        delay(10);
        esp_task_wdt_reset();
    }
}
