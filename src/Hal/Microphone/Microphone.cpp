#include "Microphone.h"

#if defined(BOARD_SOUND_IN_BOARD_LAYER) || defined(TARGET_T_DECK)

#include "../Audio/AudioEngine.h"
#include "../Boards/Board.h"
#include "../../FileSystem/FileSystem.h"
#include <driver/i2s.h>
#include <esp_task_wdt.h>
#include <freertos/stream_buffer.h>
#if defined(TARGET_T_DECK)
#include <Wire.h>
#endif

static const uint32_t DEFAULT_RATE = 16000;
static const uint32_t MIN_RATE = 8000;
static const uint32_t MAX_RATE = 44100;
static const uint32_t LOWEST_RATE = 8000;         // of the port, which has the rate of the last sound
static const size_t FRAMES = 256;                 // read at a time
static const size_t WAITING_BYTES = 64 * 1024;    // buffer between reader task and consumer
static const UBaseType_t PRIORITY = 1;            // below AudioEngine's task, see listen()
static const uint32_t KEEP_LISTENING_MS = 2000;   // after the last getLevel()

static volatile bool s_listening = false;         // the task that reads the microphone runs
static volatile float s_loudness = 0;             // the average square of the last samples
static volatile uint32_t s_levelAskedAt = 0;

static volatile bool s_recording = false;         // samples are wanted for WAV file
static volatile bool s_writing = false;           // the file is not complete yet
static volatile bool s_streaming = false;         // samples are wanted for live PCM stream
static volatile uint32_t s_targetRate = DEFAULT_RATE;
static volatile uint32_t s_recStartMs = 0;
static volatile uint32_t s_recElapsedMs = 0;
static const char* s_lastError = "none";
static volatile uint32_t s_samplesLost = 0;
static StreamBufferHandle_t s_waiting = nullptr;  // from the task that reads to the consumer
static StaticStreamBuffer_t s_waitingState;
static uint8_t* s_waitingBytes = nullptr;
static File s_file;
static String s_path;
static uint32_t s_samplesWanted = 0;
static bool s_noRoom = false;                     // for all the samples the app asked for

static uint32_t clampSampleRate(uint32_t sr) {
    if (sr == 0) return DEFAULT_RATE;
    if (sr < MIN_RATE) return MIN_RATE;
    if (sr > MAX_RATE) return MAX_RATE;
    return sr;
}

static bool ensureWaitingBuffer() {
    if (!s_waiting) {
#if defined(BOARD_HAS_PSRAM)
        if (psramFound()) s_waitingBytes = (uint8_t*)ps_malloc(WAITING_BYTES + 1);
#endif
        if (!s_waitingBytes) s_waitingBytes = (uint8_t*)malloc(WAITING_BYTES + 1);
        if (!s_waitingBytes) return false;
        s_waiting = xStreamBufferCreateStatic(WAITING_BYTES + 1, 2048, s_waitingBytes, &s_waitingState);
    }
    xStreamBufferReset(s_waiting);
    return true;
}

// ============================================================
// READING THE MICROPHONE
// ============================================================

// Converts from `inRate` to `outRate` with DC-blocking high-pass filter and clean resampling.
class Converter {
public:
    size_t convert(const int16_t* frames, size_t count, uint32_t inRate, uint32_t outRate, int16_t* out) {
        if (inRate < LOWEST_RATE) inRate = LOWEST_RATE;
        if (inRate != _inRate || outRate != _outRate) {
            _inRate = inRate;
            _outRate = outRate;
            _sum = _filled = 0;
            _prevIn = _prevOut = 0;
            _phase = 0;
        }
        auto clamp16 = [](float v) -> int16_t {
            if (v > 32767.0f) return 32767;
            if (v < -32767.0f) return -32767;
            return (int16_t)v;
        };
        size_t written = 0;
        for (size_t i = 0; i < count; i++) {
#if defined(TARGET_T_DECK)
            float raw = ((float)frames[i * 2] + (float)frames[i * 2 + 1]) * 0.5f;
#else
            float raw = (float)frames[i * 2 + 1]; // the right slot
#endif
            // 1st-order DC-blocking high-pass filter (removes DC bias, hum, and start/stop clicks)
            float sample = raw - _prevIn + 0.995f * _prevOut;
            _prevIn = raw;
            _prevOut = sample;

            if (outRate == inRate) {
                out[written++] = clamp16(sample);
            } else if (outRate > inRate) {
                // Linear interpolation when upsampling to avoid staircase aliasing noise
                const float step = (float)inRate / (float)outRate;
                while (_phase < 1.0f) {
                    float interp = _prevFiltered + (sample - _prevFiltered) * _phase;
                    out[written++] = clamp16(interp);
                    _phase += step;
                }
                _phase -= 1.0f;
            } else {
                // Box-averaging when downsampling
                float left = (float)outRate;
                while (_filled + left >= inRate) {
                    float part = inRate - _filled;
                    _sum += sample * part;
                    out[written++] = clamp16(_sum / inRate);
                    left -= part;
                    _sum = _filled = 0;
                }
                _sum += sample * left;
                _filled += left;
            }
            _prevFiltered = sample;
        }
        return written;
    }

private:
    uint32_t _inRate = 0;
    uint32_t _outRate = 0;
    float _sum = 0, _filled = 0;
    float _prevIn = 0, _prevOut = 0;
    float _prevFiltered = 0, _phase = 0;
};

#if defined(TARGET_T_DECK)
// LilyGO T-Deck / T-Deck Plus onboard ES7210 microphone codec on I2S_NUM_1
// (completely separate from AudioEngine speaker output on I2S_NUM_0)
#define TDECK_MIC_I2S_PORT  I2S_NUM_1
#define TDECK_ES7210_ADDR   0x40
#define TDECK_MIC_MCLK_PIN  48
#define TDECK_MIC_SCK_PIN   47
#define TDECK_MIC_WS_PIN    21
#define TDECK_MIC_DIN_PIN   14

static bool initTDeckES7210() {
    auto writeReg = [](uint8_t reg, uint8_t val) {
        Wire.beginTransmission(TDECK_ES7210_ADDR);
        Wire.write(reg);
        Wire.write(val);
        return Wire.endTransmission() == 0;
    };
    Wire.beginTransmission(TDECK_ES7210_ADDR);
    uint8_t err = Wire.endTransmission();
    if (err != 0) {
        Serial.printf("[Microphone] ES7210 not found at 0x%02X (err=%u)\n", TDECK_ES7210_ADDR, err);
        return false;
    }
    // Exact LilyGO T-Deck ES7210 sequence (MIC3/MIC4 are the onboard microphones)
    writeReg(0x00, 0xFF); delay(10);
    writeReg(0x00, 0x41);
    writeReg(0x01, 0x1F);
    writeReg(0x09, 0x30);
    writeReg(0x0A, 0x30);
    writeReg(0x40, 0xC3); // Analog control (LilyGO es7210_adc_init)
    writeReg(0x41, 0x70); // MICBIAS12 = 2.87V
    writeReg(0x42, 0x70); // MICBIAS34 = 2.87V
    writeReg(0x07, 0x20); // OSR = 32
    writeReg(0x02, 0xC1); // MCLK = 4.096MHz (16kHz * 256), adc_div=1, doubler=1, dll=1
    writeReg(0x04, 0x01); // LRCK_DIV_H
    writeReg(0x05, 0x00); // LRCK_DIV_L
    writeReg(0x11, 0x60); // 16-bit standard I2S
    writeReg(0x12, 0x00); // ADC1/2 -> SDOUT1, ADC3/4 -> SDOUT2 (or TDM off)
    writeReg(0x06, 0x00); // Power up
    writeReg(0x47, 0x00); // MIC1 power on
    writeReg(0x48, 0x00); // MIC2 power on
    writeReg(0x49, 0x00); // MIC3 power on
    writeReg(0x4A, 0x00); // MIC4 power on
    writeReg(0x01, 0x00); // Enable all ADC12 + ADC34 clocks
    writeReg(0x4B, 0x00); // Unmute MIC12
    writeReg(0x4C, 0x00); // Unmute MIC34
    writeReg(0x43, 0x10); // MIC1 PGA enable, 0 dB
    writeReg(0x44, 0x10); // MIC2 PGA enable, 0 dB
    writeReg(0x45, 0x1E); // MIC3 PGA enable + 37.5 dB gain
    writeReg(0x46, 0x1E); // MIC4 PGA enable + 37.5 dB gain
    Serial.println("[Microphone] ES7210 initialized (16kHz 16-bit I2S, MIC3/4 +37.5dB)");
    return true;
}

static bool startTDeckMicI2S() {
    i2s_config_t cfg = {
        .mode = (i2s_mode_t)(I2S_MODE_MASTER | I2S_MODE_RX),
        .sample_rate = DEFAULT_RATE,
        .bits_per_sample = I2S_BITS_PER_SAMPLE_16BIT,
        .channel_format = I2S_CHANNEL_FMT_RIGHT_LEFT,
        .communication_format = I2S_COMM_FORMAT_STAND_I2S,
        .intr_alloc_flags = ESP_INTR_FLAG_LEVEL1,
        .dma_buf_count = 8,
        .dma_buf_len = 64,
        .use_apll = false,
        .tx_desc_auto_clear = true,
        .fixed_mclk = 0,
        .mclk_multiple = I2S_MCLK_MULTIPLE_256,
        .bits_per_chan = I2S_BITS_PER_CHAN_16BIT
    };
    i2s_pin_config_t pins = {
        .mck_io_num = TDECK_MIC_MCLK_PIN,
        .bck_io_num = TDECK_MIC_SCK_PIN,
        .ws_io_num = TDECK_MIC_WS_PIN,
        .data_out_num = I2S_PIN_NO_CHANGE,
        .data_in_num = TDECK_MIC_DIN_PIN
    };
    esp_err_t err = i2s_driver_install(TDECK_MIC_I2S_PORT, &cfg, 0, nullptr);
    if (err != ESP_OK) {
        Serial.printf("[Microphone] i2s_driver_install failed: %d\n", (int)err);
        return false;
    }
    err = i2s_set_pin(TDECK_MIC_I2S_PORT, &pins);
    if (err != ESP_OK) {
        Serial.printf("[Microphone] i2s_set_pin failed: %d\n", (int)err);
        i2s_driver_uninstall(TDECK_MIC_I2S_PORT);
        return false;
    }
    i2s_zero_dma_buffer(TDECK_MIC_I2S_PORT);
    return initTDeckES7210();
}
#endif

static void listenTask(void*) {
    int16_t frames[FRAMES * 2];
    static int16_t samples[FRAMES * MAX_RATE / LOWEST_RATE + 4];
    Converter converter;
    size_t bytes = 0;

#if defined(TARGET_T_DECK)
    const i2s_port_t rxPort = TDECK_MIC_I2S_PORT;
#else
    const i2s_port_t rxPort = I2S_NUM_0;
#endif

    // What is waiting there is old
    while (i2s_read(rxPort, frames, sizeof(frames), &bytes, 0) == ESP_OK && bytes > 0) {}

    bool loggedFirst = false;
    while (s_recording || s_streaming || millis() - s_levelAskedAt < KEEP_LISTENING_MS) {
#if !defined(TARGET_T_DECK)
        // A sound leaves its rate behind
        const uint32_t wantRate = s_targetRate;
        if (AudioEngine::getSampleRate() != wantRate && !AudioEngine::isPlaying()) {
            AudioEngine::setIdleSampleRate(wantRate);
        }
#endif
        if (i2s_read(rxPort, frames, sizeof(frames), &bytes, pdMS_TO_TICKS(100)) != ESP_OK || bytes == 0) continue;
        const size_t count = bytes / (2 * sizeof(int16_t));
        if (!loggedFirst) {
            loggedFirst = true;
            Serial.printf("[Microphone] First I2S read: %u bytes, L0=%d R0=%d L1=%d R1=%d\n",
                          (unsigned)bytes, frames[0], frames[1], frames[2], frames[3]);
        }

        float sum = 0;
        for (size_t i = 0; i < count; i++) {
#if defined(TARGET_T_DECK)
            float s = ((float)frames[i * 2] + (float)frames[i * 2 + 1]) * 0.5f;
#else
            float s = (float)frames[i * 2 + 1];
#endif
            sum += s * s;
        }
        s_loudness = s_loudness * 0.8f + sum / count * 0.2f;

        if (s_recording || s_streaming) {
#if defined(TARGET_T_DECK)
            const uint32_t inRate = DEFAULT_RATE;
#else
            const uint32_t inRate = AudioEngine::getSampleRate();
#endif
            size_t converted = converter.convert(frames, count, inRate, s_targetRate, samples) * sizeof(int16_t);
            size_t sent = xStreamBufferSend(s_waiting, samples, converted, 0);
            s_samplesLost += (converted - sent) / sizeof(int16_t);
        }
        vTaskDelay(pdMS_TO_TICKS(1)); // Yield Core 0 so WiFi/AsyncTCP never stalls
    }
#if defined(TARGET_T_DECK)
    i2s_driver_uninstall(TDECK_MIC_I2S_PORT);
#endif
    s_listening = false;
    vTaskDelete(nullptr);
}

static bool listen() {
    if (s_listening) return true;
#if defined(TARGET_T_DECK)
    if (!startTDeckMicI2S()) return false;
#else
    AudioEngine::setIdleSampleRate(s_targetRate);
#endif
    s_listening = true;
    // While it waits for samples, this task holds the lock that the driver needs to change the sample rate, and
    // takes it again at once. With a higher priority it would keep AudioEngine from starting a sound.
    if (xTaskCreatePinnedToCore(listenTask, "Microphone", 6144, nullptr, PRIORITY, nullptr, 0) != pdPASS) s_listening = false;
    return s_listening;
}

// ============================================================
// WRITING THE FILE
// ============================================================

static const size_t HEADER_BYTES = 44;

// How many samples the internal storage still has room for. The system needs some of it for its own files.
static uint32_t samplesThatFit(size_t olderFile) {
    const size_t kept = 32 * 1024;
    const size_t room = FileSystem::getFreeSpace("/local") + olderFile;
    return room > kept ? (room - kept) / 100 * 99 / sizeof(int16_t) : 0; // 1 %: what the storage adds to each block
}

static bool isOnCard(const char* path) { return strncmp(path, "/sd/", 4) == 0; }

static bool writeHeader(uint32_t samples) {
    struct {
        char riff[4] = {'R', 'I', 'F', 'F'};
        uint32_t riffSize;
        char wave[8] = {'W', 'A', 'V', 'E', 'f', 'm', 't', ' '};
        uint32_t formatSize = 16;
        uint16_t pcm = 1, channels = 1;
        uint32_t rate = s_targetRate, bytesPerSecond = s_targetRate * 2;
        uint16_t bytesPerFrame = 2, bits = 16;
        char data[4] = {'d', 'a', 't', 'a'};
        uint32_t dataSize;
    } header;
    static_assert(sizeof(header) == HEADER_BYTES, "wrong size");
    header.dataSize = samples * sizeof(int16_t);
    header.riffSize = header.dataSize + 36;
    return s_file.write((const uint8_t*)&header, sizeof(header)) == sizeof(header);
}

static void writeTask(void*) {
    static const size_t BLOCK = 4096;
    uint8_t* block = (uint8_t*)malloc(BLOCK);
    uint32_t written = 0;
    int blocks = 0;
    bool failed = !block;

    while (written < s_samplesWanted && !failed) {
        size_t wanted = min((size_t)(s_samplesWanted - written) * sizeof(int16_t), BLOCK);
        size_t got = xStreamBufferReceive(s_waiting, block, wanted, pdMS_TO_TICKS(100));
        if (got == 0) {
            if (!s_recording) break; // stopped, and nothing is left
            listen();                // if that task was just about to end when the recording began
            continue;
        }
        failed = s_file.write(block, got) != got; // the drive is full
        if (failed) break;
        written += got / sizeof(int16_t);
        if (++blocks % 8 == 0) s_file.flush(); // once a second: a failed write loses all that came after the last one
    }
    s_recording = false;
    free(block);

    s_file.flush(); // close() would not tell that the drive has no room for the rest
    const size_t size = s_file.size();
    s_file.close();

    // The header was written for the whole time. To change it, the internal storage copies the whole file, which is
    // slow and needs the room. If there is none, the recording stays as it was closed here. It can still be played.
    if (size < HEADER_BYTES + s_samplesWanted * sizeof(int16_t)) {
        if (written == s_samplesWanted) failed = true;
        const bool room = isOnCard(s_path.c_str()) || FileSystem::getFreeSpace("/local") > size + size / 100 + 8192;
        if (!room) Serial.println("[Microphone] No room to correct the header: it promises more than was recorded");
        if (size >= HEADER_BYTES && room) s_file = FileSystem::openFile(s_path.c_str(), "r+");
        if (s_file) {
            writeHeader((size - HEADER_BYTES) / sizeof(int16_t));
            s_file.flush(); // if the copy fails in close(), the file counts as open and cannot be deleted
            s_file.close();
        }
    }
    if (s_samplesLost > 0) Serial.printf("[Microphone] %u samples lost\n", (unsigned)s_samplesLost);
    if (failed) {
        s_lastError = "io_error";
        Serial.println("[Microphone] The recording is cut short: the file cannot be written");
    } else if (s_noRoom && written == s_samplesWanted) {
        s_lastError = "no_space";
        Serial.println("[Microphone] The recording is cut short: the drive is full");
    }
    s_recElapsedMs = millis() - s_recStartMs;
    s_writing = false;
    vTaskDelete(nullptr);
}

// ============================================================
// FOR THE REST OF THE SYSTEM
// ============================================================

bool Microphone::isAvailable() {
#if defined(TARGET_T_DECK)
    return true;
#else
    return getSoundPins().in >= 0 && AudioEngine::init();
#endif
}

int Microphone::getLevel() {
    if (!isAvailable()) return 0;
    s_levelAskedAt = millis();
    if (!s_listening) {
        s_loudness = 0;
        if (!listen()) return 0;
        delay(60); // the first samples
    }
    float decibels = 10 * log10f(s_loudness / (32768.0f * 32768.0f) + 1e-9f);
    return constrain((int)(100 + decibels * 100 / 80 + 0.5f), 0, 100);
}

bool Microphone::record(const char* path, uint32_t seconds, uint32_t sampleRate) {
    if (!isAvailable()) { s_lastError = "not_available"; return false; }
    if (s_writing || s_streaming) { s_lastError = "busy"; return false; }
    if (!path || seconds == 0 || seconds > 24 * 3600) { s_lastError = "invalid_args"; return false; }

    if (!ensureWaitingBuffer()) { s_lastError = "alloc_failed"; return false; }

    // Asked before opening the file, which erases an older recording
    if (!isOnCard(path) && samplesThatFit(FileSystem::getFileSize(path)) == 0) {
        s_lastError = "no_space";
        return false;
    }
    s_targetRate = clampSampleRate(sampleRate);
    s_path = path;
    s_file = FileSystem::openFile(path, "w");
    if (!s_file) { s_lastError = "io_error"; return false; }
    s_samplesWanted = seconds * s_targetRate;
    s_samplesLost = 0;
    s_noRoom = false;
    if (!isOnCard(path)) {
        // Once the drive is full, the header cannot be corrected any more, see writeTask(). So it must be right from
        // the beginning, for a recording that ends before that.
        s_file.flush(); // gives back the room of an older file with this name
        const uint32_t fit = samplesThatFit(0);
        s_noRoom = fit < s_samplesWanted;
        if (s_noRoom) s_samplesWanted = fit;
    }
    if (s_samplesWanted == 0 || !writeHeader(s_samplesWanted)) {
        s_file.close();
        FileSystem::deleteFile(path);
        s_lastError = (s_samplesWanted == 0) ? "no_space" : "io_error";
        return false;
    }

    s_lastError = "none";
    s_recStartMs = millis();
    s_recElapsedMs = 0;
    s_writing = s_recording = true;
    if (listen() && xTaskCreatePinnedToCore(writeTask, "Recording", 6144, nullptr, PRIORITY, nullptr, 0) == pdPASS) return true;
    s_writing = s_recording = false;
    s_file.close();
    FileSystem::deleteFile(path);
    s_lastError = "alloc_failed";
    return false;
}

bool Microphone::isRecording() { return s_writing; }

void Microphone::stop() {
    s_recording = false;
    s_levelAskedAt = 0;
    while (s_writing || (!s_streaming && s_listening)) {
        esp_task_wdt_reset();
        delay(10);
    }
}

uint32_t Microphone::getElapsedMs() {
    if (s_writing) return millis() - s_recStartMs;
    return s_recElapsedMs;
}

const char* Microphone::getLastError() {
    return s_lastError ? s_lastError : "none";
}

bool Microphone::startStream(uint32_t sampleRate) {
    if (!isAvailable()) { s_lastError = "not_available"; return false; }
    if (s_writing || s_streaming) { s_lastError = "busy"; return false; }
    if (!ensureWaitingBuffer()) { s_lastError = "alloc_failed"; return false; }
    s_targetRate = clampSampleRate(sampleRate);
    s_samplesLost = 0;
    s_lastError = "none";
    s_streaming = true;
    if (!listen()) {
        s_streaming = false;
        s_lastError = "io_error";
        return false;
    }
    return true;
}

void Microphone::stopStream() {
    s_streaming = false;
    s_levelAskedAt = 0;
    while (!s_writing && s_listening) {
        esp_task_wdt_reset();
        delay(10);
    }
}

bool Microphone::isStreaming() { return s_streaming; }

size_t Microphone::readSamples(int16_t* outBuf, size_t maxSamples) {
    if (!s_streaming || !s_waiting || !outBuf || maxSamples == 0) return 0;
    size_t gotBytes = xStreamBufferReceive(s_waiting, outBuf, maxSamples * sizeof(int16_t), 0);
    return gotBytes / sizeof(int16_t);
}

#else

bool Microphone::isAvailable() { return false; }
int Microphone::getLevel() { return 0; }
bool Microphone::record(const char*, uint32_t, uint32_t) { return false; }
bool Microphone::isRecording() { return false; }
void Microphone::stop() {}
uint32_t Microphone::getElapsedMs() { return 0; }
const char* Microphone::getLastError() { return "not_available"; }
bool Microphone::startStream(uint32_t) { return false; }
void Microphone::stopStream() {}
bool Microphone::isStreaming() { return false; }
size_t Microphone::readSamples(int16_t*, size_t) { return 0; }

#endif // BOARD_SOUND_IN_BOARD_LAYER || TARGET_T_DECK
