// Used by boards: lcdwiki-es3c28p, guition-jc8048w550c, guition-jc4880p443c
#ifndef CHARGER_DETECTION_H
#define CHARGER_DETECTION_H

#include <Arduino.h>
#include <soc/usb_serial_jtag_reg.h>

#if !defined(USB_SERIAL_JTAG_FRAM_NUM_REG) // the ESP32-P4 has another name for it
#define USB_SERIAL_JTAG_FRAM_NUM_REG USB_DEVICE_FRAM_NUM_REG
#endif

// Whether a charger is connected, for boards on which neither the USB voltage nor the charger's status
// reaches a pin. A computer is only recognised on a USB socket that goes to the chip's own USB Serial/JTAG port. On
// any other it counts as a plain charger.
class ChargerDetection {
public:
    bool update(float batteryVoltage) {
        const bool first = !_asked;
        if (millis() - _askedAt > 2000) _high = false; // nobody looked in between, an app was running for instance
        if (computerConnected()) {
            // It charges. The voltage of a full battery stays high after the cable is pulled, so it says nothing
            // until it has been low once. A computer that falls asleep looks just like a pulled cable.
            _full = _high = false;
            _ignoreVoltage = true;
            return true;
        }

        // A plain charger only shows when it has brought the battery to its full voltage and holds it there.
        // Without a battery the voltage wanders up and down within seconds.
        if (batteryVoltage < 4.13f) {
            _full = _high = _ignoreVoltage = false;
        } else if (batteryVoltage < 4.16f) {
            _high = false;
        } else if (batteryVoltage >= 4.18f && !_high && !_ignoreVoltage) {
            _high = true;
            _highSince = millis();
            if (first) _full = true; // at the start of the system it is not news
        }
        if (_high && millis() - _highSince >= 10000) _full = true;
        return _full;
    }

private:
    // A computer sends a frame number every millisecond.
    bool computerConnected() {
        if (!_asked || millis() - _askedAt > 2000) { // the number from the last time may be from another connection
            _frame = REG_READ(USB_SERIAL_JTAG_FRAM_NUM_REG);
            delay(3);
        }
        const uint32_t frame = REG_READ(USB_SERIAL_JTAG_FRAM_NUM_REG);
        if (frame != _frame) {
            _frame = frame;
            _frameAt = millis();
            _framesSeen = true;
        }
        _asked = true;
        _askedAt = millis();
        if (millis() - _frameAt >= 2500) _framesSeen = false;
        return _framesSeen;
    }

    uint32_t _frame = 0, _frameAt = 0, _askedAt = 0, _highSince = 0;
    bool _asked = false, _framesSeen = false;
    bool _high = false, _full = false, _ignoreVoltage = false;
};

#endif // CHARGER_DETECTION_H
