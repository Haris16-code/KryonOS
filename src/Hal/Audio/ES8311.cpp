#include "ES8311.h"

// Registers: ES8311 data sheet, revision 10.0. The order follows Espressif's esp_codec_dev and esp-bsp
// drivers (Apache-2.0).

bool ES8311::write(uint8_t reg, uint8_t value) {
    // One register at a time, so that the touch controller on the same bus gets its turn in between
    for (int attempt = 0; attempt < 2; attempt++) {
        _bus.beginTransmission(_address);
        _bus.write(reg);
        _bus.write(value);
        if (_bus.endTransmission() == 0) return true;
    }
    return false;
}

int ES8311::read(uint8_t reg) {
    _bus.beginTransmission(_address);
    _bus.write(reg);
    if (_bus.endTransmission(false) != 0) return -1;
    if (_bus.requestFrom((int)_address, 1) != 1) return -1;
    return _bus.read();
}

bool ES8311::begin(void) {
    write(0x44, 0x08); // the first write after power-up may be lost: it is repeated below
    if (read(0xFD) != 0x83 || read(0xFE) != 0x11) return false;

    // Reset every block. The registers keep their values if only the ESP32 was restarted, so all that
    // matter are written, the power-on values too.
    if (!write(0x00, 0x1F)) return false;
    delay(20);

    static const uint8_t START[][2] = {
        {0x00, 0x00},
        {0x01, 0x3F}, // all clocks on, from the MCLK pin
        {0x02, 0x00}, // MCLK as it is: neither divided nor multiplied
        {0x03, 0x10}, // ADC and DAC: 64 x oversampling
        {0x04, 0x10},
        {0x05, 0x00},
        {0x06, 0x03}, // BCLK not inverted
        {0x07, 0x00},
        {0x08, 0xFF},
        {0x44, 0x08}, // the microphone in both slots
        {0x09, 0x0C}, // speaker and microphone data: I2S format, 16 bits
        {0x0A, 0x0C},
        {0x0B, 0x00}, // no extra waiting while powering up
        {0x0C, 0x00},
        {0x10, 0x1F}, // analogue bias, as in Espressif's driver
        {0x11, 0x7F},
        {0x31, 0x60}, // speaker muted until the analogue part has settled
        {0x32, 0x00}, // and its volume at the lowest
        {0x37, 0x18}, // volume changes fade, no equaliser
        {0x14, 0x1A}, // microphone between MIC1P and MIC1N, amplified by 30 dB
        {0x15, 0x00},
        {0x16, 0x24}, // and by another 24 dB digitally, the chip's own default
        {0x17, 0xBF}, // microphone volume 0 dB
        {0x18, 0x00}, // no automatic level
        {0x1B, 0x0A}, // high-pass filter against the microphone's DC offset
        {0x1C, 0x6A},
        {0x00, 0x80}, // power up, as I2S slave
        {0x0D, 0x01}, // analogue supplies and references
        {0x0E, 0x02}, // microphone amplifier and ADC
        {0x12, 0x00}, // DAC
        {0x13, 0x10}, // output strong enough for a load
    };
    for (const auto &setting : START) {
        if (!write(setting[0], setting[1])) return false;
    }

    delay(50); // the reference voltage charges its capacitor
    return write(0x31, 0x00);
}

bool ES8311::setVolume(uint8_t percent) {
    // Half a decibel for each percent. The register goes further, but above 0xBF (0 dB) loud sound clips.
    if (percent > 100) percent = 100;
    return write(0x32, percent == 0 ? 0x00 : 0xBF - (100 - percent) * 96 / 100);
}

bool ES8311::setLoopback(bool on) { return write(0x44, on ? 0x48 : 0x08); }
