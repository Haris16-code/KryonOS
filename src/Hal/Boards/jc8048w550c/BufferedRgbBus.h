#ifndef JC8048W550C_BUFFERED_RGB_BUS_H
#define JC8048W550C_BUFFERED_RGB_BUS_H

#include <LovyanGFX.hpp>
#include <lgfx/v1/platforms/esp32s3/Bus_RGB.hpp>
#include <hal/dma_types.h>

// An RGB panel takes its pixels at a fixed pace and cannot wait. LovyanGFX sends them straight from
// PSRAM, which the panel shares with the program, the flash and every other drawing: when a few pixels
// come too late, the rest of that picture moves sideways, and the image shakes.
//
// This bus sends the picture from two small buffers in internal RAM instead. While the panel is fed from
// one, a second DMA channel fills the other from the picture in PSRAM. The processor copies nothing; it
// only starts each transfer, from an interrupt that also runs while the flash is being written.
class BufferedRgbBus : public lgfx::Bus_RGB {
public:
    bool init(void) override;

    // How often a buffer could not be refilled in time. The panel then shows eight old lines for one frame.
    static uint32_t lateTransfers(void);

private:
    static constexpr int LINES_PER_BUFFER = 8;
    static constexpr int MAX_DESCRIPTOR_BYTES = 3200; // a multiple of the 64-byte PSRAM bursts

    static void onTransferDone(void *);
};

#endif // JC8048W550C_BUFFERED_RGB_BUS_H
