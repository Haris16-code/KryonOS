#ifndef KRYON_CLOUD_UI_H
#define KRYON_CLOUD_UI_H

#include <Arduino.h>
#include <TFT_eSPI.h>
#include "KryonCloudManager.h"
#include "KryonCloudAI.h"

enum CloudUISubState {
    CLOUD_STATE_PAIRING = 0,
    CLOUD_STATE_OVERVIEW,
    CLOUD_STATE_KRYON_AI,
    CLOUD_STATE_KRYON_BEAM,
    CLOUD_STATE_STORAGE,
    CLOUD_STATE_LIMITS,
    CLOUD_STATE_BAN_STATUS
};

struct AIChatTurn {
    String prompt;
    String response;
    bool isStreaming;
};

struct SentBeamItem {
    String targetHandle;
    String content;
    String msgType;
};

class KryonCloudUI {
public:
    static void init(TFT_eSPI *tft);
    static void draw();
    static void handleTouch(uint16_t x, uint16_t y);
    static void handleTouchMove(uint16_t x, uint16_t y);
    static void handleTouchRelease();
    static void handleKey(uint8_t bk);
    static void tickAnimation();
    static bool isAnimatingOrDragging();
    static void freeRenderCache();
    static void loop();
    static void resetToHome();

private:
    static TFT_eSPI *tftInstance;
    static CloudUISubState currentSubState;
    static int selectedIndex;
    static int scrollOffset;
    static unsigned long lastWaitPollTime;

    // Pairing Wizard Variables
    static String activePairingCode;
    static String activePairingId;
    static String activeChallenge;
    static int pairingExpiresIn;
    static bool isWaitingForClaim;
    static unsigned long pairingStartTime;

    // KryonBeam Variables
    static std::vector<BeamMessage> cachedBeamMessages;
    static std::vector<BeamMessage> cachedPublicMessages;
    static std::vector<SentBeamItem> sentBeamHistory;
    static bool beamInboxLoaded;
    static bool beamPublicLoaded;
    static bool beamPublicScope;
    static String beamTargetHandle;
    static int beamMsgTypeIndex;
    static String beamContent;
    static String beamStatusToast;
    static unsigned long beamStatusToastTime;

    // Storage Explorer Variables
    static std::vector<CloudFileItem> cachedSharedFiles;
    static std::vector<CloudFileItem> cachedDeviceFiles;
    static bool manifestLoaded;
    static bool storageScopeDevice;
    static String storageStatusToast;
    static unsigned long storageStatusToastTime;

    // KryonAI Variables
    static std::vector<AIChatTurn> aiChatHistory;
    static String aiConsolePrompt;
    static String aiConsoleResponse;
    static bool aiStreamingActive;
    static int aiRemainingTokens;

    // Ban Status Variables
    static CloudBanStatus cachedBanStatus;

    // Draw Subscreens
    static void drawTopNav();
    static void drawPairingScreen();
    static void drawOverviewScreen();
    static void drawKryonAIScreen();
    static void drawBeamScreen();
    static void drawStorageScreen();
    static void drawLimitsScreen();
    static void drawBanStatusScreen();

    // Touch Subscreens
    static void handleTopNavTouch(uint16_t x, uint16_t y);
    static void handlePairingTouch(uint16_t x, uint16_t y);
    static void handleOverviewTouch(uint16_t x, uint16_t y);
    static void handleKryonAITouch(uint16_t x, uint16_t y);
    static void handleBeamTouch(uint16_t x, uint16_t y);
    static void handleStorageTouch(uint16_t x, uint16_t y);
    static void handleLimitsTouch(uint16_t x, uint16_t y);
    static void handleBanStatusTouch(uint16_t x, uint16_t y);

    // Helpers
    static void startPairingInit();
    static void showLoadingScreen(const String& status, int progressPct);
};

#endif // KRYON_CLOUD_UI_H
