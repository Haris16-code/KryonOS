#include "HarixKernel.h"
#include "ErrorPage.h"
#include "../../Runtime/AppResources.h"
#include "../../Runtime/JSBindings.h"
#include "../../Runtime/wamr/WAMRRuntime.h"
#include "../../FileSystem/FileSystem.h"
#include "../../Hal/Microphone/Microphone.h"
#include "../Services/NotificationManager.h"
#include "../Services/IPCManager.h"

duk_context *HarixKernel::ctx = nullptr;
TFT_eSPI *HarixKernel::tftInstance = nullptr;
bool HarixKernel::s_explicitExit = false;

#include <esp_heap_caps.h>

// Hybrid Tiered Memory Allocator:
// Keeps hot Duktape VM stacks, bytecode dispatchers, and small objects (<= 4096 bytes)
// in ultra-fast Internal SRAM (zero SPI/OPI cache thrashing), while preserving a 64 KB
// contiguous internal DRAM reserve for WiFi/mbedTLS/DMA and routing large buffers to 8MB Octal PSRAM.
static constexpr size_t KRYON_HOT_SRAM_MAX_SIZE = 4096;
static constexpr size_t KRYON_INTERNAL_SRAM_RESERVE = 65536;

static uint32_t s_lastSramCheckMs = 0;
static size_t   s_cachedFreeInternal = 100000;

static void *my_alloc(void *udata, duk_size_t size) {
    (void)udata;
    if (size == 0) return nullptr;
    
    void *p = nullptr;
    if (size <= KRYON_HOT_SRAM_MAX_SIZE) {
        uint32_t now = millis();
        if (now - s_lastSramCheckMs > 500) {
            s_cachedFreeInternal = heap_caps_get_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
            s_lastSramCheckMs = now;
        }
        if (s_cachedFreeInternal > (size + KRYON_INTERNAL_SRAM_RESERVE)) {
            p = heap_caps_malloc(size, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
            if (p && s_cachedFreeInternal >= size) {
                s_cachedFreeInternal -= size;
            }
        }
    }
#if defined(BOARD_HAS_PSRAM)
    if (!p && psramFound()) {
        // Allocate large buffers or overflow from the 8MB Octal PSRAM pool
        p = heap_caps_malloc(size, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    }
#endif
    if (!p) {
        // Fallback to internal SRAM
        p = heap_caps_malloc(size, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    }
    if (!p) {
        p = malloc(size);
    }
    if (!p) {
        Serial.printf("[HarixKernel] Out of memory allocating %u bytes! (Free PSRAM: %u, Free Heap: %u)\n", 
                      (unsigned int)size, ESP.getFreePsram(), ESP.getFreeHeap());
    }
    return p;
}

static void *my_realloc(void *udata, void *ptr, duk_size_t size) {
    if (size == 0) {
        if (ptr) free(ptr);
        return nullptr;
    }
    if (!ptr) {
        return my_alloc(udata, size);
    }
    
    // In ESP-IDF, realloc(ptr, size) already preserves the heap capability (SPIRAM vs Internal DRAM)
    // of the original allocation without scanning heap block lists.
    void *p = realloc(ptr, size);
    if (!p) {
#if defined(BOARD_HAS_PSRAM)
        if (psramFound()) {
            p = heap_caps_realloc(ptr, size, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        }
#endif
        if (!p) {
            p = heap_caps_realloc(ptr, size, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
        }
    }
    if (!p) {
        Serial.printf("[HarixKernel] Out of memory reallocating %u bytes! (Free PSRAM: %u, Free Heap: %u)\n", 
                      (unsigned int)size, ESP.getFreePsram(), ESP.getFreeHeap());
    }
    return p;
}

static void my_free(void *udata, void *ptr) {
    if (ptr) {
        free(ptr);
    }
}

// Every call within a call takes some of the stack: a function that calls itself without an end, deeply nested data in
// JSON.parse(), a long text for a regular expression. The engine asks this before, and the app gets a RangeError in time.
//
// Two things are left to do in the engines themselves:
// - Duktape's compiler does not ask, so a source text with thousands of nested brackets still uses up the stack. A call of
//   duk_native_stack_check() is missing in duk__comp_recursion_increase().
// - WAMR has such a check in every function of a compiled app (.aot), but it does not know where the stack ends. That is what
//   wasm_runtime_set_native_stack_boundary() is for.
extern "C" int kryon_isStackLow() {
    static const int RESERVE = 4096; // for the function that is called, and for the message about the error
    const uint8_t here = 0;
    return &here - pxTaskGetStackStart(nullptr) < RESERVE;
}

static void printToAllSerials(const String& str) {
    Serial.print(str);
    Serial.flush();
#if defined(ARDUINO_USB_CDC_ON_BOOT) && (ARDUINO_USB_CDC_ON_BOOT == 1)
    Serial0.print(str);
    Serial0.flush();
#endif
}

// Dummy fatal error handler if duktape aborts
static void my_fatal(void *udata, const char *msg) {
    String errStr = "\n================================================================================\n";
    errStr += "[KryonOS Duktape Fatal Error] ";
    errStr += (msg ? msg : "no message");
    errStr += "\n================================================================================\n";
    printToAllSerials(errStr);
    
    if (msg && strstr(msg, "alloc")) {
        printToAllSerials("out of memory\n");
        ErrorPage::showOutOfMemory(HarixKernel::tftInstance);
    } else {
        ErrorPage::show(HarixKernel::tftInstance, "JS ENGINE ERROR", msg ? msg : "no message");
    }
    ESP.restart(); // Reboot when they close it
}

void HarixKernel::init(TFT_eSPI *tft) {
    tftInstance = tft;
    NotificationManager::init();
    IPCManager::init();
    // Duktape heap is no longer initialized here to save 60-80KB of RAM for the WebServer/WiFi.
    // It will be allocated on-demand in runFile() and checkSyntax().
    printToAllSerials("HarixKernel initialized successfully.\n");
}

void HarixKernel::checkJSError(duk_context *ctx, duk_int_t result) {
    if (result != 0) {
        duk_dup(ctx, -1); // duk_safe_to_string() replaces the error with its text
        const String fullError = duk_safe_to_string(ctx, -1);
        duk_pop(ctx);

        // The app was left, while it waited or asked for a touch (OS_EXIT) or while it computed
        if (fullError.indexOf("OS_EXIT") != -1 || fullError.indexOf("execution timeout") != -1) {
            duk_pop(ctx);
            return;
        }

        // Intercept OOM signals. The details of an error need memory, too, so nothing else is asked before
        if (fullError.indexOf("alloc") != -1 || fullError.indexOf("out of memory") != -1) {
            String oomReport = "\n================================================================================\n";
            oomReport += "[KryonOS JS Error] OUT OF MEMORY (Heap Exhausted)\n";
            oomReport += "================================================================================\n\n";
            printToAllSerials(oomReport);
            ErrorPage::showOutOfMemory(tftInstance);
            duk_pop(ctx);
            return;
        }

        String errName = "Error";
        String errMsg = "";
        String fileName = "";
        int lineNumber = -1;
        String stackTrace = "";

        if (duk_is_error(ctx, -1)) {
            if (duk_get_prop_string(ctx, -1, "name")) {
                errName = duk_safe_to_string(ctx, -1);
            }
            duk_pop(ctx);

            if (duk_get_prop_string(ctx, -1, "message")) {
                errMsg = duk_safe_to_string(ctx, -1);
            }
            duk_pop(ctx);

            if (duk_get_prop_string(ctx, -1, "fileName")) {
                fileName = duk_safe_to_string(ctx, -1);
            }
            duk_pop(ctx);

            if (duk_get_prop_string(ctx, -1, "lineNumber")) {
                lineNumber = duk_get_int(ctx, -1);
            }
            duk_pop(ctx);

            if (duk_get_prop_string(ctx, -1, "stack")) {
                stackTrace = duk_safe_to_string(ctx, -1);
            }
            duk_pop(ctx);
        } else {
            errMsg = fullError;
        }

        // Output rich formatted error to all Serial Monitors (USB CDC and Hardware UART)
        String report = "\n================================================================================\n";
        report += "[KryonOS JS Exception] " + errName + "\n";
        report += "--------------------------------------------------------------------------------\n";
        if (fileName.length() > 0) {
            report += "File       : " + fileName + "\n";
        }
        if (lineNumber > 0) {
            report += "Line       : " + String(lineNumber) + "\n";
        }
        if (errMsg.length() > 0) {
            report += "Message    : " + errMsg + "\n";
        }
        if (stackTrace.length() > 0) {
            report += "Stack Trace:\n" + stackTrace + "\n";
        } else if (fullError.length() > 0) {
            report += "Details    :\n" + fullError + "\n";
        }
        report += "================================================================================\n\n";

        printToAllSerials(report);

        String text = errName + ":\n";
        if (fileName.length() > 0 || lineNumber > 0) {
            text += (fileName.length() > 0 ? fileName : String("app.js")) + ":" + String(lineNumber) + "\n";
        }
        text += errMsg.length() > 0 ? errMsg : fullError;
        ErrorPage::show(tftInstance, "JS EXCEPTION!", text);
    }
    duk_pop(ctx); // pop result or error
}

void HarixKernel::executeJS(const char* jsCode) {
    if (!ctx) return;
    
    duk_int_t rc = duk_peval_string(ctx, jsCode);
    checkJSError(ctx, rc);
}

// Struct to pass data to the syntax check task
struct SyntaxCheckParams {
    const char* jsCode;
    String result;
    bool done;
};

static void syntaxCheckTask(void* param) {
    SyntaxCheckParams* p = (SyntaxCheckParams*)param;
    
    duk_context *tempCtx = duk_create_heap(my_alloc, my_realloc, my_free, nullptr, nullptr);
    if (!tempCtx) {
        p->result = "Out of Memory allocating JS heap";
        p->done = true;
        vTaskDelete(NULL);
        return;
    }
    
    duk_int_t rc = duk_pcompile_string(tempCtx, 0, p->jsCode);
    if (rc != 0) {
        String errName = "SyntaxError";
        String errMsg = "";
        int lineNumber = -1;
        String stack = "";

        if (duk_is_error(tempCtx, -1)) {
            if (duk_get_prop_string(tempCtx, -1, "name")) errName = duk_safe_to_string(tempCtx, -1);
            duk_pop(tempCtx);
            if (duk_get_prop_string(tempCtx, -1, "message")) errMsg = duk_safe_to_string(tempCtx, -1);
            duk_pop(tempCtx);
            if (duk_get_prop_string(tempCtx, -1, "lineNumber")) lineNumber = duk_get_int(tempCtx, -1);
            duk_pop(tempCtx);
            if (duk_get_prop_string(tempCtx, -1, "stack")) stack = duk_safe_to_string(tempCtx, -1);
            duk_pop(tempCtx);
            p->result = duk_safe_to_string(tempCtx, -1);
        } else {
            p->result = duk_safe_to_string(tempCtx, -1);
            errMsg = p->result;
        }

        String synReport = "\n================================================================================\n";
        synReport += "[KryonOS JS Syntax Error] " + errName + "\n";
        synReport += "--------------------------------------------------------------------------------\n";
        if (lineNumber > 0) {
            synReport += "Line       : " + String(lineNumber) + "\n";
        }
        if (errMsg.length() > 0) {
            synReport += "Message    : " + errMsg + "\n";
        }
        if (stack.length() > 0) {
            synReport += "Stack Trace:\n" + stack + "\n";
        }
        synReport += "================================================================================\n\n";
        printToAllSerials(synReport);
    } else {
        p->result = "";
    }
    duk_pop(tempCtx);
    duk_destroy_heap(tempCtx);
    
    p->done = true;
    vTaskDelete(NULL);
}

String HarixKernel::checkSyntax(const char* jsCode) {
    SyntaxCheckParams params;
    params.jsCode = jsCode;
    params.result = "";
    params.done = false;
    
    // Run in a dedicated task with 16KB stack to avoid overflowing loopTask
    BaseType_t created = xTaskCreatePinnedToCore(
        syntaxCheckTask,
        "syntaxChk",
        16384,        // 16KB stack just for this task
        &params,
        1,            // Low priority
        NULL,
        1             // Run on Core 1
    );
    
    if (created != pdPASS) {
        return "Failed to create syntax check task";
    }
    
    // Block until the task finishes
    while (!params.done) {
        delay(10);
    }
    
    return params.result;
}

static duk_ret_t registerFunctions(duk_context *ctx, void *tft) {
    JSBindings::init(ctx, (TFT_eSPI *)tft);
    return 0;
}

void HarixKernel::runFile(const char* filePath) {
    s_explicitExit = false;
    if (filePath) {
        String lowerPath = String(filePath);
        lowerPath.toLowerCase();
        if (lowerPath.endsWith(".wasm") || lowerPath.endsWith(".aot")) {
            WAMRRuntime::runFile(filePath, tftInstance);
            if (WAMRRuntime::wasProgrammaticExit()) {
                s_explicitExit = true;
            }
            return;
        }
    }

    if (ctx) {
        duk_destroy_heap(ctx);
        ctx = nullptr;
    }

    // What the engine takes before its first protected call has to be there: an error in that part has no way out but
    // my_fatal(), which restarts the board
    static constexpr size_t ENGINE_MEMORY = 72 * 1024; // it takes 66 KB
    if (ESP.getFreeHeap() + ESP.getFreePsram() >= ENGINE_MEMORY) {
        ctx = duk_create_heap(my_alloc, my_realloc, my_free, nullptr, my_fatal);
    }
    if (!ctx) {
        printToAllSerials("Failed to create Duktape heap for app.\n");
        ErrorPage::showOutOfMemory(tftInstance);
        return; // Soft exit back to OS
    }

    // With the functions of the system it is about 200 KB. Where there is not that much, the app ends with a message
    if (duk_safe_call(ctx, registerFunctions, tftInstance, 0, 1) != DUK_EXEC_SUCCESS) {
        checkJSError(ctx, DUK_EXEC_ERROR);
        AppResources::release();
        duk_destroy_heap(ctx);
        ctx = nullptr;
        return;
    }
    duk_pop(ctx);

    // Configure strict app filesystem sandbox root
    {
        String pathStr = String(filePath);
        int lastSlash = pathStr.lastIndexOf('/');
        if (lastSlash >= 0) {
            String appDir = pathStr.substring(0, lastSlash + 1);
            JSBindings::setSandboxRoot(appDir);
        } else {
            JSBindings::setSandboxRoot("");
        }
    }

    {
        String content = FileSystem::readTextFile(filePath);
        if (content.length() == 0) {
            String err = "Failed to read JS file: " + String(filePath) + "\n";
            printToAllSerials(err);
            JSBindings::setSandboxRoot("");
            duk_destroy_heap(ctx);
            ctx = nullptr;
            return;
        }

        duk_push_string(ctx, filePath);
        duk_int_t rc = duk_pcompile_string_filename(ctx, 0, content.c_str());
        if (rc != 0) {
            checkJSError(ctx, rc);
            JSBindings::setSandboxRoot("");
            duk_destroy_heap(ctx);
            ctx = nullptr;
            return;
        }
    } // `content` String is destroyed here, freeing 50KB+ of RAM before the app runs

    duk_int_t rc = duk_pcall(ctx, 0);
    Microphone::stopStream(); // the message about an error may stay on the screen for a long time
    Microphone::stop();
    checkJSError(ctx, rc);
    
    // Cleanup active HTTP servers, sockets, sandbox root, and JS callbacks
    JSBindings::cleanup(ctx);
    JSBindings::setSandboxRoot("");

    // Destroy heap after app exits to free RAM
    duk_destroy_heap(ctx);
    ctx = nullptr;
}

void HarixKernel::loop() {
    
}
