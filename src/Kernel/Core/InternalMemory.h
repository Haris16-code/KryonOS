#pragma once
#include <esp_heap_caps.h>

// The internal memory is fast and small: WiFi, Bluetooth, HTTPS and compiled apps need it, and nothing else can replace
// it. So what only some apps use is created when the first of them calls it, and removed when that app ends.
// A class derived from this one is placed there, or in the PSRAM if there is no room: slower, but it runs.
struct InInternalMemory {
    static void* operator new(size_t size) {
        void* memory = heap_caps_malloc(size, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
        return memory ? memory : heap_caps_malloc(size, MALLOC_CAP_8BIT);
    }
    static void operator delete(void* memory) { heap_caps_free(memory); }
};
