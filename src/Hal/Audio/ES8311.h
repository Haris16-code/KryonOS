#ifndef ES8311_H
#define ES8311_H

#include <Arduino.h>
#include <Wire.h>

// Everest ES8311 mono codec: a speaker output and an analogue microphone, set up over I2C.
//
// The board layer owns the I2C bus, which must be running, and the amplifier behind the codec. The sound
// itself comes over I2S: 16 bits, Philips format, the ESP32 as master with MCLK = 256 x sample rate. As long
// as that ratio stays, no register depends on the sample rate. The speaker plays the left slot.
class ES8311 {
public:
    explicit ES8311(TwoWire &bus, uint8_t address = 0x18) : _bus(bus), _address(address) {}

    // The I2S clocks must already run. The output is left silent, so that the amplifier can be switched on
    // without a pop. Takes about 70 ms.
    bool begin(void);

    bool setVolume(uint8_t percent); // 0 is silent, 1 to 100 are -47.5 to 0 dB

    // For tests: sends what the speaker gets back in the left slot, beside the microphone in the right one.
    bool setLoopback(bool on);

private:
    bool write(uint8_t reg, uint8_t value);
    int read(uint8_t reg); // -1 on a bus error

    TwoWire &_bus;
    uint8_t _address;
};

#endif // ES8311_H
