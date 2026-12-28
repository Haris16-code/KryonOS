#ifndef JC8048W550C_PANEL_H
#define JC8048W550C_PANEL_H

#include <LovyanGFX.hpp>
#include <lgfx/v1/platforms/esp32s3/Panel_RGB.hpp>
#include "BoardConfig.h"
#include "BufferedRgbBus.h"

// The 800x480 RGB panel. It has no memory of its own: the ESP32-S3 keeps the picture in PSRAM and sends
// it out all the time.
class BoardPanel : public lgfx::LGFX_Device {
public:
    BoardPanel(void) {
        {
            auto cfg = _panel.config();
            cfg.memory_width = DISP_HOR_RES;
            cfg.memory_height = DISP_VER_RES;
            cfg.panel_width = DISP_HOR_RES;
            cfg.panel_height = DISP_VER_RES;
            _panel.config(cfg);
        }
        {
            auto cfg = _panel.config_detail();
            cfg.use_psram = 2; // the whole frame
            _panel.config_detail(cfg);
        }
        {
            static const int8_t dataPins[16] = LCD_DATA_PINS;
            auto cfg = _bus.config();
            cfg.panel = &_panel;
            cfg.pin_d0 = dataPins[0];
            cfg.pin_d1 = dataPins[1];
            cfg.pin_d2 = dataPins[2];
            cfg.pin_d3 = dataPins[3];
            cfg.pin_d4 = dataPins[4];
            cfg.pin_d5 = dataPins[5];
            cfg.pin_d6 = dataPins[6];
            cfg.pin_d7 = dataPins[7];
            cfg.pin_d8 = dataPins[8];
            cfg.pin_d9 = dataPins[9];
            cfg.pin_d10 = dataPins[10];
            cfg.pin_d11 = dataPins[11];
            cfg.pin_d12 = dataPins[12];
            cfg.pin_d13 = dataPins[13];
            cfg.pin_d14 = dataPins[14];
            cfg.pin_d15 = dataPins[15];
            cfg.pin_henable = LCD_DE_PIN;
            cfg.pin_vsync = LCD_VSYNC_PIN;
            cfg.pin_hsync = LCD_HSYNC_PIN;
            cfg.pin_pclk = LCD_PCLK_PIN;
            cfg.freq_write = LCD_PCLK_HZ;
            cfg.hsync_polarity = 0;
            cfg.hsync_front_porch = 8;
            cfg.hsync_pulse_width = 4;
            cfg.hsync_back_porch = 8;
            cfg.vsync_polarity = 0;
            cfg.vsync_front_porch = 8;
            cfg.vsync_pulse_width = 4;
            cfg.vsync_back_porch = 8;
            cfg.pclk_idle_high = 1;
            _bus.config(cfg);
        }
        _panel.setBus(&_bus);
        setPanel(&_panel);
    }

private:
    BufferedRgbBus _bus;
    lgfx::Panel_RGB _panel;
};

#endif // JC8048W550C_PANEL_H
