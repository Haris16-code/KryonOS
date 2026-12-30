#include "ErrorPage.h"
#include "../../Hal/Boards/Board.h"
#include "../../Runtime/JSBindings.h"
#include "../../Settings/TouchDriver.h"

static constexpr int16_t MARGIN = 10;
static constexpr int16_t LINE_HEIGHT = 18; // font 2 and a little room
static constexpr int16_t CLOSE_WIDTH = 40;

// How many characters of the text go into one line: up to the last space that fits, or in the middle of a long word
static size_t lineLength(TFT_eSPI* tft, const String& text, int16_t width) {
    if (tft->textWidth(text, 2) <= width) return text.length();
    size_t fits = 1, lastSpace = 0;
    while (fits < text.length() && tft->textWidth(text.substring(0, fits + 1), 2) <= width) {
        if (text[fits] == ' ') lastSpace = fits;
        fits++;
    }
    return lastSpace > 0 ? lastSpace : fits;
}

static bool isClosed(TFT_eSPI* tft) {
    if (isBackButtonPressed()) return true;
    if (hasKeyboard() && getKeyInput() != BOARD_KEY_NONE) return true;
    uint16_t x = 0, y = 0;
    return TouchDriver::getTouch(&x, &y) && x >= tft->width() - CLOSE_WIDTH && y <= CLOSE_WIDTH;
}

void ErrorPage::show(TFT_eSPI* tft, const String& title, const String& text) {
    if (!tft) return;
    JSBindings::waitForDisplay();
    tft->resetViewport();
    tft->setTextDatum(TL_DATUM);
    tft->setTextSize(1);
    tft->setTextWrap(false);
    tft->setSwapBytes(false);
    tft->fillScreen(TFT_RED);
    tft->setTextColor(TFT_WHITE, TFT_RED);
    const bool titleFits = tft->textWidth(title, 4) <= tft->width() - CLOSE_WIDTH - 2 * MARGIN;
    tft->drawString(title, MARGIN, MARGIN, titleFits ? 4 : 2);

    int16_t y = 45;
    for (size_t start = 0; start < text.length() && y + LINE_HEIGHT <= tft->height();) {
        int end = text.indexOf('\n', start);
        if (end < 0) end = text.length();
        const String rest = text.substring(start, end);
        const size_t length = lineLength(tft, rest, tft->width() - 2 * MARGIN);
        tft->drawString(rest.substring(0, length), MARGIN, y, 2);
        y += LINE_HEIGHT;
        start += length;
        if (start < text.length() && (text[start] == ' ' || text[start] == '\n')) start++; // the line has ended there
    }

    const int16_t closeX = tft->width() - CLOSE_WIDTH;
    tft->fillRoundRect(closeX, 0, CLOSE_WIDTH, 30, 5, TFT_WHITE);
    tft->setTextColor(TFT_RED, TFT_WHITE);
    tft->drawString("X", closeX + 15, 8, 2);

    while (isClosed(tft)) delay(50); // what was pressed in the app does not close its message
    while (!isClosed(tft)) delay(50);
}

void ErrorPage::showOutOfMemory(TFT_eSPI* tft) {
    show(tft, "Out Of Ram Error",
         "This app needs more memory than there is at the moment.\nWiFi and Bluetooth take a lot of it: turn them off in the settings.");
}
