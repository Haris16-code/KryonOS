#include "WAMRBindings.h"
#include "../../BindingBridge.h"
#include "../../JSBindings.h"
#include "../../../Hal/PWM/PWMEngine.h"
#include "../../../Hal/I2C/I2CEngine.h"
#include "../../../Hal/Crypto/CryptoEngine.h"
#include "../../../Hal/Boards/Board.h"
#include "../../../Hal/Microphone/Microphone.h"
#include <math.h>
#include <esp_random.h>

// ============================================================================
// GPIO
// ============================================================================
// An error in the app instead of a board that stands still
static bool isPinAllowed(wasm_exec_env_t env, int32_t pin) {
    if (isUsablePin(pin)) return true;
    wasm_runtime_set_exception(wasm_runtime_get_module_inst(env), "this pin does not exist or belongs to the memory of the board");
    return false;
}

static void w_pinMode(wasm_exec_env_t env, int32_t pin, int32_t mode) { if (isPinAllowed(env, pin)) pinMode(pin, mode); }
static void w_digitalWrite(wasm_exec_env_t env, int32_t pin, int32_t val) { (void)env; digitalWrite(pin, val); }
static int32_t w_digitalRead(wasm_exec_env_t env, int32_t pin) { (void)env; return digitalRead(pin); }
static int32_t w_analogRead(wasm_exec_env_t env, int32_t pin) { (void)env; return analogRead(pin); }
static void w_analogWrite(wasm_exec_env_t env, int32_t pin, int32_t val) { if (isPinAllowed(env, pin)) analogWrite(pin, val); }
static uint32_t w_pulseIn(wasm_exec_env_t env, int32_t pin, int32_t state, uint32_t timeout) {
    (void)env;
    return (uint32_t)pulseIn(pin, state, timeout);
}

// ============================================================================
// PWM (PWMEngine)
// ============================================================================
static int32_t w_pwm_setup(wasm_exec_env_t env, int32_t pin, uint32_t freq, int32_t res, int32_t ch) {
    (void)env; return PWMEngine::setup(pin, freq, (uint8_t)res, ch);
}
static int32_t w_pwm_write(wasm_exec_env_t env, int32_t pin, uint32_t duty) {
    (void)env; return PWMEngine::write(pin, duty) ? 1 : 0;
}
static int32_t w_pwm_setDuty(wasm_exec_env_t env, int32_t pin, float pct) {
    (void)env; return PWMEngine::setDuty(pin, pct) ? 1 : 0;
}
static int32_t w_pwm_setFrequency(wasm_exec_env_t env, int32_t pin, uint32_t freq) {
    (void)env; return PWMEngine::setFrequency(pin, freq) ? 1 : 0;
}
static int32_t w_pwm_setTone(wasm_exec_env_t env, int32_t pin, uint32_t freq, uint32_t durMs) {
    (void)env; return PWMEngine::setTone(pin, freq, durMs) ? 1 : 0;
}
static int32_t w_pwm_stopTone(wasm_exec_env_t env, int32_t pin) {
    (void)env; return PWMEngine::stopTone(pin) ? 1 : 0;
}
static int32_t w_pwm_setServo(wasm_exec_env_t env, int32_t pin, float angle, uint32_t minUs, uint32_t maxUs) {
    (void)env; return PWMEngine::setServo(pin, angle, minUs, maxUs) ? 1 : 0;
}
static int32_t w_pwm_detach(wasm_exec_env_t env, int32_t pin) {
    (void)env; return PWMEngine::detach(pin) ? 1 : 0;
}
static int32_t w_pwm_getChannel(wasm_exec_env_t env, int32_t pin) {
    (void)env; return PWMEngine::getChannel(pin);
}
static void w_pwm_reset(wasm_exec_env_t env) { (void)env; PWMEngine::reset(); }

// ============================================================================
// I2C (I2CEngine)
// ============================================================================
static int32_t w_i2c_begin(wasm_exec_env_t env, int32_t sda, int32_t scl, uint32_t freq) {
    (void)env; return I2CEngine::begin(sda, scl, freq) ? 1 : 0;
}
static int32_t w_i2c_end(wasm_exec_env_t env) { (void)env; return I2CEngine::end() ? 1 : 0; }
static int32_t w_i2c_scan(wasm_exec_env_t env, uint32_t out_buf, uint32_t max_len) {
    std::vector<uint8_t> addrs = I2CEngine::scan();
    return wamr_write_bytes(env, out_buf, max_len, addrs.data(), addrs.size());
}
static int32_t w_i2c_ping(wasm_exec_env_t env, int32_t addr) {
    (void)env; return I2CEngine::ping((uint8_t)addr) ? 1 : 0;
}
static int32_t w_i2c_readReg(wasm_exec_env_t env, int32_t addr, int32_t reg) {
    (void)env; return I2CEngine::readReg((uint8_t)addr, (uint8_t)reg);
}
static int32_t w_i2c_writeReg(wasm_exec_env_t env, int32_t addr, int32_t reg, int32_t val) {
    (void)env; return I2CEngine::writeReg((uint8_t)addr, (uint8_t)reg, (uint8_t)val) ? 1 : 0;
}
static int32_t w_i2c_readReg16(wasm_exec_env_t env, int32_t addr, int32_t reg, int32_t littleEndian) {
    (void)env; return I2CEngine::readReg16((uint8_t)addr, (uint8_t)reg, littleEndian != 0);
}
static int32_t w_i2c_writeReg16(wasm_exec_env_t env, int32_t addr, int32_t reg, int32_t val, int32_t littleEndian) {
    (void)env; return I2CEngine::writeReg16((uint8_t)addr, (uint8_t)reg, (uint16_t)val, littleEndian != 0) ? 1 : 0;
}
static int32_t w_i2c_readRegBytes(wasm_exec_env_t env, int32_t addr, int32_t reg, int32_t len, uint32_t out_buf) {
    if (len <= 0) return 0;
    std::vector<uint8_t> data;
    if (!I2CEngine::readRegBytes((uint8_t)addr, (uint8_t)reg, (size_t)len, data)) return -1;
    return wamr_write_bytes(env, out_buf, (uint32_t)len, data.data(), data.size());
}
static int32_t w_i2c_write(wasm_exec_env_t env, int32_t addr, uint32_t buf_off, uint32_t len) {
    const uint8_t* ptr = (const uint8_t*)wamr_get_ptr(env, buf_off, len);
    if (!ptr) return 0;
    return I2CEngine::writeRaw((uint8_t)addr, ptr, len) ? 1 : 0;
}
static int32_t w_i2c_read(wasm_exec_env_t env, int32_t addr, uint32_t len, uint32_t out_buf) {
    std::vector<uint8_t> data;
    if (!I2CEngine::readRaw((uint8_t)addr, len, data)) return -1;
    return wamr_write_bytes(env, out_buf, len, data.data(), data.size());
}
static void w_i2c_reset(wasm_exec_env_t env) { (void)env; I2CEngine::reset(); }

// ============================================================================
// Crypto (CryptoEngine)
// ============================================================================
static int32_t w_crypto_sha256(wasm_exec_env_t env, uint32_t in_str, uint32_t out_buf, uint32_t max_len) {
    const char* s = wamr_get_str(env, in_str);
    if (!s) return -1;
    return wamr_write_str(env, out_buf, max_len, CryptoEngine::sha256(String(s)).c_str());
}
static int32_t w_crypto_sha512(wasm_exec_env_t env, uint32_t in_str, uint32_t out_buf, uint32_t max_len) {
    const char* s = wamr_get_str(env, in_str);
    if (!s) return -1;
    return wamr_write_str(env, out_buf, max_len, CryptoEngine::sha512(String(s)).c_str());
}
static int32_t w_crypto_hmacSha256(wasm_exec_env_t env, uint32_t key_str, uint32_t msg_str, uint32_t out_buf, uint32_t max_len) {
    const char* k = wamr_get_str(env, key_str);
    const char* m = wamr_get_str(env, msg_str);
    if (!k || !m) return -1;
    return wamr_write_str(env, out_buf, max_len, CryptoEngine::hmacSha256(String(k), String(m)).c_str());
}
static int32_t w_crypto_aesEncrypt(wasm_exec_env_t env, uint32_t pt_str, uint32_t key_str, uint32_t iv_str, uint32_t out_buf, uint32_t max_len) {
    const char* pt = wamr_get_str(env, pt_str);
    const char* key = wamr_get_str(env, key_str);
    const char* iv = wamr_get_str(env, iv_str);
    if (!pt || !key || !iv) return -1;
    return wamr_write_str(env, out_buf, max_len, CryptoEngine::aesEncrypt(String(pt), String(key), String(iv)).c_str());
}
static int32_t w_crypto_aesDecrypt(wasm_exec_env_t env, uint32_t ct_str, uint32_t key_str, uint32_t iv_str, uint32_t out_buf, uint32_t max_len) {
    const char* ct = wamr_get_str(env, ct_str);
    const char* key = wamr_get_str(env, key_str);
    const char* iv = wamr_get_str(env, iv_str);
    if (!ct || !key || !iv) return -1;
    return wamr_write_str(env, out_buf, max_len, CryptoEngine::aesDecrypt(String(ct), String(key), String(iv)).c_str());
}
static int32_t w_crypto_randomBytes(wasm_exec_env_t env, int32_t len, uint32_t out_buf, uint32_t max_len) {
    if (len <= 0) return 0;
    return wamr_write_str(env, out_buf, max_len, CryptoEngine::randomBytes((size_t)len).c_str());
}
static int32_t w_crypto_rsaVerify(wasm_exec_env_t env, uint32_t pub_str, uint32_t msg_str, uint32_t sig_str) {
    const char* pub = wamr_get_str(env, pub_str);
    const char* msg = wamr_get_str(env, msg_str);
    const char* sig = wamr_get_str(env, sig_str);
    if (!pub || !msg || !sig) return 0;
    return CryptoEngine::rsaVerify(String(pub), String(msg), String(sig)) ? 1 : 0;
}

// ============================================================================
// Device Info (Board)
// ============================================================================
static int32_t w_device_getName(wasm_exec_env_t env, uint32_t out_buf, uint32_t max_len) {
    return wamr_write_str(env, out_buf, max_len, getBoardModelName());
}
static int32_t w_device_hasTrackball(wasm_exec_env_t env) { (void)env; return hasTrackball() ? 1 : 0; }
static int32_t w_device_hasKeyboard(wasm_exec_env_t env)  { (void)env; return hasKeyboard() ? 1 : 0; }
static int32_t w_device_hasSpeaker(wasm_exec_env_t env)   { (void)env; return hasSpeaker() ? 1 : 0; }
static int32_t w_device_hasMicrophone(wasm_exec_env_t env) { (void)env; return Microphone::isAvailable() ? 1 : 0; }
static int32_t w_device_hasRGB(wasm_exec_env_t env)       { (void)env; return hasRGBLED() ? 1 : 0; }
static int32_t w_device_setRGB(wasm_exec_env_t env, int32_t r, int32_t g, int32_t b) {
    (void)env;
    if (!hasRGBLED()) return 0;
    setRGBLED((uint8_t)constrain(r, 0, 255), (uint8_t)constrain(g, 0, 255), (uint8_t)constrain(b, 0, 255));
    return 1;
}
static int32_t w_device_hasTouch(wasm_exec_env_t env)     { (void)env; return hasTouch() ? 1 : 0; }
static int32_t w_device_hasBattery(wasm_exec_env_t env)   { (void)env; return hasBattery() ? 1 : 0; }
static int32_t w_device_getBatteryPercent(wasm_exec_env_t env) { (void)env; return getBatteryPercent(); }
static float w_device_getBatteryVoltage(wasm_exec_env_t env)   { (void)env; return getBatteryVoltage(); }
static int32_t w_device_isCharging(wasm_exec_env_t env)        { (void)env; return isChargerConnected() ? 1 : 0; }
static void w_device_setBrightness(wasm_exec_env_t env, int32_t lvl) { (void)env; setBacklightLevel((uint8_t)lvl); }
static int32_t w_device_getBrightness(wasm_exec_env_t env)     { (void)env; return getBacklightLevel(); }

// ============================================================================
// FastMath
// ============================================================================
static float w_math_sin(wasm_exec_env_t env, float x) { (void)env; return sinf(x); }
static float w_math_cos(wasm_exec_env_t env, float x) { (void)env; return cosf(x); }
static float w_math_tan(wasm_exec_env_t env, float x) { (void)env; return tanf(x); }
static float w_math_asin(wasm_exec_env_t env, float x) { (void)env; return asinf(x); }
static float w_math_acos(wasm_exec_env_t env, float x) { (void)env; return acosf(x); }
static float w_math_atan2(wasm_exec_env_t env, float y, float x) { (void)env; return atan2f(y, x); }
static float w_math_sqrt(wasm_exec_env_t env, float x) { (void)env; return sqrtf(x); }
static float w_math_hypot(wasm_exec_env_t env, float x, float y) { (void)env; return hypotf(x, y); }
static float w_math_clamp(wasm_exec_env_t env, float v, float lo, float hi) { (void)env; return v < lo ? lo : (v > hi ? hi : v); }
static float w_math_lerp(wasm_exec_env_t env, float a, float b, float t) { (void)env; return a + (b - a) * t; }
static float w_math_map(wasm_exec_env_t env, float v, float inMin, float inMax, float outMin, float outMax) {
    (void)env;
    if (inMax == inMin) return outMin;
    return outMin + (v - inMin) * (outMax - outMin) / (inMax - inMin);
}
static float w_math_random(wasm_exec_env_t env) { (void)env; return (float)(esp_random() & 0xFFFFFF) / (float)0x1000000; }
static float w_math_randomRange(wasm_exec_env_t env, float lo, float hi) {
    (void)env;
    return lo + (float)(JSBindings::randomForRange() >> 8) / (float)0x1000000 * (hi - lo);
}
static float w_math_vec3Distance(wasm_exec_env_t env, float x0, float y0, float z0, float x1, float y1, float z1) {
    (void)env;
    float dx = x1 - x0, dy = y1 - y0, dz = z1 - z0;
    return sqrtf(dx * dx + dy * dy + dz * dz);
}
static float w_math_dot3(wasm_exec_env_t env, float x0, float y0, float z0, float x1, float y1, float z1) {
    (void)env;
    return x0 * x1 + y0 * y1 + z0 * z1;
}
static void w_math_cross3(wasm_exec_env_t env, float x0, float y0, float z0, float x1, float y1, float z1, uint32_t out_off) {
    float* out = (float*)wamr_get_ptr(env, out_off, 3 * sizeof(float));
    if (!out) return;
    out[0] = y0 * z1 - z0 * y1;
    out[1] = z0 * x1 - x0 * z1;
    out[2] = x0 * y1 - y0 * x1;
}
static void w_math_mat4Identity(wasm_exec_env_t env, uint32_t out_off) {
    float* m = (float*)wamr_get_ptr(env, out_off, 16 * sizeof(float));
    if (!m) return;
    memset(m, 0, 16 * sizeof(float));
    m[0] = m[5] = m[10] = m[15] = 1.0f;
}
static void w_math_mat4Multiply(wasm_exec_env_t env, uint32_t a_off, uint32_t b_off, uint32_t out_off) {
    const float* a = (const float*)wamr_get_ptr(env, a_off, 16 * sizeof(float));
    const float* b = (const float*)wamr_get_ptr(env, b_off, 16 * sizeof(float));
    float* out = (float*)wamr_get_ptr(env, out_off, 16 * sizeof(float));
    if (!a || !b || !out) return;
    float tmp[16];
    for (int r = 0; r < 4; r++) {
        for (int c = 0; c < 4; c++) {
            tmp[r * 4 + c] = a[r * 4 + 0] * b[0 * 4 + c] + a[r * 4 + 1] * b[1 * 4 + c] +
                             a[r * 4 + 2] * b[2 * 4 + c] + a[r * 4 + 3] * b[3 * 4 + c];
        }
    }
    memcpy(out, tmp, sizeof(tmp));
}

static NativeSymbol g_hw_natives[] = {
    // GPIO
    { "pinMode",      (void*)w_pinMode,      "(ii)",   nullptr },
    { "digitalWrite", (void*)w_digitalWrite, "(ii)",   nullptr },
    { "digitalRead",  (void*)w_digitalRead,  "(i)i",  nullptr },
    { "analogRead",   (void*)w_analogRead,   "(i)i",  nullptr },
    { "analogWrite",  (void*)w_analogWrite,  "(ii)",   nullptr },
    { "pulseIn",      (void*)w_pulseIn,      "(iii)i", nullptr },
    // PWM
    { "pwmSetup",        (void*)w_pwm_setup,        "(iiii)i", nullptr },
    { "pwmWrite",        (void*)w_pwm_write,        "(ii)i",   nullptr },
    { "pwmSetDuty",      (void*)w_pwm_setDuty,      "(if)i",   nullptr },
    { "pwmSetFrequency", (void*)w_pwm_setFrequency, "(ii)i",   nullptr },
    { "pwmSetTone",      (void*)w_pwm_setTone,      "(iii)i",  nullptr },
    { "pwmStopTone",     (void*)w_pwm_stopTone,     "(i)i",    nullptr },
    { "pwmSetServo",     (void*)w_pwm_setServo,     "(ifii)i", nullptr },
    { "pwmDetach",       (void*)w_pwm_detach,       "(i)i",    nullptr },
    { "pwmGetChannel",   (void*)w_pwm_getChannel,   "(i)i",    nullptr },
    { "pwmReset",        (void*)w_pwm_reset,        "()",      nullptr },
    // I2C
    { "i2cBegin",        (void*)w_i2c_begin,        "(iii)i",  nullptr },
    { "i2cEnd",          (void*)w_i2c_end,          "()i",     nullptr },
    { "i2cScan",         (void*)w_i2c_scan,         "(ii)i",   nullptr },
    { "i2cPing",         (void*)w_i2c_ping,         "(i)i",    nullptr },
    { "i2cReadReg",      (void*)w_i2c_readReg,      "(ii)i",   nullptr },
    { "i2cWriteReg",     (void*)w_i2c_writeReg,     "(iii)i",  nullptr },
    { "i2cReadReg16",    (void*)w_i2c_readReg16,    "(iii)i",  nullptr },
    { "i2cWriteReg16",   (void*)w_i2c_writeReg16,   "(iiii)i", nullptr },
    { "i2cReadRegBytes", (void*)w_i2c_readRegBytes, "(iiii)i", nullptr },
    { "i2cWrite",        (void*)w_i2c_write,        "(iii)i",  nullptr },
    { "i2cRead",         (void*)w_i2c_read,         "(iii)i",  nullptr },
    { "i2cReset",        (void*)w_i2c_reset,        "()",      nullptr },
    // Crypto
    { "cryptoSha256",      (void*)w_crypto_sha256,      "(iii)i",   nullptr },
    { "cryptoSha512",      (void*)w_crypto_sha512,      "(iii)i",   nullptr },
    { "cryptoHmacSha256",  (void*)w_crypto_hmacSha256,  "(iiii)i",  nullptr },
    { "cryptoAesEncrypt",  (void*)w_crypto_aesEncrypt,  "(iiiii)i", nullptr },
    { "cryptoAesDecrypt",  (void*)w_crypto_aesDecrypt,  "(iiiii)i", nullptr },
    { "cryptoRandomBytes", (void*)w_crypto_randomBytes, "(iii)i",   nullptr },
    { "cryptoRsaVerify",   (void*)w_crypto_rsaVerify,   "(iii)i",   nullptr },
    // Device
    { "deviceGetName",           (void*)w_device_getName,           "(ii)i", nullptr },
    { "deviceHasTrackball",      (void*)w_device_hasTrackball,      "()i",   nullptr },
    { "deviceHasKeyboard",       (void*)w_device_hasKeyboard,       "()i",   nullptr },
    { "deviceHasSpeaker",        (void*)w_device_hasSpeaker,        "()i",   nullptr },
    { "deviceHasMicrophone",     (void*)w_device_hasMicrophone,     "()i",   nullptr },
    { "deviceHasRGB",            (void*)w_device_hasRGB,            "()i",   nullptr },
    { "deviceSetRGB",            (void*)w_device_setRGB,            "(iii)i", nullptr },
    { "deviceHasTouch",          (void*)w_device_hasTouch,          "()i",   nullptr },
    { "deviceHasBattery",        (void*)w_device_hasBattery,        "()i",   nullptr },
    { "deviceGetBatteryPercent", (void*)w_device_getBatteryPercent, "()i",   nullptr },
    { "deviceGetBatteryVoltage", (void*)w_device_getBatteryVoltage, "()f",   nullptr },
    { "deviceIsCharging",        (void*)w_device_isCharging,        "()i",   nullptr },
    { "deviceSetBrightness",     (void*)w_device_setBrightness,     "(i)",   nullptr },
    { "deviceGetBrightness",     (void*)w_device_getBrightness,     "()i",   nullptr },
    // Math
    { "mathSin",         (void*)w_math_sin,         "(f)f",     nullptr },
    { "mathCos",         (void*)w_math_cos,         "(f)f",     nullptr },
    { "mathTan",         (void*)w_math_tan,         "(f)f",     nullptr },
    { "mathAsin",        (void*)w_math_asin,        "(f)f",     nullptr },
    { "mathAcos",        (void*)w_math_acos,        "(f)f",     nullptr },
    { "mathAtan2",       (void*)w_math_atan2,       "(ff)f",    nullptr },
    { "mathSqrt",        (void*)w_math_sqrt,        "(f)f",     nullptr },
    { "mathHypot",       (void*)w_math_hypot,       "(ff)f",    nullptr },
    { "mathClamp",       (void*)w_math_clamp,       "(fff)f",   nullptr },
    { "mathLerp",        (void*)w_math_lerp,        "(fff)f",   nullptr },
    { "mathMap",         (void*)w_math_map,         "(fffff)f", nullptr },
    { "mathRandom",       (void*)w_math_random,       "()f",        nullptr },
    { "mathRandomRange",  (void*)w_math_randomRange,  "(ff)f",      nullptr },
    { "mathVec3Distance", (void*)w_math_vec3Distance, "(ffffff)f",  nullptr },
    { "mathDot3",         (void*)w_math_dot3,         "(ffffff)f",  nullptr },
    { "mathCross3",       (void*)w_math_cross3,       "(ffffffi)",  nullptr },
    { "mathMat4Identity", (void*)w_math_mat4Identity, "(i)",        nullptr },
    { "mathMat4Multiply", (void*)w_math_mat4Multiply, "(iii)",      nullptr },
};

void WAMRBindings::registerHardwareSymbols() {
    wasm_runtime_register_natives("kryon", g_hw_natives, sizeof(g_hw_natives) / sizeof(NativeSymbol));
}
