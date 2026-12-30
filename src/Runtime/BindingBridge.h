#ifndef BINDING_BRIDGE_H
#define BINDING_BRIDGE_H

#include <Arduino.h>
#include "duktape.h"
#include "wamr/iwasm/include/wasm_export.h"
#include <string.h>

// ============================================================================
// WAMR Linear Memory Validation & Translation Helpers
// ============================================================================

inline const char* wamr_get_str(wasm_exec_env_t exec_env, uint32_t offset) {
    if (offset == 0) return nullptr;
    wasm_module_inst_t inst = wasm_runtime_get_module_inst(exec_env);
    if (!inst || !wasm_runtime_validate_app_str_addr(inst, offset)) return nullptr;
    return (const char*)wasm_runtime_addr_app_to_native(inst, offset);
}

inline void* wamr_get_ptr(wasm_exec_env_t exec_env, uint32_t offset, uint32_t size) {
    if (offset == 0 || size == 0) return nullptr;
    wasm_module_inst_t inst = wasm_runtime_get_module_inst(exec_env);
    if (!inst || !wasm_runtime_validate_app_addr(inst, offset, size)) return nullptr;
    return wasm_runtime_addr_app_to_native(inst, offset);
}

inline int32_t wamr_write_str(wasm_exec_env_t exec_env, uint32_t buf_offset, uint32_t max_len, const char* src) {
    if (buf_offset == 0 || max_len == 0) return -1;
    void* dst = wamr_get_ptr(exec_env, buf_offset, max_len);
    if (!dst) return -1;
    if (!src) {
        ((char*)dst)[0] = '\0';
        return 0;
    }
    size_t len = strlen(src);
    size_t copyLen = (len < (size_t)(max_len - 1)) ? len : (size_t)(max_len - 1);
    memcpy(dst, src, copyLen);
    ((char*)dst)[copyLen] = '\0';
    return (int32_t)len;
}

inline int32_t wamr_write_bytes(wasm_exec_env_t exec_env, uint32_t buf_offset, uint32_t max_len, const uint8_t* src, size_t len) {
    if (buf_offset == 0 || max_len == 0) return -1;
    void* dst = wamr_get_ptr(exec_env, buf_offset, max_len);
    if (!dst) return -1;
    size_t copyLen = (len < (size_t)max_len) ? len : (size_t)max_len;
    if (src && copyLen > 0) memcpy(dst, src, copyLen);
    return (int32_t)copyLen;
}

// delayMicroseconds() keeps the processor busy, and nothing can end it. Longer waits have to be left to delay().
static const int32_t LONGEST_BUSY_WAIT_US = 16383;

// A number far outside of the display, like the result of a division by zero, would keep the display library busy for
// minutes. So the drawing functions of both runtimes take none beyond this.
static const int32_t FARTHEST_COORDINATE = 32767;

template <typename... Numbers>
inline void limitCoordinates(Numbers&... numbers) {
    const int32_t limited[] = {(numbers = constrain(numbers, -FARTHEST_COORDINATE, FARTHEST_COORDINATE))...};
    (void)limited;
}

// ============================================================================
// Single-Source Dual-Runtime Binding Macros (Duktape JS + WAMR)
// Write a C++ function once in NativeAPI, then use KRYON_DUAL_FN_* to
// generate both the Duktape wrapper and the WAMR NativeSymbol wrapper.
// ============================================================================

#define KRYON_DUAL_FN_V_I(name, fn) \
    static duk_ret_t duk_##name(duk_context* ctx) { fn(duk_require_int(ctx, 0)); return 0; } \
    static void wamr_##name(wasm_exec_env_t env, int32_t a) { (void)env; fn(a); }

#define KRYON_DUAL_FN_V_II(name, fn) \
    static duk_ret_t duk_##name(duk_context* ctx) { fn(duk_require_int(ctx, 0), duk_require_int(ctx, 1)); return 0; } \
    static void wamr_##name(wasm_exec_env_t env, int32_t a, int32_t b) { (void)env; fn(a, b); }

#define KRYON_DUAL_FN_I_V(name, fn) \
    static duk_ret_t duk_##name(duk_context* ctx) { duk_push_int(ctx, fn()); return 1; } \
    static int32_t wamr_##name(wasm_exec_env_t env) { (void)env; return (int32_t)fn(); }

#define KRYON_DUAL_FN_I_I(name, fn) \
    static duk_ret_t duk_##name(duk_context* ctx) { duk_push_int(ctx, fn(duk_require_int(ctx, 0))); return 1; } \
    static int32_t wamr_##name(wasm_exec_env_t env, int32_t a) { (void)env; return (int32_t)fn(a); }

#define KRYON_DUAL_FN_F_F(name, fn) \
    static duk_ret_t duk_##name(duk_context* ctx) { duk_push_number(ctx, fn((float)duk_require_number(ctx, 0))); return 1; } \
    static float wamr_##name(wasm_exec_env_t env, float a) { (void)env; return (float)fn(a); }

#define KRYON_DUAL_FN_F_FF(name, fn) \
    static duk_ret_t duk_##name(duk_context* ctx) { duk_push_number(ctx, fn((float)duk_require_number(ctx, 0), (float)duk_require_number(ctx, 1))); return 1; } \
    static float wamr_##name(wasm_exec_env_t env, float a, float b) { (void)env; return (float)fn(a, b); }

#endif // BINDING_BRIDGE_H
