#include "WAMRRuntime.h"
#include "kryon-bindings/WAMRBindings.h"
#include "../../FileSystem/FileSystem.h"
#include "../../Settings/TouchDriver.h"
#include <esp_heap_caps.h>
#include <esp_task_wdt.h>
#include <esp_pthread.h>
#include <malloc.h>
#include <pthread.h>

bool WAMRRuntime::s_initialized = false;
wasm_module_t WAMRRuntime::s_module = nullptr;
wasm_module_inst_t WAMRRuntime::s_moduleInst = nullptr;
wasm_exec_env_t WAMRRuntime::s_execEnv = nullptr;
uint8_t* WAMRRuntime::s_binaryBuf = nullptr;
bool WAMRRuntime::s_exitRequested = false;
bool WAMRRuntime::s_programmaticExit = false;
bool WAMRRuntime::s_lastRunOk = true;
TFT_eSPI* WAMRRuntime::s_tft = nullptr;
static uint32_t s_wamrStartMs = 0;

// Hybrid Tiered Memory Allocator for WAMR (mirrors HarixKernel's Duktape allocator):
// Hot small allocations (<= 4 KB) go to Internal SRAM while preserving 64 KB for WiFi/BLE/DMA;
// large buffers and Wasm linear memory route to 8 MB Octal PSRAM when available.
static constexpr size_t WAMR_HOT_SRAM_MAX_SIZE = 4096;
static constexpr size_t WAMR_INTERNAL_SRAM_RESERVE = 65536;

static void* wamr_alloc(unsigned int size) {
    if (size == 0) return nullptr;
    size_t alignedSize = (size + 7u) & ~((size_t)7u);
    void* p = nullptr;
    if (alignedSize <= WAMR_HOT_SRAM_MAX_SIZE) {
        size_t freeInternal = heap_caps_get_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
        if (freeInternal > (alignedSize + WAMR_INTERNAL_SRAM_RESERVE)) {
            p = heap_caps_aligned_alloc(8, alignedSize, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
        }
    }
#if defined(BOARD_HAS_PSRAM)
    if (!p && psramFound()) {
        p = heap_caps_aligned_alloc(8, alignedSize, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    }
#endif
    if (!p) {
        p = heap_caps_aligned_alloc(8, alignedSize, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    }
    if (!p) {
        p = memalign(8, alignedSize);
    }
    return p;
}

static void* wamr_realloc(void* ptr, unsigned int size) {
    if (size == 0) {
        if (ptr) free(ptr);
        return nullptr;
    }
    if (!ptr) return wamr_alloc(size);
    size_t alignedSize = (size + 7u) & ~((size_t)7u);
    void* p = realloc(ptr, alignedSize);
#if defined(BOARD_HAS_PSRAM)
    if (!p && psramFound()) {
        p = heap_caps_realloc(ptr, alignedSize, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    }
#endif
    if (!p) {
        p = heap_caps_realloc(ptr, alignedSize, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    }
    if (p && (((uintptr_t)p & 7u) != 0)) {
        void* alignedPtr = wamr_alloc(alignedSize);
        if (alignedPtr) {
            memcpy(alignedPtr, p, alignedSize);
            free(p);
            p = alignedPtr;
        }
    }
    return p;
}

static void wamr_free(void* ptr) {
    if (ptr) free(ptr);
}

bool WAMRRuntime::init() {
    if (s_initialized) return true;

    RuntimeInitArgs init_args;
    memset(&init_args, 0, sizeof(RuntimeInitArgs));
    init_args.mem_alloc_type = Alloc_With_Allocator;
    init_args.mem_alloc_option.allocator.malloc_func = (void*)wamr_alloc;
    init_args.mem_alloc_option.allocator.realloc_func = (void*)wamr_realloc;
    init_args.mem_alloc_option.allocator.free_func = (void*)wamr_free;

    if (!wasm_runtime_full_init(&init_args)) {
        Serial.println("[WAMRRuntime] wasm_runtime_full_init failed!");
        return false;
    }

    s_initialized = true;
    Serial.println("[WAMRRuntime] Initialized (Fast Interpreter + AOT).");
    return true;
}

void WAMRRuntime::shutdown() {
    if (!s_initialized) return;
    wasm_runtime_destroy();
    s_initialized = false;
}

static void resetTftState(TFT_eSPI* tft) {
    if (!tft) return;
    tft->setTextDatum(TL_DATUM);
    tft->setTextSize(1);
    tft->setSwapBytes(false);
    tft->setTextWrap(false);
}

void WAMRRuntime::showErrorScreen(const char* title, const char* msg) {
    Serial.printf("[WAMRRuntime ERROR] %s: %s\n", title, msg ? msg : "");
    if (!s_tft) return;

    resetTftState(s_tft);
    s_tft->fillScreen(TFT_RED);
    s_tft->setTextColor(TFT_WHITE, TFT_RED);
    s_tft->drawString(title, 10, 20, 4);
    if (msg) {
        s_tft->drawString(msg, 10, 65, 2);
    }

    int16_t closeX = s_tft->width() - 40;
    s_tft->fillRoundRect(closeX, 0, 40, 30, 5, TFT_WHITE);
    s_tft->setTextColor(TFT_RED, TFT_WHITE);
    s_tft->drawString("X", closeX + 15, 8, 2);

    uint16_t tx, ty;
    while (true) {
        if (TouchDriver::getTouch(&tx, &ty)) {
            if (tx >= closeX && ty <= 40) break;
        }
        delay(50);
    }
}

bool WAMRRuntime::showAotIramRecoveryScreen(const char* aotPath, size_t aotSize, const char* wasmFallbackPath) {
    (void)aotPath;
    if (!s_tft) return false;

    const int16_t sw = s_tft->width();
    const int16_t sh = s_tft->height();
    const bool hasWasm = (wasmFallbackPath != nullptr && wasmFallbackPath[0] != '\0');

    resetTftState(s_tft);
    // Slate-navy professional recovery UI
    s_tft->fillScreen(0x0821);
    s_tft->fillRect(0, 0, sw, 28, 0x10A2);
    s_tft->drawFastHLine(0, 28, sw, 0x2965);
    s_tft->setTextColor(0xFD20, 0x10A2); // Amber title
    s_tft->drawString("Need More Fast RAM (IRAM)", 8, 6, 2);

    const int16_t closeX = sw - 34;
    s_tft->fillRoundRect(closeX, 3, 28, 22, 4, 0xC800);
    s_tft->setTextColor(TFT_WHITE, 0xC800);
    s_tft->drawString("X", closeX + 10, 6, 2);

    // Info card
    const int16_t cardX = 10;
    const int16_t cardW = sw - 20;
    s_tft->fillRoundRect(cardX, 36, cardW, 118, 6, 0x1082);
    s_tft->drawRoundRect(cardX, 36, cardW, 118, 6, 0x07FF);

    s_tft->setTextColor(TFT_WHITE, 0x1082);
    s_tft->drawString("This AOT app needs more Internal IRAM", cardX + 10, 44, 2);
    s_tft->drawString("than is currently free.", cardX + 10, 62, 2);

    size_t freeExecKB = heap_caps_get_free_size(MALLOC_CAP_EXEC) / 1024;
    size_t aotKB = (aotSize + 1023) / 1024;
    char memLine[64];
    snprintf(memLine, sizeof(memLine), "Free IRAM: %u KB  |  AOT File: %u KB",
             (unsigned)freeExecKB, (unsigned)aotKB);
    s_tft->setTextColor(0x07FF, 0x1082);
    s_tft->drawString(memLine, cardX + 10, 86, 1);

    if (hasWasm) {
        s_tft->setTextColor(0x07E0, 0x1082);
        s_tft->drawString("Fallback .wasm found! Run .wasm now or", cardX + 10, 106, 1);
        s_tft->drawString("restart KryonOS to free IRAM for AOT.", cardX + 10, 120, 1);
    } else {
        s_tft->setTextColor(0xFFE0, 0x1082);
        s_tft->drawString("Restart KryonOS to clear fragmented IRAM", cardX + 10, 106, 1);
        s_tft->drawString("so this AOT app can boot cleanly.", cardX + 10, 120, 1);
    }

    // Action buttons
    const int16_t btnY = sh - 68;
    const int16_t btnH = 40;
    int16_t wasmBtnX = 10, wasmBtnW = 0;
    int16_t rstBtnX = 10, rstBtnW = sw - 20;

    if (hasWasm) {
        wasmBtnW = (sw - 30) / 2;
        rstBtnW = (sw - 30) / 2;
        wasmBtnX = 10;
        rstBtnX = 20 + wasmBtnW;

        s_tft->fillRoundRect(wasmBtnX, btnY, wasmBtnW, btnH, 6, 0x03E0);
        s_tft->drawRoundRect(wasmBtnX, btnY, wasmBtnW, btnH, 6, 0x07E0);
        s_tft->setTextColor(TFT_WHITE, 0x03E0);
        s_tft->drawString("Run .wasm", wasmBtnX + (wasmBtnW - 68) / 2, btnY + 12, 2);
    }

    s_tft->fillRoundRect(rstBtnX, btnY, rstBtnW, btnH, 6, 0x001F);
    s_tft->drawRoundRect(rstBtnX, btnY, rstBtnW, btnH, 6, 0x07FF);
    s_tft->setTextColor(TFT_WHITE, 0x001F);
    s_tft->drawString("Restart OS", rstBtnX + (rstBtnW - 76) / 2, btnY + 12, 2);

    s_tft->setTextColor(0x94B2, 0x0821);
    s_tft->drawString("Tap an option or [X] to return to launcher", 16, sh - 18, 1);

    // Rising-edge touch loop
    uint16_t tx = 0, ty = 0;
    bool wasTouched = TouchDriver::getTouch(&tx, &ty);
    uint16_t downX = 0, downY = 0;
    while (true) {
        bool touched = TouchDriver::getTouch(&tx, &ty);
        if (touched && !wasTouched) {
            downX = tx;
            downY = ty;
        } else if (!touched && wasTouched) {
            if (downX >= closeX && downY <= 34) {
                return false;
            }
            if (hasWasm && downX >= wasmBtnX && downX <= wasmBtnX + wasmBtnW &&
                downY >= btnY && downY <= btnY + btnH) {
                return true;
            }
            if (downX >= rstBtnX && downX <= rstBtnX + rstBtnW &&
                downY >= btnY && downY <= btnY + btnH) {
                s_tft->fillScreen(TFT_BLACK);
                s_tft->setTextColor(0x07FF, TFT_BLACK);
                s_tft->drawString("Restarting KryonOS...", 60, sh / 2 - 10, 2);
                delay(250);
                ESP.restart();
            }
        }
        wasTouched = touched;
        delay(30);
    }
}

bool WAMRRuntime::shouldExit() {
    extern void kryon_pollLauncherTimeout();
    if (s_exitRequested) return true;
    if (WAMRBindings::isCallerHomeLauncher()) {
        kryon_pollLauncherTimeout();
        return false;
    }
    if (millis() - s_wamrStartMs < 300) return false;
    if (s_tft) {
        uint16_t tx, ty;
        if (TouchDriver::getTouch(&tx, &ty)) {
            int16_t closeX = s_tft->width() - 40;
            if (tx >= closeX && ty <= 35) {
                s_exitRequested = true;
                return true;
            }
        }
    }
    return false;
}

bool WAMRRuntime::callExportedVoid(const char* funcName) {
    if (!s_moduleInst || !s_execEnv || !funcName) return false;
    wasm_function_inst_t func = wasm_runtime_lookup_function(s_moduleInst, funcName);
    if (!func) return false;
    return wasm_runtime_call_wasm(s_execEnv, func, 0, nullptr);
}

bool WAMRRuntime::callExportedInt(const char* funcName, uint32_t argc, uint32_t* argv) {
    if (!s_moduleInst || !s_execEnv || !funcName) return false;
    wasm_function_inst_t func = wasm_runtime_lookup_function(s_moduleInst, funcName);
    if (!func) return false;
    return wasm_runtime_call_wasm(s_execEnv, func, argc, argv);
}

bool WAMRRuntime::callIndirect(uint32_t tableIndex, uint32_t argc, uint32_t* argv) {
    if (!s_execEnv) return false;
    return wasm_runtime_call_indirect(s_execEnv, tableIndex, argc, argv);
}

struct WAMRRunArgs {
    const char* filePath;
    const uint8_t* wasmBuf;
    size_t wasmSize;
    TFT_eSPI* tft;
};

static void* wamrThreadEntry(void* arg) {
    WAMRRunArgs* args = (WAMRRunArgs*)arg;
    if (args->wasmBuf && args->wasmSize > 0) {
        WAMRRuntime::runBufferImpl(args->wasmBuf, args->wasmSize, args->filePath, args->tft);
    } else {
        WAMRRuntime::runFileImpl(args->filePath, args->tft);
    }
    return nullptr;
}

static void launchWamrThread(WAMRRunArgs& args) {
    esp_pthread_cfg_t cfg = esp_pthread_get_default_config();
    cfg.stack_size = 24 * 1024;
    cfg.prio = 1;
    cfg.pin_to_core = 1;
    cfg.thread_name = "wamr_app";
    esp_pthread_set_cfg(&cfg);

    pthread_t tid;
    if (pthread_create(&tid, nullptr, wamrThreadEntry, &args) == 0) {
        pthread_join(tid, nullptr);
    } else {
        Serial.println("[WAMRRuntime] Failed to create pthread for WAMR!");
    }
}

void WAMRRuntime::runFile(const char* filePath, TFT_eSPI* tft) {
    WAMRRunArgs args = { filePath, nullptr, 0, tft };
    launchWamrThread(args);
}

void WAMRRuntime::runBuffer(const uint8_t* wasmBuf, size_t wasmSize, const char* virtualPath, TFT_eSPI* tft) {
    WAMRRunArgs args = { virtualPath, wasmBuf, wasmSize, tft };
    launchWamrThread(args);
}

// The portable program that belongs to a compiled one, or "" if there is none.
static String findWasmFor(const String& aotPath) {
    String wasmPath = aotPath.substring(0, aotPath.length() - 4) + ".wasm";
    if (FileSystem::exists(wasmPath.c_str())) return wasmPath;
    int lastSlash = aotPath.lastIndexOf('/');
    if (lastSlash >= 0) {
        String mainWasm = aotPath.substring(0, lastSlash + 1) + "main.wasm";
        if (FileSystem::exists(mainWasm.c_str())) return mainWasm;
    }
    return "";
}

// A compiled program is made for one kind of processor. Its first section says which one, by the number that ELF
// files use. This has to be known before loading: that begins with asking for executable memory.
static bool isForThisProcessor(const uint8_t* aot, size_t size) {
#if defined(__XTENSA__)
    const uint16_t machine = 94;
#else
    const uint16_t machine = 243; // RISC-V
#endif
    return size >= 24 && (aot[22] | (aot[23] << 8)) == machine;
}

void WAMRRuntime::executeLoadedBinary(const char* filePath, size_t fileSize, TFT_eSPI* tft) {
    String program = String(filePath);
    program.toLowerCase();
    if (program.endsWith(".aot") && !isForThisProcessor(s_binaryBuf, fileSize)) {
        wamr_free(s_binaryBuf);
        s_binaryBuf = nullptr;
        String wasmPath = findWasmFor(filePath);
        if (wasmPath.length() > 0) {
            Serial.printf("[WAMRRuntime] %s is for another processor, running %s\n", filePath, wasmPath.c_str());
            runFileImpl(wasmPath.c_str(), tft);
            return;
        }
        showErrorScreen("WAMR Load Error", "Compiled for another processor");
        WAMRBindings::setSandboxRoot("");
        return;
    }

    char errorBuf[128] = {0};
    s_module = wasm_runtime_load(s_binaryBuf, (uint32_t)fileSize, errorBuf, sizeof(errorBuf));
    if (!s_module) {
        String pathStr = String(filePath);
        String lowerPath = pathStr;
        lowerPath.toLowerCase();
        if (lowerPath.endsWith(".aot") && strstr(errorBuf, "allocate memory") != nullptr) {
            String wasmPath = findWasmFor(pathStr);
            bool hasWasm = (wasmPath.length() > 0);
            bool runWasm = showAotIramRecoveryScreen(filePath, fileSize, hasWasm ? wasmPath.c_str() : nullptr);
            wamr_free(s_binaryBuf);
            s_binaryBuf = nullptr;
            if (runWasm && hasWasm) {
                runFileImpl(wasmPath.c_str(), tft);
                return;
            }
            WAMRBindings::setSandboxRoot("");
            return;
        }

        showErrorScreen("WAMR Load Error", errorBuf);
        wamr_free(s_binaryBuf);
        s_binaryBuf = nullptr;
        WAMRBindings::setSandboxRoot("");
        return;
    }

    const uint32_t stackSize = 16 * 1024;
    const uint32_t heapSize  = 64 * 1024;
    s_moduleInst = wasm_runtime_instantiate(s_module, stackSize, heapSize, errorBuf, sizeof(errorBuf));
    if (!s_moduleInst) {
        showErrorScreen("WAMR Instantiate Error", errorBuf);
        wasm_runtime_unload(s_module);
        s_module = nullptr;
        wamr_free(s_binaryBuf);
        s_binaryBuf = nullptr;
        WAMRBindings::setSandboxRoot("");
        return;
    }

    s_execEnv = wasm_runtime_create_exec_env(s_moduleInst, stackSize);
    if (!s_execEnv) {
        showErrorScreen("WAMR ExecEnv Error", "Failed to create execution env");
        wasm_runtime_deinstantiate(s_moduleInst);
        s_moduleInst = nullptr;
        wasm_runtime_unload(s_module);
        s_module = nullptr;
        wamr_free(s_binaryBuf);
        s_binaryBuf = nullptr;
        WAMRBindings::setSandboxRoot("");
        return;
    }

    s_wamrStartMs = millis();
    Serial.printf("[WAMRRuntime] Executing main for: %s (tft=%p)\n", filePath, (void*)tft);
    const char* app_argv[] = { filePath };
    bool ok = wasm_application_execute_main(s_moduleInst, 1, (char**)app_argv);
    uint32_t elapsed = millis() - s_wamrStartMs;
    const char* exc = wasm_runtime_get_exception(s_moduleInst);
    Serial.printf("[WAMRRuntime] App finished in %u ms (ok=%d, exc=%s, exitReq=%d)\n",
                  (unsigned int)elapsed, ok ? 1 : 0, exc ? exc : "none", s_exitRequested ? 1 : 0);
    if (!ok && exc && strlen(exc) > 0) {
        if (s_exitRequested || strstr(exc, "OS_EXIT") != nullptr) {
            s_lastRunOk = true;
        } else {
            showErrorScreen("WAMR Runtime Exception", exc);
        }
    } else if (ok) {
        s_lastRunOk = true;
    }

    WAMRBindings::cleanup();
    WAMRBindings::setSandboxRoot("");
    WAMRBindings::setActiveFilePath("");

    if (s_execEnv) {
        wasm_runtime_destroy_exec_env(s_execEnv);
        s_execEnv = nullptr;
    }
    if (s_moduleInst) {
        wasm_runtime_deinstantiate(s_moduleInst);
        s_moduleInst = nullptr;
    }
    if (s_module) {
        wasm_runtime_unload(s_module);
        s_module = nullptr;
    }
    if (s_binaryBuf) {
        wamr_free(s_binaryBuf);
        s_binaryBuf = nullptr;
    }
}

bool WAMRRuntime::prepareWamrSession(const char* filePath, TFT_eSPI* tft) {
    s_lastRunOk = false;
    s_tft = tft;
    s_exitRequested = false;
    s_programmaticExit = false;

    if (!init()) {
        showErrorScreen("WAMR Init Failed", "Could not initialize WebAssembly runtime");
        return false;
    }

    WAMRBindings::registerAll(tft);
    resetTftState(tft);

    String pathStr = String(filePath);
    int lastSlash = pathStr.lastIndexOf('/');
    WAMRBindings::setSandboxRoot(lastSlash >= 0 ? pathStr.substring(0, lastSlash + 1) : String(""));
    WAMRBindings::setActiveFilePath(filePath);
    return true;
}

void WAMRRuntime::runBufferImpl(const uint8_t* wasmBuf, size_t wasmSize, const char* virtualPath, TFT_eSPI* tft) {
    if (!wasmBuf || wasmSize == 0) return;
    const char* label = (virtualPath && virtualPath[0]) ? virtualPath : "/local/browser_data/main.wasm";
    if (!prepareWamrSession(label, tft)) return;

    s_binaryBuf = (uint8_t*)wamr_alloc(wasmSize);
    if (!s_binaryBuf) {
        showErrorScreen("Out Of Ram Error", "Failed to allocate buffer for Wasm binary");
        WAMRBindings::setSandboxRoot("");
        return;
    }
    memcpy_P(s_binaryBuf, wasmBuf, wasmSize);

    executeLoadedBinary(label, wasmSize, tft);
}

void WAMRRuntime::runFileImpl(const char* filePath, TFT_eSPI* tft) {
    if (!prepareWamrSession(filePath, tft)) return;

    size_t fileSize = FileSystem::getFileSize(filePath);
    if (fileSize == 0) {
        showErrorScreen("WAMR Load Error", "File is empty or missing");
        WAMRBindings::setSandboxRoot("");
        return;
    }

    s_binaryBuf = (uint8_t*)wamr_alloc(fileSize);
    if (!s_binaryBuf) {
        showErrorScreen("Out Of Ram Error", "Failed to allocate buffer for Wasm binary");
        WAMRBindings::setSandboxRoot("");
        return;
    }

    {
        FSLockGuard lock;
        File f = FileSystem::openFile(filePath, "r");
        if (!f) {
            wamr_free(s_binaryBuf);
            s_binaryBuf = nullptr;
            showErrorScreen("WAMR Open Error", filePath);
            WAMRBindings::setSandboxRoot("");
            return;
        }
        size_t bytesRead = f.read(s_binaryBuf, fileSize);
        f.close();
        if (bytesRead != fileSize) {
            wamr_free(s_binaryBuf);
            s_binaryBuf = nullptr;
            showErrorScreen("WAMR Read Error", "Incomplete binary read");
            WAMRBindings::setSandboxRoot("");
            return;
        }
    }

    executeLoadedBinary(filePath, fileSize, tft);
}
