// TFT_eSPI's names on top of LovyanGFX, for boards whose panel TFT_eSPI cannot drive (RGB and MIPI-DSI).
//
// Such a board's environment puts this folder on the include path and leaves the TFT_eSPI library out,
// so every #include <TFT_eSPI.h> in the project finds this file. The other boards never see it.
// The board supplies BoardPanel, a lgfx::LGFX_Device that is set up for its panel.
#pragma once

#define LGFX_USE_V1
#include <Arduino.h>
#include <LovyanGFX.hpp>

#if defined(TARGET_JC8048W550C)
#include "../../Boards/jc8048w550c/Panel.h"
#elif defined(TARGET_JC4880P443C)
#include "../../Boards/jc4880p443c/Panel.h"
#else
#error "This board has no panel definition for LovyanGFX"
#endif

// TFT_eSPI takes every colour as RGB565, whatever integer type carries it. LovyanGFX goes by the type and
// reads a uint32_t as RGB888, so each colour is narrowed to 16 bits before it is passed on.
template <typename Base>
class RGB565Canvas : public Base {
public:
    using Base::Base;

    void fillScreen(uint32_t color) { Base::fillScreen((uint16_t)color); }
    void drawPixel(int32_t x, int32_t y, uint32_t color) { Base::drawPixel(x, y, (uint16_t)color); }
    void drawFastHLine(int32_t x, int32_t y, int32_t w, uint32_t color) { Base::drawFastHLine(x, y, w, (uint16_t)color); }
    void drawFastVLine(int32_t x, int32_t y, int32_t h, uint32_t color) { Base::drawFastVLine(x, y, h, (uint16_t)color); }
    void drawLine(int32_t x0, int32_t y0, int32_t x1, int32_t y1, uint32_t color) {
        Base::drawLine(x0, y0, x1, y1, (uint16_t)color);
    }
    void drawRect(int32_t x, int32_t y, int32_t w, int32_t h, uint32_t color) { Base::drawRect(x, y, w, h, (uint16_t)color); }
    void fillRect(int32_t x, int32_t y, int32_t w, int32_t h, uint32_t color) { Base::fillRect(x, y, w, h, (uint16_t)color); }
    void drawRoundRect(int32_t x, int32_t y, int32_t w, int32_t h, int32_t r, uint32_t color) {
        Base::drawRoundRect(x, y, w, h, r, (uint16_t)color);
    }
    void fillRoundRect(int32_t x, int32_t y, int32_t w, int32_t h, int32_t r, uint32_t color) {
        Base::fillRoundRect(x, y, w, h, r, (uint16_t)color);
    }
    void drawCircle(int32_t x, int32_t y, int32_t r, uint32_t color) { Base::drawCircle(x, y, r, (uint16_t)color); }
    void fillCircle(int32_t x, int32_t y, int32_t r, uint32_t color) { Base::fillCircle(x, y, r, (uint16_t)color); }
    void drawTriangle(int32_t x0, int32_t y0, int32_t x1, int32_t y1, int32_t x2, int32_t y2, uint32_t color) {
        Base::drawTriangle(x0, y0, x1, y1, x2, y2, (uint16_t)color);
    }
    void fillTriangle(int32_t x0, int32_t y0, int32_t x1, int32_t y1, int32_t x2, int32_t y2, uint32_t color) {
        Base::fillTriangle(x0, y0, x1, y1, x2, y2, (uint16_t)color);
    }

    void setTextColor(uint32_t color) { Base::setTextColor((uint16_t)color); }
    void setTextColor(uint32_t color, uint32_t background, bool = false) {
        Base::setTextColor((uint16_t)color, (uint16_t)background);
    }

    // Only the part inside is drawn. TFT_eSPI can also move the origin there, and does so unless it is told not to.
    // LovyanGFX cannot, so that form does not compile.
    void setViewport(int32_t x, int32_t y, int32_t w, int32_t h) = delete;
    void setViewport(int32_t x, int32_t y, int32_t w, int32_t h, bool originToo) {
        if (!originToo) Base::setClipRect(x, y, w, h);
    }
    void resetViewport(void) { Base::clearClipRect(); }

    // Apps choose the font by number. LovyanGFX looks it up without checking that there is one.
    static const lgfx::IFont *fontNumber(uint8_t font) { return lgfx::fontdata[font <= 8 ? font : 2]; }

    // LovyanGFX measures text in the current font only.
    using Base::textWidth;
    int32_t textWidth(const char *text, uint8_t font) { return Base::textWidth(text, fontNumber(font)); }
    int32_t textWidth(const String &text, uint8_t font) { return textWidth(text.c_str(), font); }

    using Base::drawString;
    size_t drawString(const char *text, int32_t x, int32_t y, uint8_t font) { return Base::drawString(text, x, y, fontNumber(font)); }
    size_t drawString(const String &text, int32_t x, int32_t y, uint8_t font) { return drawString(text.c_str(), x, y, font); }
};

using TFT_eSPI = RGB565Canvas<BoardPanel>;

class TFT_eSprite : public RGB565Canvas<LGFX_Sprite> {
public:
    explicit TFT_eSprite(LovyanGFX *parent = nullptr) : RGB565Canvas<LGFX_Sprite>(parent) { _psram = true; }

    // LovyanGFX keeps a whole row of the sprite on the stack while it fills it
    static const int32_t WIDEST = 4096;
    void *createSprite(int32_t w, int32_t h) { return w > WIDEST ? nullptr : RGB565Canvas<LGFX_Sprite>::createSprite(w, h); }

    void fillSprite(uint32_t color) { fillScreen(color); }
    void *getPointer(void) { return getBuffer(); }

    // Pushes a part of the sprite, with its corner at tx, ty
    using RGB565Canvas<LGFX_Sprite>::pushSprite;
    bool pushSprite(int32_t tx, int32_t ty, int32_t sx, int32_t sy, int32_t sw, int32_t sh) {
        if (!_parent || !getBuffer()) return false;
        int32_t x, y, w, h;
        _parent->getClipRect(&x, &y, &w, &h);
        _parent->setClipRect(tx, ty, sw, sh);
        pushSprite(tx - sx, ty - sy);
        _parent->setClipRect(x, y, w, h);
        return true;
    }
};

using namespace lgfx::textdatum;

// TFT_eSPI's default colours (RGB565)
#define TFT_BLACK       0x0000
#define TFT_NAVY        0x000F
#define TFT_DARKGREEN   0x03E0
#define TFT_DARKCYAN    0x03EF
#define TFT_MAROON      0x7800
#define TFT_PURPLE      0x780F
#define TFT_OLIVE       0x7BE0
#define TFT_LIGHTGREY   0xD69A
#define TFT_DARKGREY    0x7BEF
#define TFT_BLUE        0x001F
#define TFT_GREEN       0x07E0
#define TFT_CYAN        0x07FF
#define TFT_RED         0xF800
#define TFT_MAGENTA     0xF81F
#define TFT_YELLOW      0xFFE0
#define TFT_WHITE       0xFFFF
#define TFT_ORANGE      0xFDA0
#define TFT_GREENYELLOW 0xB7E0
#define TFT_PINK        0xFE19
#define TFT_BROWN       0x9A60
#define TFT_GOLD        0xFEA0
#define TFT_SILVER      0xC618
#define TFT_SKYBLUE     0x867D
#define TFT_VIOLET      0x915C
#define TFT_TRANSPARENT 0x0120
