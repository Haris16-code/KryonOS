#if defined(TARGET_JC8048W550C)

#include "BufferedRgbBus.h"
#include <esp_heap_caps.h>
#include <esp_intr_alloc.h>
#include <esp_private/gdma.h>
#include <esp_system.h>
#include <soc/gdma_channel.h>
#include <soc/gdma_struct.h>
#include <hal/gdma_ll.h>
#include <soc/lcd_cam_struct.h>
#include <soc/periph_defs.h>

// Everything the interrupt touches is in internal RAM and reached through registers only, because it
// also runs while the flash, and with it the cache, is switched off.
static DRAM_ATTR struct {
    int lcdChannel;
    int copyChannel;
    int chunks;                  // buffers' worth of lines in one picture
    int sent;                    // the chunk the panel has just finished
    int wanted;                  // the chunk to copy next, -1 when there is none
    int descriptorsPerChunk;
    dma_descriptor_t *source;    // the picture in PSRAM, chunk by chunk
    dma_descriptor_t *target[2]; // the two buffers, as the copy fills them
    dma_descriptor_t *firstBufferEnd; // the last piece the panel reads of the first buffer
    volatile uint32_t late;
} s_bus;

uint32_t BufferedRgbBus::lateTransfers(void) { return s_bus.late; }

static inline __attribute__((always_inline)) void startCopy(int chunk) {
    auto &channel = GDMA.channel[s_bus.copyChannel];
    dma_descriptor_t *target = s_bus.target[chunk & 1];
    for (int i = 0; i < s_bus.descriptorsPerChunk; i++) target[i].dw0 = s_bus.source[i].dw0; // the channel writes into them
    channel.out.conf0.out_rst = 1;
    channel.in.conf0.in_rst = 1;
    channel.in.conf0.in_rst = 0;
    channel.out.conf0.out_rst = 0;
    channel.in.int_clr.val = 0xFFFFFFFF;
    channel.in.link.addr = (uint32_t)target;
    channel.out.link.addr = (uint32_t)&s_bus.source[chunk * s_bus.descriptorsPerChunk];
    channel.in.link.start = 1;
    channel.out.link.start = 1;
}

// Runs when the panel has taken the last pixel of one buffer and goes on with the other, and also at the
// end of a copy when the next one is already waiting for it.
void IRAM_ATTR BufferedRgbBus::onTransferDone(void *) {
    auto &lcd = GDMA.channel[s_bus.lcdChannel].out;
    auto &copy = GDMA.channel[s_bus.copyChannel].in;
    bool stuck = false;

    if (lcd.int_st.out_eof) {
        lcd.int_clr.val = 0xFFFFFFFF;

        // Even chunks are always in the first buffer. If that does not fit, the interrupt was held up for
        // so long that two buffers ended in the meantime.
        const bool firstBuffer = (lcd.eof_des_addr == (uint32_t)s_bus.firstBufferEnd);
        s_bus.sent++;
        if (((s_bus.sent & 1) == 0) != firstBuffer) {
            s_bus.sent++;
            s_bus.late++;
        }

        // The first buffer to end after the frame signal held chunk 0. This puts the count right again once
        // a frame. Only the last chunk of the frame before, when its interrupt was held up, must not take it.
        if (LCD_CAM.lc_dma_int_raw.lcd_vsync_int_raw && (firstBuffer || s_bus.sent != s_bus.chunks - 1)) {
            LCD_CAM.lc_dma_int_clr.lcd_vsync_int_clr = 1;
            s_bus.sent = firstBuffer ? 0 : 1;
        }

        if (s_bus.wanted >= 0) { // the panel came round before that copy could start
            s_bus.late++;
            stuck = true;
        }
        s_bus.wanted = s_bus.sent + 2; // the other buffer already holds the chunk in between
        while (s_bus.wanted >= s_bus.chunks) s_bus.wanted -= s_bus.chunks;
    }

    // A running copy is left to finish: cutting it off damages its descriptors, and it is faster than the
    // panel anyway. Only one that has not ended after a whole buffer's time is given up.
    if (s_bus.wanted >= 0 && (copy.int_raw.in_suc_eof || stuck)) {
        startCopy(s_bus.wanted);
        s_bus.wanted = -1;
    }
    copy.int_ena.in_suc_eof = (s_bus.wanted >= 0);
}

// Before a restart: no new copy starts, and the last one gets the time to end. The restart also resets the controller of the
// PSRAM. In the middle of a copy, the chip would then stand still until a watchdog resets it a second later.
static void stopCopying(void) {
    GDMA.channel[s_bus.lcdChannel].out.int_ena.val = 0;
    GDMA.channel[s_bus.copyChannel].in.int_ena.val = 0;
    delay(2);
}

// Links descriptors over a block of memory. The last one of the block gets the end mark.
static void describe(dma_descriptor_t *first, uint8_t *data, size_t bytes, size_t step, dma_descriptor_t *after) {
    for (dma_descriptor_t *d = first; bytes > 0; d++) {
        size_t n = bytes < step ? bytes : step;
        bytes -= n;
        d->dw0 = {};
        d->dw0.size = n;
        d->dw0.length = n;
        d->dw0.owner = DMA_DESCRIPTOR_BUFFER_OWNER_DMA;
        d->dw0.suc_eof = (bytes == 0);
        d->buffer = data;
        d->next = bytes ? d + 1 : after;
        data += n;
    }
}

// A pair of DMA channels that copies from memory to memory.
static bool newCopyChannel(int *id) {
    gdma_channel_handle_t out = nullptr, in = nullptr;
    gdma_channel_alloc_config_t outConfig = {};
    outConfig.direction = GDMA_CHANNEL_DIRECTION_TX;
    outConfig.flags.reserve_sibling = 1;
    if (gdma_new_channel(&outConfig, &out) != ESP_OK) return false;
    gdma_channel_alloc_config_t inConfig = {};
    inConfig.direction = GDMA_CHANNEL_DIRECTION_RX;
    inConfig.sibling_chan = out;
    if (gdma_new_channel(&inConfig, &in) != ESP_OK) return false;

    gdma_trigger_t memoryToMemory = {};
    memoryToMemory.periph = GDMA_TRIG_PERIPH_M2M;
    // The channel refuses to copy under the "no peripheral" number that SOC_GDMA_TRIG_PERIPH_M2M0 stands
    // for on the ESP32-S3. It wants the number of any peripheral that uses no DMA itself, like the UHCI.
    memoryToMemory.instance_id = SOC_GDMA_TRIG_PERIPH_UHCI0;
    gdma_transfer_ability_t ability = {};
    ability.sram_trans_align = 16;
    ability.psram_trans_align = 64;
    return gdma_connect(out, memoryToMemory) == ESP_OK && gdma_connect(in, memoryToMemory) == ESP_OK &&
           gdma_set_transfer_ability(out, &ability) == ESP_OK && gdma_set_transfer_ability(in, &ability) == ESP_OK &&
           gdma_get_channel_id(in, id) == ESP_OK;
}

bool BufferedRgbBus::init(void) {
    // LovyanGFX sets up the pins, the timing and the picture in PSRAM, and starts the panel its own way.
    if (!lgfx::Bus_RGB::init()) return false;

    const int lines = config().panel->config().panel_height;
    const size_t chunkBytes = config().panel->config().panel_width * sizeof(uint16_t) * LINES_PER_BUFFER;
    const int perChunk = (chunkBytes + MAX_DESCRIPTOR_BYTES - 1) / MAX_DESCRIPTOR_BYTES;
    s_bus.chunks = lines / LINES_PER_BUFFER; // an even number: chunk 0 always lands in the first buffer
    s_bus.descriptorsPerChunk = perChunk;
    uint8_t *picture = getDMABuffer(0);

    s_bus.lcdChannel = -1;
    for (int i = 0; i < SOC_GDMA_PAIRS_PER_GROUP; i++) {
        if (GDMA.channel[i].out.peri_sel.sel == SOC_GDMA_TRIG_PERIPH_LCD0) s_bus.lcdChannel = i;
    }
    uint8_t *buffers = (uint8_t *)heap_caps_aligned_alloc(16, 2 * chunkBytes, MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL);
    dma_descriptor_t *all = (dma_descriptor_t *)heap_caps_malloc(
        (s_bus.chunks + 4) * perChunk * sizeof(dma_descriptor_t), MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL);
    bool ready = s_bus.lcdChannel >= 0 && picture && buffers && all && newCopyChannel(&s_bus.copyChannel);

    if (ready) {
        // Both sources share one interrupt line, so that they never interrupt each other. Nothing is raised yet.
        auto &lcdOut = GDMA.channel[s_bus.lcdChannel].out;
        auto &copyIn = GDMA.channel[s_bus.copyChannel].in;
        lcdOut.int_ena.val = 0;
        copyIn.int_ena.val = 0;
        const int flags = ESP_INTR_FLAG_IRAM | ESP_INTR_FLAG_LEVEL3 | ESP_INTR_FLAG_SHARED;
        intr_handle_t sent = nullptr, copied = nullptr;
        ready = esp_intr_alloc_intrstatus(ETS_DMA_OUT_CH0_INTR_SOURCE + s_bus.lcdChannel, flags,
                                          (uint32_t)&lcdOut.int_st.val, GDMA_LL_EVENT_TX_EOF, onTransferDone, nullptr, &sent) == ESP_OK &&
                esp_intr_alloc_intrstatus(ETS_DMA_IN_CH0_INTR_SOURCE + s_bus.copyChannel, flags,
                                          (uint32_t)&copyIn.int_st.val, GDMA_LL_EVENT_RX_SUC_EOF, onTransferDone, nullptr, &copied) == ESP_OK;
        if (!ready && sent) esp_intr_free(sent);
    }
    if (!ready) {
        Serial.println("[Panel] No internal memory, DMA channel or interrupt left, the picture may shake");
        heap_caps_free(buffers);
        heap_caps_free(all);
        return true; // LovyanGFX's own way still shows a picture
    }

    // Stop LovyanGFX's interrupt and transfer before the buffers take over.
    LCD_CAM.lc_dma_int_ena.val = 0;
    LCD_CAM.lcd_user.lcd_start = 0;
    LCD_CAM.lcd_user.lcd_update = 1;
    auto &lcd = GDMA.channel[s_bus.lcdChannel].out;
    lcd.int_ena.val = 0;
    lcd.link.stop = 1;

    s_bus.source = all;
    for (int i = 0; i < s_bus.chunks; i++) {
        describe(&all[i * perChunk], picture + i * chunkBytes, chunkBytes, MAX_DESCRIPTOR_BYTES, nullptr);
    }
    dma_descriptor_t *send = all + s_bus.chunks * perChunk;
    for (int i = 0; i < 2; i++) {
        s_bus.target[i] = send + (2 + i) * perChunk;
        describe(s_bus.target[i], buffers + i * chunkBytes, chunkBytes, MAX_DESCRIPTOR_BYTES, nullptr);
        describe(send + i * perChunk, buffers + i * chunkBytes, chunkBytes, MAX_DESCRIPTOR_BYTES, send + (1 - i) * perChunk);
    }

    for (int i = 0; i < 2; i++) { // the first two chunks have to be there before the panel starts
        startCopy(i);
        delay(1);
    }
    s_bus.sent = -1;
    s_bus.wanted = -1;
    s_bus.firstBufferEnd = send + perChunk - 1;

    // The panel's transfer comes first, the refill second, everything else after them.
    lcd.pri.tx_pri = 9;
    GDMA.channel[s_bus.copyChannel].out.pri.tx_pri = 8;
    GDMA.channel[s_bus.copyChannel].in.pri.rx_pri = 8;

    LCD_CAM.lcd_user.lcd_reset = 1;
    LCD_CAM.lcd_misc.lcd_afifo_reset = 1;
    lcd.conf0.out_rst = 1;
    lcd.conf0.out_rst = 0;
    lcd.int_clr.val = 0xFFFFFFFF;
    lcd.int_ena.out_eof = 1;
    lcd.link.addr = (uint32_t)send;
    lcd.link.start = 1;
    delayMicroseconds(10); // let the first pixels reach the panel's queue
    LCD_CAM.lc_dma_int_clr.val = 0xFFFFFFFF;
    LCD_CAM.lcd_user.lcd_update = 1;
    LCD_CAM.lcd_user.lcd_start = 1;
    esp_register_shutdown_handler(stopCopying);
    return true;
}

#endif // TARGET_JC8048W550C
