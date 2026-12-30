#include "NotificationManager.h"
#include "../../Hal/PWM/PWMEngine.h"
#include "../../Hal/Audio/AudioEngine.h"
#include "../../Runtime/JSBindings.h"

// ── Static member definitions ────────────────────────────────────────────────
NotificationItem NotificationManager::s_queue[NotificationManager::MAX_NOTIFICATIONS];
size_t NotificationManager::s_count = 0;
uint32_t NotificationManager::s_nextId = 1;
TFT_eSPI* NotificationManager::s_lastTft = nullptr;
TFT_eSprite* NotificationManager::s_cardSprite = nullptr;
TFT_eSprite* NotificationManager::s_shadowSprite = nullptr;
bool NotificationManager::s_drawnOver = false;

// ── Init ─────────────────────────────────────────────────────────────────────
void NotificationManager::init() {
    clearAll();
}

void NotificationManager::begin(TFT_eSPI* tft) {
    end();
    s_lastTft = tft;
    if (psramFound()) ensureSprites(tft); // without PSRAM only when they are needed
}

void NotificationManager::end() {
    clearAll();
    for (TFT_eSprite** sprite : { &s_cardSprite, &s_shadowSprite }) {
        if (*sprite) (*sprite)->deleteSprite();
        delete *sprite;
        *sprite = nullptr;
    }
}

TFT_eSprite* NotificationManager::getShadowSprite(TFT_eSPI* tft) {
    if (tft) s_lastTft = tft;
    if (!s_shadowSprite && s_lastTft) {
        ensureSprites(s_lastTft);
    }
    s_drawnOver = true;
    return s_shadowSprite;
}

TFT_eSprite* NotificationManager::shadowFrom(int32_t top) {
    if (top >= SHADOW_H || !s_shadowSprite) return nullptr;
    s_drawnOver = true;
    return s_shadowSprite;
}

// ── Sprite allocation ────────────────────────────────────────────────────────
void NotificationManager::ensureSprites(TFT_eSPI* tft) {
    if (!tft) return;
    s_lastTft = tft;

    if (!s_cardSprite) {
        s_cardSprite = new TFT_eSprite(tft);
        if (s_cardSprite) {
            void* buf = s_cardSprite->createSprite(CARD_W, CARD_H);
            if (!buf) {
                delete s_cardSprite;
                s_cardSprite = nullptr;
            }
        }
    }

    if (!s_shadowSprite) {
        s_shadowSprite = new TFT_eSprite(tft);
        if (s_shadowSprite) {
            void* buf = s_shadowSprite->createSprite(SHADOW_W, SHADOW_H);
            if (buf) {
                s_shadowSprite->fillSprite(TFT_BLACK);
            } else {
                delete s_shadowSprite;
                s_shadowSprite = nullptr;
            }
        }
    }
}

// ── Compositing ──────────────────────────────────────────────────────────────
// All pixels here have the byte order of the display, like the pixels of a 16-bit sprite.
NotificationManager::Picture NotificationManager::card() {
    const bool there = hasActiveNotification() && s_cardSprite;
    return { there ? (uint16_t*)s_cardSprite->getPointer() : nullptr,
             belowCard().x, s_queue[0].currentY, CARD_W, CARD_H, CARD_W };
}

// The part of the shadow sprite that the card can cover, from the edge of the screen to where it rests
NotificationManager::Picture NotificationManager::belowCard() {
    const int16_t x = max((int32_t)CARD_X, s_lastTft ? (int32_t)(s_lastTft->width() - CARD_W) / 2 : 0);
    uint16_t* shadow = s_shadowSprite ? (uint16_t*)s_shadowSprite->getPointer() : nullptr;
    return { shadow ? shadow + x : nullptr, x, 0, CARD_W, RESTING_Y + CARD_H, SHADOW_W };
}

void NotificationManager::copyCommonPart(const Picture& from, const Picture& to) {
    if (!from.pixels || !to.pixels) return;
    const int16_t left = max(from.x, to.x), right = min(from.x + from.w, to.x + to.w);
    const int16_t top = max(from.y, to.y), bottom = min(from.y + from.h, to.y + to.h);
    if (left >= right) return;
    for (int16_t y = top; y < bottom; y++) {
        memcpy(to.pixels + (int32_t)(y - to.y) * to.stride + left - to.x,
               from.pixels + (int32_t)(y - from.y) * from.stride + left - from.x, (size_t)(right - left) * sizeof(uint16_t));
    }
}

void NotificationManager::compositeInto(uint16_t* frame, int16_t x, int16_t y, int16_t w, int16_t h) {
    const Picture picture = { frame, x, y, w, h, w };
    copyCommonPart(picture, belowCard());
    copyCommonPart(card(), picture);
}

void NotificationManager::compositeAndPush(TFT_eSPI* tft, TFT_eSprite* srcSpr, int16_t dstX, int16_t dstY, int16_t rows) {
    if (!tft || !srcSpr) return;
    const int16_t w = srcSpr->width();
    const int16_t h = (rows > 0) ? min(rows, (int16_t)srcSpr->height()) : (int16_t)srcSpr->height();
    const bool composite = (srcSpr->getColorDepth() == 16) && s_shadowSprite;
    const Picture sprite = { composite ? (uint16_t*)srcSpr->getPointer() : nullptr, dstX, dstY, w, h, w };

    if (composite) compositeInto(sprite.pixels, dstX, dstY, w, h);
    else s_drawnOver = true; // the next update draws the card over it
    tft->startWrite();
    srcSpr->pushSprite(dstX, dstY, 0, 0, w, h);
    tft->endWrite();
    if (hasActiveNotification()) copyCommonPart(belowCard(), sprite); // take the card out of the sprite again
}

// Draws the rows between "from" and "to" where the card is or was: what the app shows, and the card over it. Each row is
// sent only once, so nothing flickers.
void NotificationManager::drawRows(TFT_eSPI* tft, int16_t from, int16_t to) {
    if (!tft) return;
    JSBindings::waitForDisplay(); // the last frame may still be on its way to the display
    s_lastTft = tft;

    uint16_t pixels[CARD_W];
    Picture row = { pixels, belowCard().x, 0, CARD_W, 1, CARD_W };
    const bool swapped = tft->getSwapBytes();
    tft->setSwapBytes(false);
    tft->startWrite();
    for (row.y = max(from, (int16_t)0); row.y < to; row.y++) {
        memset(pixels, 0, sizeof(pixels));
        copyCommonPart(belowCard(), row);
        copyCommonPart(card(), row);
        tft->pushImage(row.x, row.y, row.w, 1, pixels);
    }
    tft->endWrite();
    tft->setSwapBytes(swapped);
}

// ── Render card content into the sprite (only on new notification) ──────────
void NotificationManager::renderSpriteContent(const NotificationItem& item) {
    if (!s_cardSprite) return;

    uint16_t bgColor = 0x10A2;
    uint16_t borderColor = 0x4208;
    uint16_t badgeColor = 0x07FF;
    const char* badgeText = "i";

    switch (item.iconType) {
        case NOTIF_ICON_SUCCESS:
            borderColor = 0x07E0; badgeColor = 0x07E0; badgeText = "V"; break;
        case NOTIF_ICON_WARNING:
            borderColor = 0xFFE0; badgeColor = 0xFFE0; badgeText = "!"; break;
        case NOTIF_ICON_ERROR:
            borderColor = 0xF800; badgeColor = 0xF800; badgeText = "X"; break;
        default:
            borderColor = 0x07FF; badgeColor = 0x07FF; badgeText = "i"; break;
    }

    s_cardSprite->fillRoundRect(0, 0, CARD_W, CARD_H, CARD_R, bgColor);
    s_cardSprite->drawRoundRect(0, 0, CARD_W, CARD_H, CARD_R, borderColor);

    // Accent badge circle
    s_cardSprite->fillCircle(16, 21, 10, badgeColor);
    s_cardSprite->setTextColor(TFT_BLACK, badgeColor);
    s_cardSprite->setTextDatum(MC_DATUM);
    s_cardSprite->drawString(badgeText, 16, 21, 2);

    // Title
    s_cardSprite->setTextDatum(TL_DATUM);
    s_cardSprite->setTextColor(TFT_WHITE, bgColor);
    s_cardSprite->drawString(item.title, 34, 6, 2);

    // Message
    s_cardSprite->setTextColor(0xBDD7, bgColor);
    s_cardSprite->drawString(item.message, 34, 24, 1);
}

// ── Post a notification ─────────────────────────────────────────────────────
int NotificationManager::post(const String& title, const String& message, const String& iconStr, uint32_t durationMs, bool playSound) {
    if (s_count >= MAX_NOTIFICATIONS) return -1;

    size_t idx = s_count;
    s_queue[idx].id = s_nextId++;
    if (s_nextId == 0) s_nextId = 1;

    strncpy(s_queue[idx].title, title.c_str(), sizeof(s_queue[idx].title) - 1);
    s_queue[idx].title[sizeof(s_queue[idx].title) - 1] = '\0';

    strncpy(s_queue[idx].message, message.c_str(), sizeof(s_queue[idx].message) - 1);
    s_queue[idx].message[sizeof(s_queue[idx].message) - 1] = '\0';

    if (iconStr.equalsIgnoreCase("warning") || iconStr.equalsIgnoreCase("warn")) {
        s_queue[idx].iconType = NOTIF_ICON_WARNING;
    } else if (iconStr.equalsIgnoreCase("error") || iconStr.equalsIgnoreCase("danger")) {
        s_queue[idx].iconType = NOTIF_ICON_ERROR;
    } else if (iconStr.equalsIgnoreCase("success") || iconStr.equalsIgnoreCase("ok")) {
        s_queue[idx].iconType = NOTIF_ICON_SUCCESS;
    } else {
        s_queue[idx].iconType = NOTIF_ICON_INFO;
    }

    s_queue[idx].durationMs = constrain(durationMs, 500, 15000);
    s_queue[idx].state = NOTIF_STATE_SLIDE_IN;
    s_queue[idx].currentY = HIDDEN_Y;
    s_queue[idx].animStartTime = millis();
    s_queue[idx].displayStartTime = 0;
    s_queue[idx].playSound = playSound;

    // If this is the FIRST notification, ensure sprites & render card
    if (idx == 0 && s_lastTft) {
        ensureSprites(s_lastTft);
        renderSpriteContent(s_queue[0]);
    }

    s_count++;

    if (playSound) {
#if defined(BOARD_SOUND_IN_BOARD_LAYER)
        if (!AudioEngine::isPlaying()) AudioEngine::playTone(2200, 80, 60); // music goes on
#elif defined(BUZZER_PIN)
        if (!PWMEngine::isReservedPin(BUZZER_PIN)) {
            PWMEngine::setTone(BUZZER_PIN, 2200, 80);
        }
#else
        if (!PWMEngine::isReservedPin(19)) {
            PWMEngine::setTone(19, 2200, 80);
        }
#endif
    }

    Serial.printf("[Notification] Enqueued #%u: '%s' - '%s' (%ums)\n",
                  s_queue[idx].id, s_queue[idx].title, s_queue[idx].message, s_queue[idx].durationMs);
    return s_queue[idx].id;
}

// ── Dismiss a specific notification ─────────────────────────────────────────
bool NotificationManager::dismiss(uint32_t id) {
    if (s_count == 0) return false;

    for (size_t i = 0; i < s_count; i++) {
        if (s_queue[i].id == id) {
            if (i == 0) {
                // Active notification: trigger slide-out
                if (s_queue[0].state != NOTIF_STATE_SLIDE_OUT && s_queue[0].state != NOTIF_STATE_IDLE) {
                    s_queue[0].state = NOTIF_STATE_SLIDE_OUT;
                    s_queue[0].animStartTime = millis();
                }
            } else {
                // Queued notification: remove from queue
                for (size_t j = i; j < s_count - 1; j++) {
                    s_queue[j] = s_queue[j + 1];
                }
                s_count--;
            }
            return true;
        }
    }
    return false;
}

// ── Clear all notifications ─────────────────────────────────────────────────
void NotificationManager::clearAll() {
    const bool shown = hasActiveNotification();
    for (size_t i = 0; i < MAX_NOTIFICATIONS; i++) {
        s_queue[i].id = 0;
        s_queue[i].state = NOTIF_STATE_IDLE;
        s_queue[i].currentY = HIDDEN_Y;
    }
    s_count = 0;
    if (shown) drawRows(s_lastTft, 0, RESTING_Y + CARD_H);
}

bool NotificationManager::hasActiveNotification() {
    return (s_count > 0 && s_queue[0].state != NOTIF_STATE_IDLE);
}

// ── Advance queue to next notification ──────────────────────────────────────
void NotificationManager::advanceQueue(TFT_eSPI* tft) {
    if (s_count == 0) return;

    for (size_t i = 0; i < s_count - 1; i++) {
        s_queue[i] = s_queue[i + 1];
    }
    s_count--;

    if (s_count > 0) {
        // Start next notification
        s_queue[0].state = NOTIF_STATE_SLIDE_IN;
        s_queue[0].currentY = HIDDEN_Y;
        s_queue[0].animStartTime = millis();
        s_queue[0].displayStartTime = 0;
        if (tft) {
            ensureSprites(tft);
            renderSpriteContent(s_queue[0]);
        }
    }
}

// ── Main update & render loop (called from System.delay) ────────────────────
void NotificationManager::updateAndRender(TFT_eSPI* tft) {
    if (!tft) return;
    s_lastTft = tft;

    if (s_count == 0) return;

    ensureSprites(tft);
    if (!s_cardSprite) return;

    NotificationItem& item = s_queue[0];
    uint32_t now = millis();
    const uint32_t ANIM_MS = 180;

    int16_t prevY = item.currentY;
    int16_t newY = prevY;

    switch (item.state) {
        case NOTIF_STATE_SLIDE_IN: {
            uint32_t elapsed = now - item.animStartTime;
            if (elapsed >= ANIM_MS) {
                newY = RESTING_Y;
                item.state = NOTIF_STATE_DISPLAYING;
                item.displayStartTime = now;
            } else {
                float t = (float)elapsed / (float)ANIM_MS;
                float ease = 1.0f - powf(1.0f - t, 3.0f); // easeOutCubic
                newY = HIDDEN_Y + (int16_t)((float)(RESTING_Y - HIDDEN_Y) * ease);
            }
            break;
        }

        case NOTIF_STATE_DISPLAYING: {
            newY = RESTING_Y;
            if (now - item.displayStartTime >= item.durationMs) {
                item.state = NOTIF_STATE_SLIDE_OUT;
                item.animStartTime = now;
            }
            break;
        }

        case NOTIF_STATE_SLIDE_OUT: {
            uint32_t elapsed = now - item.animStartTime;
            if (elapsed >= ANIM_MS) {
                // Animation complete — fully off-screen
                item.currentY = HIDDEN_Y;
                item.state = NOTIF_STATE_IDLE;
                drawRows(tft, 0, prevY + CARD_H);
                advanceQueue(tft);
                return;
            } else {
                float t = (float)elapsed / (float)ANIM_MS;
                float ease = t * t * t; // easeInCubic
                newY = RESTING_Y + (int16_t)((float)(HIDDEN_Y - RESTING_Y) * ease);
            }
            break;
        }

        default:
            return;
    }

    if (newY == prevY && !s_drawnOver) return;
    s_drawnOver = false;
    item.currentY = newY;
    drawRows(tft, min(prevY, newY), max(prevY, newY) + CARD_H);
}

void NotificationManager::wait(TFT_eSPI* tft, uint32_t ms) {
    static const uint32_t FRAME_MS = 33; // 30 Hz
    static uint32_t lastUpdate = 0;
    const uint32_t start = millis();
    uint32_t waited = 0;
    do {
        JSBindings::letGameDraw();
        const uint32_t left = ms - waited;
        if (left > 0) delay(hasActiveNotification() ? min(left, FRAME_MS) : left);
        if (hasActiveNotification() && millis() - lastUpdate >= FRAME_MS) {
            lastUpdate = millis();
            updateAndRender(tft);
        }
        waited = millis() - start;
    } while (waited < ms);
}
