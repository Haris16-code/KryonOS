#ifndef WAMR_RUNTIME_H
#define WAMR_RUNTIME_H

#include <Arduino.h>
#include <TFT_eSPI.h>
#include "iwasm/include/wasm_export.h"

class WAMRRuntime {
public:
    static bool init();
    static void shutdown();
    static void runFile(const char* filePath, TFT_eSPI* tft);
    static void runFileImpl(const char* filePath, TFT_eSPI* tft);
    static void runBuffer(const uint8_t* wasmBuf, size_t wasmSize, const char* virtualPath, TFT_eSPI* tft);
    static void runBufferImpl(const uint8_t* wasmBuf, size_t wasmSize, const char* virtualPath, TFT_eSPI* tft);

    // Callback & exit helpers for running apps
    static bool isRunning() { return s_moduleInst != nullptr; }
    static wasm_module_inst_t getModuleInst() { return s_moduleInst; }
    static wasm_exec_env_t getExecEnv() { return s_execEnv; }
    static void requestExit() { s_exitRequested = true; }
    static void requestProgrammaticExit() { s_exitRequested = true; s_programmaticExit = true; }
    static bool shouldExit();
    static bool wasProgrammaticExit() { return s_programmaticExit; }
    static bool didLastRunFail() { return !s_lastRunOk; }

    // Invoke an exported Wasm function by name or table index (for callbacks)
    static bool callExportedVoid(const char* funcName);
    static bool callExportedInt(const char* funcName, uint32_t argc, uint32_t* argv);
    static bool callIndirect(uint32_t tableIndex, uint32_t argc, uint32_t* argv);

private:
    static bool s_initialized;
    static wasm_module_t s_module;
    static wasm_module_inst_t s_moduleInst;
    static wasm_exec_env_t s_execEnv;
    static uint8_t* s_binaryBuf;
    static bool s_exitRequested;
    static bool s_programmaticExit;
    static bool s_lastRunOk;
    static TFT_eSPI* s_tft;

    static void showErrorScreen(const char* title, const char* msg);
    static bool showAotIramRecoveryScreen(const char* aotPath, size_t aotSize, const char* wasmFallbackPath);
    static bool prepareWamrSession(const char* filePath, TFT_eSPI* tft);
    static void executeLoadedBinary(const char* filePath, size_t fileSize, TFT_eSPI* tft);
};

#endif // WAMR_RUNTIME_H
