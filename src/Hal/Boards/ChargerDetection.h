#ifndef CHARGER_DETECTION_H
#define CHARGER_DETECTION_H

#include <Arduino.h>
#include <soc/usb_serial_jtag_reg.h>

#if !defined(USB_SERIAL_JTAG_FRAM_NUM_REG) // the ESP32-P4 has another name for it
#define USB_SERIAL_JTAG_FRAM_NUM_REG USB_DEVICE_FRAM_NUM_REG
#endif

// Whether a charger is connected, for boards on which neither the USB voltage nor the charger's status
// reaches a pin. For boards whose USB socket goes to the chip's own USB Serial/JTAG port.
class ChargerDetection {
public:
    bool update(float batteryVoltage) {
        // A computer on the USB socket sends a frame number every millisecond, and so it also charges
        if (!_started) { // the first answer is already the right one
            _started = true;
            _lastFrame = REG_READ(USB_SERIAL_JTAG_FRAM_NUM_REG);
            delay(3);
        }
        const uint32_t frame = REG_READ(USB_SERIAL_JTAG_FRAM_NUM_REG);
        if (frame != _lastFrame) {
            _lastFrame = frame;
            _frameAt = millis();
            _framesSeen = true;
        }
        const bool computer = _framesSeen && millis() - _frameAt < 2500;

        // A plain charger only shows when it has brought the battery to its full voltage. That lasts until the
        // voltage is clearly lower, or the noise of the reading would switch it on and off.
        if (batteryVoltage >= 4.18f) _full = true;
        else if (batteryVoltage < 4.13f) _full = false;

        return computer || _full;
    }

private:
    uint32_t _lastFrame = 0, _frameAt = 0;
    bool _started = false, _framesSeen = false, _full = false;
};

#endif // CHARGER_DETECTION_H
