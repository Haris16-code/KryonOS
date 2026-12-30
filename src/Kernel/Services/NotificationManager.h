#ifndef NOTIFICATION_MANAGER_H
#define NOTIFICATION_MANAGER_H

#include <Arduino.h>
#include <TFT_eSPI.h>

enum NotificationIconType {
    NOTIF_ICON_INFO = 0,
    NOTIF_ICON_WARNING = 1,
    NOTIF_ICON_ERROR = 2,
    NOTIF_ICON_SUCCESS = 3
};

enum NotificationState {
    NOTIF_STATE_IDLE = 0,
    NOTIF_STATE_SLIDE_IN = 1,
    NOTIF_STATE_DISPLAYING = 2,
    NOTIF_STATE_SLIDE_OUT = 3
};

struct NotificationItem {
    uint32_t id;
    char title[28];
    char message[52];
    uint8_t iconType;
    uint32_t durationMs;
    uint32_t displayStartTime;
    uint32_t animStartTime;
    int16_t currentY;
    uint8_t state;
    bool playSound;
};

class NotificationManager {
public:
    static const size_t MAX_NOTIFICATIONS = 4;
    static const int16_t CARD_X = 8;
    static const int16_t CARD_W = 224;
    static const int16_t CARD_H = 42;
    static const int16_t CARD_R = 6;
    static const int16_t RESTING_Y = 8;
    static const int16_t HIDDEN_Y = -44;
#if defined(DISP_HOR_RES) && (DISP_HOR_RES > 320)
    static const int16_t SHADOW_W = DISP_HOR_RES; // the card is centred, so the whole width is kept
#else
    static const int16_t SHADOW_W = 320;
#endif
    static const int16_t SHADOW_H = 64;

    static void init();
    static void begin(TFT_eSPI* tft); // An app starts. The screen is black.
    static void end();                // It has ended: clears all notifications and frees the memory.
    static int post(const String& title, const String& message, const String& iconStr = "info", uint32_t durationMs = 3000, bool playSound = false);
    static bool dismiss(uint32_t id);
    static void clearAll();
    static void updateAndRender(TFT_eSPI* tft);
    static void wait(TFT_eSPI* tft, uint32_t ms); // delay() for apps: the card goes on moving meanwhile
    static bool hasActiveNotification();

    // The card slides over whatever the app shows, and that has to come back behind it. So the shadow sprite always holds
    // the top SHADOW_H rows of the screen. Everything that is drawn directly to the display is drawn into it as well.
    static TFT_eSprite* getShadowSprite(TFT_eSPI* tft = nullptr);
    // The same for something whose first row is "top". nullptr: nothing to do, because it is further down or no app runs.
    // On a board without PSRAM the sprite may not exist either. It takes 40 KB, and this function does not create it.
    static TFT_eSprite* shadowFrom(int32_t top);

    // A frame of w x h pixels is about to be sent to x, y on the display: keeps the part that the card covers, then draws
    // the card into the frame. So it has to be a copy, not the sprite in which the app draws its next picture.
    static void compositeInto(uint16_t* frame, int16_t x, int16_t y, int16_t w, int16_t h);
    // Sends a sprite (or its first rows) with the card over it. The sprite itself is unchanged afterwards.
    static void compositeAndPush(TFT_eSPI* tft, TFT_eSprite* srcSpr, int16_t dstX, int16_t dstY, int16_t rows = 0);

private:
    static NotificationItem s_queue[MAX_NOTIFICATIONS];
    static size_t s_count;
    static uint32_t s_nextId;
    static TFT_eSPI* s_lastTft;
    static TFT_eSprite* s_cardSprite;
    static TFT_eSprite* s_shadowSprite;
    static bool s_drawnOver; // the app may have drawn over the card

    // Pixels in memory and their place on the screen. From one row to the next it is "stride" pixels.
    struct Picture {
        uint16_t* pixels;
        int16_t x, y, w, h, stride;
    };

    static void ensureSprites(TFT_eSPI* tft);
    static Picture card();
    static Picture belowCard();
    static void copyCommonPart(const Picture& from, const Picture& to);
    static void drawRows(TFT_eSPI* tft, int16_t from, int16_t to);
    static void renderSpriteContent(const NotificationItem& item);
    static void advanceQueue(TFT_eSPI* tft);
};

#endif // NOTIFICATION_MANAGER_H

