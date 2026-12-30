#ifndef TEST_CONSOLE_H
#define TEST_CONSOLE_H

#include <Arduino.h>
#include "../../Hal/Boards/Board.h"

// Lets a computer operate KryonOS over the serial port: start an app, press what is on the screen, read
// the screen back. tools/board_test.py is the other end, and test/README.md describes both.
//
// Only in images built with -D KRYONOS_TEST_CONSOLE=1, never in a release: whoever is on the serial port
// can then do everything the owner can, answering an app's permission request included.
class TestConsole {
public:
    // Called from the main loop. An app is started here, as the launcher does it.
    static void loop();

    // Called for every touch reading, in the system screens and in apps alike, so commands also work while
    // an app or a dialog waits for a touch. Returns true while a press is being simulated.
    static bool getTouch(uint16_t *x, uint16_t *y);

    // The key that was "pressed" since the last call, for boards with keys and without.
    static BoardKey getKey();

    // Called while the touchscreen itself is touched. A finger gets in the way of a test, so the computer is told.
    static void reportFinger(uint16_t x, uint16_t y);
};

#endif // TEST_CONSOLE_H
