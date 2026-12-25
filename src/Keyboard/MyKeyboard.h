#ifndef MY_KEYBOARD_H
#define MY_KEYBOARD_H

#include <Arduino.h>
#include <TFT_eSPI.h>

class MyKeyboard {
public:
    static void init(TFT_eSPI *tft);
    static String getString(String initialText, String promptMsg, int maxLen = 30);

private:
    static TFT_eSPI *tftInstance;
};

#endif // MY_KEYBOARD_H
