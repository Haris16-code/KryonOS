#include "GT911.h"

static const uint8_t GT911_ADDRESSES[] = {0x5D, 0x14}; // chosen by the level of the INT pin during a reset
static const uint16_t GT911_REG_STATUS = 0x814E;       // bit 7: a new frame is ready, bits 0-3: fingers
static const uint16_t GT911_REG_POINT1 = 0x8150;       // X low, X high, Y low, Y high
static const uint32_t GT911_HOLD_MS = 80;              // a missed frame is not yet a lifted finger
static const uint32_t GT911_STALE_MS = 128;            // a frame that waited longer may be an old touch

bool GT911::begin(int sda, int scl, int rst) {
    if (found()) return true;

    if (rst >= 0) {
        pinMode(rst, OUTPUT);
        digitalWrite(rst, LOW);
        delay(10);
        digitalWrite(rst, HIGH);
        delay(60);
    }

    _bus.begin(sda, scl, 400000);
    _bus.setTimeOut(20);
    for (uint8_t address : GT911_ADDRESSES) {
        _bus.beginTransmission(address);
        if (_bus.endTransmission() != 0) continue;
        _address = address;
        clearStatus();
        return true;
    }
    return false;
}

bool GT911::readRegister(uint16_t reg, uint8_t *data, size_t length) {
    _bus.beginTransmission(_address);
    _bus.write((uint8_t)(reg >> 8));
    _bus.write((uint8_t)(reg & 0xFF));
    if (_bus.endTransmission(false) != 0) return false;
    if (_bus.requestFrom((int)_address, (int)length) != (int)length) return false;
    for (size_t i = 0; i < length; i++) data[i] = _bus.read();
    return true;
}

// The controller prepares the next frame only after the last one has been acknowledged.
void GT911::clearStatus(void) {
    _bus.beginTransmission(_address);
    _bus.write((uint8_t)(GT911_REG_STATUS >> 8));
    _bus.write((uint8_t)(GT911_REG_STATUS & 0xFF));
    _bus.write((uint8_t)0);
    _bus.endTransmission();
}

bool GT911::read(uint16_t *x, uint16_t *y) {
    if (!found()) return false;

    uint8_t status = 0;
    bool answered = readRegister(GT911_REG_STATUS, &status, 1);
    if (millis() - _lastReadMs > GT911_STALE_MS) {
        // Nobody has asked for a while. The waiting frame may show a finger that is long gone, so it is
        // dropped and the next one, due within two report periods, is taken instead.
        clearStatus();
        _down = false;
        status = 0;
        for (uint32_t start = millis(); !(status & 0x80) && millis() - start < 25;) {
            delay(1);
            answered = readRegister(GT911_REG_STATUS, &status, 1);
        }
    }
    _lastReadMs = millis();

    if (answered && (status & 0x80)) {
        uint8_t fingers = status & 0x0F;
        uint8_t point[4];
        if (fingers == 0) {
            _down = false;
        } else if (fingers <= 5 && readRegister(GT911_REG_POINT1, point, sizeof(point))) {
            _x = point[0] | ((uint16_t)point[1] << 8);
            _y = point[2] | ((uint16_t)point[3] << 8);
            _down = true;
            _lastFrameMs = millis();
        }
        clearStatus();
    } else if (_down && millis() - _lastFrameMs > GT911_HOLD_MS) {
        _down = false;
    }

    if (!_down) return false;
    if (x) *x = _x;
    if (y) *y = _y;
    return true;
}
