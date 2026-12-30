#ifndef JC4880P443C_PANEL_H
#define JC4880P443C_PANEL_H

#include <LovyanGFX.hpp>
#include <lgfx/v1/platforms/esp32p4/Bus_DSI.hpp>
#include <lgfx/v1/platforms/esp32p4/Panel_DSI.hpp>
#include "BoardConfig.h"

// The ST7701S needs this panel's own voltages, gamma and gate timing. With the controller's defaults
// the picture stays black.
class PanelST7701S : public lgfx::Panel_DSI {
protected:
    const uint8_t* getInitParams(size_t list) const override {
        // Each entry: number of bytes that follow, command, parameters. A 0 ends the list.
        static constexpr uint8_t setup[] = {
            6, 0xFF, 0x77, 0x01, 0x00, 0x00, 0x13,
            2, 0xEF, 0x08,
            6, 0xFF, 0x77, 0x01, 0x00, 0x00, 0x10,
            3, 0xC0, 0x63, 0x00,
            3, 0xC1, 0x0D, 0x02,
            3, 0xC2, 0x10, 0x08,
            2, 0xCC, 0x10,
            17, 0xB0, 0x80, 0x09, 0x53, 0x0C, 0xD0, 0x07, 0x0C, 0x09, 0x09, 0x28, 0x06, 0xD4, 0x13, 0x69, 0x2B, 0x71,
            17, 0xB1, 0x80, 0x94, 0x5A, 0x10, 0xD3, 0x06, 0x0A, 0x08, 0x08, 0x25, 0x03, 0xD3, 0x12, 0x66, 0x6A, 0x0D,
            6, 0xFF, 0x77, 0x01, 0x00, 0x00, 0x11,
            2, 0xB0, 0x5D,
            2, 0xB1, 0x58,
            2, 0xB2, 0x87,
            2, 0xB3, 0x80,
            2, 0xB5, 0x4E,
            2, 0xB7, 0x85,
            2, 0xB8, 0x21,
            3, 0xB9, 0x10, 0x1F,
            2, 0xBB, 0x03,
            2, 0xBC, 0x00,
            2, 0xC1, 0x78,
            2, 0xC2, 0x78,
            2, 0xD0, 0x88,
            4, 0xE0, 0x00, 0x3A, 0x02,
            12, 0xE1, 0x04, 0xA0, 0x00, 0xA0, 0x05, 0xA0, 0x00, 0xA0, 0x00, 0x40, 0x40,
            14, 0xE2, 0x30, 0x00, 0x40, 0x40, 0x32, 0xA0, 0x00, 0xA0, 0x00, 0xA0, 0x00, 0xA0, 0x00,
            5, 0xE3, 0x00, 0x00, 0x33, 0x33,
            3, 0xE4, 0x44, 0x44,
            17, 0xE5, 0x09, 0x2E, 0xA0, 0xA0, 0x0B, 0x30, 0xA0, 0xA0, 0x05, 0x2A, 0xA0, 0xA0, 0x07, 0x2C, 0xA0, 0xA0,
            5, 0xE6, 0x00, 0x00, 0x33, 0x33,
            3, 0xE7, 0x44, 0x44,
            17, 0xE8, 0x08, 0x2D, 0xA0, 0xA0, 0x0A, 0x2F, 0xA0, 0xA0, 0x04, 0x29, 0xA0, 0xA0, 0x06, 0x2B, 0xA0, 0xA0,
            8, 0xEB, 0x00, 0x00, 0x4E, 0x4E, 0x00, 0x00, 0x00,
            3, 0xEC, 0x08, 0x01,
            17, 0xED, 0xB0, 0x2B, 0x98, 0xA4, 0x56, 0x7F, 0xFF, 0xFF, 0xFF, 0xFF, 0xF7, 0x65, 0x4A, 0x89, 0xB2, 0x0B,
            7, 0xEF, 0x08, 0x08, 0x08, 0x45, 0x3F, 0x54,
            6, 0xFF, 0x77, 0x01, 0x00, 0x00, 0x00,
            1, CMD_SLPOUT,
            0,
        };
        static constexpr uint8_t on[] = { 1, CMD_DISPON, 0 };
        if (list == 0) return setup;
        if (list == 1) return on;
        return nullptr;
    }

    // Milliseconds after each list: the controller needs 120 to wake up.
    size_t getInitDelay(size_t list) const override { return list == 0 ? 120 : 20; }

public:
    // The display wants the two bytes of a pixel the other way round than sprites and pictures have them. LovyanGFX turns each
    // pixel on its own, and calculates its place first. This does two at a time, which takes half as long.
    void writeImage(uint_fast16_t x, uint_fast16_t y, uint_fast16_t w, uint_fast16_t h, lgfx::pixelcopy_t* image, bool useDma) override {
        const bool plain = _internal_rotation == 0 && image->src_depth == lgfx::rgb565_2Byte && image->transp == lgfx::pixelcopy_t::NON_TRANSP
                           && image->src_x32_add == 1u << lgfx::pixelcopy_t::FP_SCALE && image->src_y32_add == 0;
        if (!plain) return lgfx::Panel_DSI::writeImage(x, y, w, h, image, useDma);

        _range_mod.left = std::min<int32_t>(x, _range_mod.left); // what has to leave the cache
        _range_mod.right = std::max<int32_t>(x + w - 1, _range_mod.right);
        _range_mod.top = std::min<int32_t>(y, _range_mod.top);
        _range_mod.bottom = std::max<int32_t>(y + h - 1, _range_mod.bottom);
        const uint16_t* from = (const uint16_t*)image->src_data + image->src_y * image->src_bitwidth + image->src_x;
        for (; h > 0; h--, y++, from += image->src_bitwidth) copyTurned((uint16_t*)_lines_buffer[y] + x, from, w);
    }

private:
    static uint32_t turned(uint32_t twoPixels) { return ((twoPixels & 0x00FF00FF) << 8) | ((twoPixels >> 8) & 0x00FF00FF); }

    static void copyTurned(uint16_t* to, const uint16_t* from, uint32_t count) {
        if (count > 0 && ((uintptr_t)to & 2)) {
            *to++ = __builtin_bswap16(*from++);
            count--;
        }
        if (((uintptr_t)from & 2) == 0) {
            for (; count >= 8; count -= 8, to += 8, from += 8) {
                const uint32_t* two = (const uint32_t*)from;
                const uint32_t a = two[0], b = two[1], c = two[2], d = two[3];
                uint32_t* out = (uint32_t*)to;
                out[0] = turned(a);
                out[1] = turned(b);
                out[2] = turned(c);
                out[3] = turned(d);
            }
        }
        for (; count > 0; count--) *to++ = __builtin_bswap16(*from++);
    }
};

// The 480x800 MIPI-DSI panel. The picture is kept in PSRAM and sent out all the time.
class BoardPanel : public lgfx::LGFX_Device {
public:
    BoardPanel(void) {
        {
            auto cfg = _bus.config();
            cfg.lane_num = 2;
            cfg.lane_mbps = LCD_LANE_MBPS;
            cfg.ldo_chan_id = LCD_PHY_LDO;
            cfg.ldo_voltage_mv = 2500;
            _bus.config(cfg);
        }
        {
            auto cfg = _panel.config();
            cfg.memory_width = DISP_HOR_RES;
            cfg.memory_height = DISP_VER_RES;
            cfg.panel_width = DISP_HOR_RES;
            cfg.panel_height = DISP_VER_RES;
            cfg.pin_rst = LCD_RST_PIN;
            cfg.rgb_order = true;
            _panel.config(cfg);
        }
        {
            auto cfg = _panel.config_detail();
            cfg.dpi_freq_mhz = LCD_PCLK_MHZ;
            cfg.hsync_pulse_width = 12;
            cfg.hsync_back_porch = 42;
            cfg.hsync_front_porch = 42;
            cfg.vsync_pulse_width = 2;
            cfg.vsync_back_porch = 8;
            cfg.vsync_front_porch = 166;
            _panel.config_detail(cfg);
        }
        _panel.setBus(&_bus);
        setPanel(&_panel);
    }

private:
    lgfx::Bus_DSI _bus; // before the panel, which still needs it when it is taken down
    PanelST7701S _panel;
};

#endif // JC4880P443C_PANEL_H
