#ifndef SETTINGS_UI_H
#define SETTINGS_UI_H

#include <TFT_eSPI.h>

class SettingsUI {
public:
    static void init(TFT_eSPI *tft);
    static void draw();
    static void handleTouch(uint16_t x, uint16_t y);
    static void handleKey(uint8_t bk);

    static void drawAbout();
    static void drawAboutLoading(int percent, const String& statusText);
    static void handleAboutTouch(uint16_t x, uint16_t y);

    static void drawConnections();
    static void handleConnectionsTouch(uint16_t x, uint16_t y);

    static void drawBluetooth();
    static void handleBluetoothTouch(uint16_t x, uint16_t y);

    static void drawGPSSettings();
    static void handleGPSSettingsTouch(uint16_t x, uint16_t y);

    static void drawWiFi();
    static void handleWiFiTouch(uint16_t x, uint16_t y);

    static void drawSavedNetworks();
    static void handleSavedNetworksTouch(uint16_t x, uint16_t y);

    static void drawApps();
    static void handleAppsTouch(uint16_t x, uint16_t y);

    static void drawManageApps();
    static void handleManageAppsTouch(uint16_t x, uint16_t y);
    static void handleManageAppsTouchMove(uint16_t x, uint16_t y);
    static void handleManageAppsTouchRelease();
    static void handleManageAppsKey(uint8_t bk);
    static void closeManageApps();

    static void drawDefaultHome();
    static void handleDefaultHomeTouch(uint16_t x, uint16_t y);

    static void drawPermissions();
    static void handlePermissionsTouch(uint16_t x, uint16_t y);
    static void closePermissions();

    static void drawTimeSettings();
    static void handleTimeTouch(uint16_t x, uint16_t y);

    static void drawTimeManual();
    static void handleTimeManualTouch(uint16_t x, uint16_t y);

    static void drawDisplay();
    static void handleDisplayTouch(uint16_t x, uint16_t y);

    static void drawKeyboard();
    static void handleKeyboardTouch(uint16_t x, uint16_t y);

    static void drawBattery();
    static void handleBatteryTouch(uint16_t x, uint16_t y);

    static uint8_t getDisplayBrightness();
    static uint16_t getDisplayTimeoutSec();
    static uint8_t getKeyboardBrightness();
    static void loadPreferences();
    static void feedKeyboardInput(char c);

    static void scanAndConnectWiFi();

    static void drawUpdater(bool isBootCheck = false);
    static void handleUpdaterTouch(uint16_t x, uint16_t y);
    static bool checkUpdateSilent();
    static void drawOTAProgress(int percent, size_t currentBytes, size_t totalBytes, float speedKBs, const String& status);
    static void drawOTAError(const String& errorMsg);

    static void drawBackup();
    static void handleBackupTouch(uint16_t x, uint16_t y);
    static void feedBackupKeyboard(char c);
    static void handleBackupKey(uint8_t bk);

private:
    static TFT_eSPI *tftInstance;
    static bool otaErrorShown;
};

#endif // SETTINGS_UI_H
