#include "DisplayLock.h"

static SemaphoreHandle_t s_free = nullptr; // not a mutex: an app may end in another task than the one that has drawn
static bool s_gameRuns = false;
static bool s_appHolds = false;

void DisplayLock::start() {
    if (!s_free) {
        s_free = xSemaphoreCreateBinary();
        if (!s_free) return;
        xSemaphoreGive(s_free);
    }
    s_gameRuns = true;
}

void DisplayLock::stop() {
    releaseFromApp();
    s_gameRuns = false;
}

void DisplayLock::holdForApp() {
    if (!s_gameRuns || s_appHolds) return;
    xSemaphoreTake(s_free, portMAX_DELAY);
    s_appHolds = true;
}

void DisplayLock::releaseFromApp() {
    if (!s_appHolds) return;
    s_appHolds = false;
    xSemaphoreGive(s_free);
}

bool DisplayLock::isHeldByApp() {
    return s_appHolds;
}

bool DisplayLock::takeForGame(uint32_t ms) {
    return !s_free || xSemaphoreTake(s_free, pdMS_TO_TICKS(ms)) == pdTRUE;
}

void DisplayLock::giveFromGame() {
    if (s_free) xSemaphoreGive(s_free);
}
