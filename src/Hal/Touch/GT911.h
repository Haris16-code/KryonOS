#ifndef GT911_H
#define GT911_H

#include <Arduino.h>
#include <Wire.h>

// Goodix GT911 capacitive touch controller, polled over I2C. The interrupt line is not used.
class GT911 {
public:
    explicit GT911(TwoWire &bus) : _bus(bus) {}

    // Starts the bus and looks for the controller at both of its addresses. A reset pin of -1 means none.
    bool begin(int sda, int scl, int rst = -1);

    // The first finger in the controller's own coordinates. False when nothing touches the panel.
    bool read(uint16_t *x, uint16_t *y);

    bool found(void) const { return _address != 0; }
    uint8_t address(void) const { return _address; }

private:
    bool readRegister(uint16_t reg, uint8_t *data, size_t length);
    void clearStatus(void);

    TwoWire &_bus;
    uint8_t _address = 0;
    bool _down = false;
    uint16_t _x = 0;
    uint16_t _y = 0;
    uint32_t _lastFrameMs = 0;
    uint32_t _lastReadMs = 0;
};

#endif // GT911_H
