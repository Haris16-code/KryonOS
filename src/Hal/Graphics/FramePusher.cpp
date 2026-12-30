#include "FramePusher.h"
#include "DisplayLock.h"
#include "../../Kernel/Services/NotificationManager.h"
#include <esp_heap_caps.h>

struct Frame { TFT_eSPI* tft; int16_t x, y, w, h; };
static Frame s_frame = {}; // what the task sends
static uint16_t* s_copy = nullptr;
static size_t s_copyBytes = 0;
static TaskHandle_t s_task = nullptr;
static SemaphoreHandle_t s_idle = nullptr; // taken while a frame is on its way
static volatile uint32_t s_lastPushUs = 0;

static void sendFrames(void*) {
    for (;;) {
        ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
        const uint32_t start = micros();
        const bool swapped = s_frame.tft->getSwapBytes();
        s_frame.tft->setSwapBytes(false);
        s_frame.tft->startWrite();
        s_frame.tft->pushImage(s_frame.x, s_frame.y, s_frame.w, s_frame.h, s_copy);
        s_frame.tft->endWrite();
        s_frame.tft->setSwapBytes(swapped);
        s_lastPushUs = micros() - start;
        xSemaphoreGive(s_idle);
    }
}

// The task, and room for a copy of that size. false: send the frame directly. There is only one core, or no PSRAM for the copy
// (the app needs the internal memory more), or the display shows a picture out of the board's own memory: sending is no more
// than copying then, and once is enough.
static bool prepare(size_t bytes) {
#if defined(CONFIG_FREERTOS_UNICORE) || defined(BOARD_FRAMEBUFFER)
    return false;
#else
    if (!psramFound()) return false;
    if (!s_idle) {
        s_idle = xSemaphoreCreateBinary();
        if (!s_idle) return false;
        xSemaphoreGive(s_idle);
    }
    if (!s_task && xTaskCreatePinnedToCore(sendFrames, "framePush", 4096, nullptr, 2, &s_task, 0) != pdPASS) {
        s_task = nullptr;
        return false;
    }
    if (bytes <= s_copyBytes) return true;
    heap_caps_free(s_copy);
    s_copy = (uint16_t*)heap_caps_malloc(bytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    s_copyBytes = s_copy ? bytes : 0;
    return s_copy != nullptr;
#endif
}

void FramePusher::push(TFT_eSPI* tft, TFT_eSprite* frame, int16_t x, int16_t y, int16_t rows) {
    if (!tft || !frame) return;
    const int16_t w = frame->width();
    const int16_t h = (rows > 0 && rows < frame->height()) ? rows : frame->height();
    const size_t bytes = (size_t)w * h * sizeof(uint16_t);

    wait();
    if (frame->getColorDepth() != 16 || !frame->getPointer() || !prepare(bytes)) {
        const uint32_t start = micros();
        NotificationManager::compositeAndPush(tft, frame, x, y, h);
        s_lastPushUs = micros() - start;
        return;
    }
    memcpy(s_copy, frame->getPointer(), bytes);
    NotificationManager::compositeInto(s_copy, x, y, w, h);
    s_frame = { tft, x, y, w, h };
    xSemaphoreTake(s_idle, portMAX_DELAY);
    xTaskNotifyGive(s_task);
}

void FramePusher::wait() {
    DisplayLock::holdForApp();
    if (!s_idle || uxSemaphoreGetCount(s_idle) > 0) return;
    xSemaphoreTake(s_idle, portMAX_DELAY);
    xSemaphoreGive(s_idle);
}

void FramePusher::letGameDraw() {
    if (!DisplayLock::isHeldByApp()) return;
    wait(); // a frame of the app may still be on its way
    DisplayLock::releaseFromApp();
}

void FramePusher::end() {
    wait();
    if (s_task) vTaskDelete(s_task);
    s_task = nullptr;
    heap_caps_free(s_copy);
    s_copy = nullptr;
    s_copyBytes = 0;
}

uint32_t FramePusher::lastPushUs() {
    return s_lastPushUs;
}
