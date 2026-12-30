#pragma once
#include <TFT_eSPI.h>

// The red page that says why an app has ended. It stays until somebody closes it: with the X, with the back button, or
// with a key on boards that have a keyboard, because not all of them have a touch screen.
class ErrorPage {
public:
    // The text is broken into lines where it needs them, and at every '\n'
    static void show(TFT_eSPI* tft, const String& title, const String& text);
    static void showOutOfMemory(TFT_eSPI* tft);
};
