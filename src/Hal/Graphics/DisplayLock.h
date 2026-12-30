#ifndef DISPLAY_LOCK_H
#define DISPLAY_LOCK_H

#include <Arduino.h>

// The display library is not made for two tasks: when both draw at the same time, the system stops. While a game runs, the
// emulator draws with tasks of its own. So the app holds the display from the first thing it draws until it waits or asks for
// a touch, and the game sends its frames in between.
class DisplayLock {
public:
    static void start(); // a game begins: from now on both take turns
    static void stop();  // it has ended

    static void holdForApp();
    static void releaseFromApp();
    static bool isHeldByApp();

    static bool takeForGame(uint32_t ms = 50); // false: the app is still drawing, so this frame is left out
    static void giveFromGame();
};

#endif // DISPLAY_LOCK_H
