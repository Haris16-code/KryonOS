#ifndef HARIX_KERNEL_H
#define HARIX_KERNEL_H

#include <Arduino.h>
#include <TFT_eSPI.h>
#include "../../Runtime/duktape.h"

class HarixKernel {
public:
    static void init(TFT_eSPI *tft);
    static void runFile(const char* filePath);
    static void loop();
    static void executeJS(const char* jsCode);
    static String checkSyntax(const char* jsCode);
    static void checkJSError(duk_context *ctx, duk_int_t result);
    static void setExplicitExit(bool v) { s_explicitExit = v; }
    static bool consumeExplicitExit() { bool v = s_explicitExit; s_explicitExit = false; return v; }
    static duk_context *ctx;
    static TFT_eSPI *tftInstance;
private:
    static bool s_explicitExit;
};

#endif // HARIX_KERNEL_H
