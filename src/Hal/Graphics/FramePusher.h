#ifndef FRAME_PUSHER_H
#define FRAME_PUSHER_H

#include <TFT_eSPI.h>

// Sends the frames of an app to the display while the app already draws the next one: a frame is copied, and a task on the
// other core sends the copy. Both runtimes use it, so there is one buffer, one task and one thing to wait for.
// Boards built with BOARD_FRAMEBUFFER get their frames directly: their display is fed from memory all the time. So do boards
// without PSRAM: a copy would take the internal memory that the app needs.
class FramePusher {
public:
    // Together with the notification that is on the screen. rows: how many of the frame, 0 for all of them
    static void push(TFT_eSPI* tft, TFT_eSprite* frame, int16_t x, int16_t y, int16_t rows = 0);

    // Returns when the display has the last frame. To be called before anything else draws while an app runs.
    static void wait();

    // The app waits now. While a game runs, wait() has kept the display for the app (see DisplayLock).
    static void letGameDraw();

    // At the end of an app: gives the memory of the task and of the copy back
    static void end();

    static uint32_t lastPushUs(); // how long it took to send the last frame
};

#endif // FRAME_PUSHER_H
