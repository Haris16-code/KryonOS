#include "Microphone.h"

#if defined(BOARD_SOUND_IN_BOARD_LAYER)

#include "AudioEngine.h"
#include "../Boards/Board.h"
#include "../../FileSystem/FileSystem.h"
#include <driver/i2s.h>
#include <esp_task_wdt.h>
#include <freertos/stream_buffer.h>

static const uint32_t RECORDING_RATE = 16000;
static const uint32_t LOWEST_RATE = 8000;         // of the port, which has the rate of the last sound
static const size_t FRAMES = 256;                 // read at a time
static const size_t WAITING_BYTES = 64 * 1024;    // two seconds, for when writing the file takes long
static const UBaseType_t PRIORITY = 1;            // below AudioEngine's task, see listen()
static const uint32_t KEEP_LISTENING_MS = 2000;   // after the last getLevel()

static volatile bool s_listening = false;         // the task that reads the microphone runs
static volatile float s_loudness = 0;             // the average square of the last samples
static volatile uint32_t s_levelAskedAt = 0;

static volatile bool s_recording = false;         // samples are wanted
static volatile bool s_writing = false;           // the file is not complete yet
static volatile uint32_t s_samplesLost = 0;
static StreamBufferHandle_t s_waiting = nullptr;  // from the task that reads to the one that writes
static StaticStreamBuffer_t s_waitingState;
static uint8_t* s_waitingBytes = nullptr;
static File s_file;
static String s_path;
static uint32_t s_samplesWanted = 0;
static bool s_noRoom = false;                     // for all the samples the app asked for

// ============================================================
// READING THE MICROPHONE
// ============================================================

// Converts to RECORDING_RATE: each new sample is the average of the old ones in its span of time.
class Converter {
public:
    size_t convert(const int16_t* frames, size_t count, uint32_t rate, int16_t* out) {
        if (rate < LOWEST_RATE) rate = LOWEST_RATE; // or there would be no room for all the new samples
        if (rate != _rate) {
            _rate = rate;
            _sum = _filled = 0;
        }
        size_t written = 0;
        for (size_t i = 0; i < count; i++) {
            float sample = frames[i * 2 + 1]; // the right slot
            float left = RECORDING_RATE; // of this old sample, where a new one takes `rate`
            while (_filled + left >= rate) {
                float part = rate - _filled;
                _sum += sample * part;
                out[written++] = (int16_t)(_sum / rate);
                left -= part;
                _sum = _filled = 0;
            }
            _sum += sample * left;
            _filled += left;
        }
        return written;
    }

private:
    uint32_t _rate = 0;
    float _sum = 0, _filled = 0;
};

static void listenTask(void*) {
    int16_t frames[FRAMES * 2];
    int16_t samples[FRAMES * RECORDING_RATE / LOWEST_RATE + 1];
    Converter converter;
    size_t bytes = 0;

    // What is waiting there is old
    while (i2s_read(I2S_NUM_0, frames, sizeof(frames), &bytes, 0) == ESP_OK && bytes > 0) {}

    while (s_recording || millis() - s_levelAskedAt < KEEP_LISTENING_MS) {
        // A sound leaves its rate behind
        if (AudioEngine::getSampleRate() != RECORDING_RATE && !AudioEngine::isPlaying()) {
            AudioEngine::setIdleSampleRate(RECORDING_RATE);
        }
        if (i2s_read(I2S_NUM_0, frames, sizeof(frames), &bytes, pdMS_TO_TICKS(100)) != ESP_OK || bytes == 0) continue;
        const size_t count = bytes / (2 * sizeof(int16_t));

        float sum = 0;
        for (size_t i = 0; i < count; i++) sum += (float)frames[i * 2 + 1] * frames[i * 2 + 1];
        s_loudness = s_loudness * 0.8f + sum / count * 0.2f;

        if (s_recording) {
            size_t converted = converter.convert(frames, count, AudioEngine::getSampleRate(), samples) * sizeof(int16_t);
            size_t sent = xStreamBufferSend(s_waiting, samples, converted, 0);
            s_samplesLost += (converted - sent) / sizeof(int16_t);
        }
    }
    s_listening = false;
    vTaskDelete(nullptr);
}

static bool listen() {
    if (s_listening) return true;
    AudioEngine::setIdleSampleRate(RECORDING_RATE);
    s_listening = true;
    // While it waits for samples, this task holds the lock that the driver needs to change the sample rate, and
    // takes it again at once. With a higher priority it would keep AudioEngine from starting a sound.
    if (xTaskCreatePinnedToCore(listenTask, "Microphone", 5120, nullptr, PRIORITY, nullptr, 0) != pdPASS) s_listening = false;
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
        uint32_t rate = RECORDING_RATE, bytesPerSecond = RECORDING_RATE * 2;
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
    if (failed) Serial.println("[Microphone] The recording is cut short: the file cannot be written");
    else if (s_noRoom && written == s_samplesWanted) Serial.println("[Microphone] The recording is cut short: the drive is full");
    s_writing = false;
    vTaskDelete(nullptr);
}

// ============================================================
// FOR THE REST OF THE SYSTEM
// ============================================================

bool Microphone::isAvailable() { return getSoundPins().in >= 0 && AudioEngine::init(); }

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

bool Microphone::record(const char* path, uint32_t seconds) {
    if (s_writing || seconds == 0 || seconds > 24 * 3600 || !isAvailable()) return false;

    if (!s_waiting) {
#if defined(BOARD_HAS_PSRAM)
        s_waitingBytes = (uint8_t*)ps_malloc(WAITING_BYTES + 1); // one byte always stays free
#endif
        if (!s_waitingBytes) return false;
        s_waiting = xStreamBufferCreateStatic(WAITING_BYTES + 1, 4096, s_waitingBytes, &s_waitingState);
    }
    xStreamBufferReset(s_waiting);

    // Asked before opening the file, which erases an older recording
    if (!isOnCard(path) && samplesThatFit(FileSystem::getFileSize(path)) == 0) return false;
    s_path = path;
    s_file = FileSystem::openFile(path, "w");
    if (!s_file) return false;
    s_samplesWanted = seconds * RECORDING_RATE;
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
        return false;
    }

    s_writing = s_recording = true;
    if (listen() && xTaskCreatePinnedToCore(writeTask, "Recording", 6144, nullptr, PRIORITY, nullptr, 0) == pdPASS) return true;
    s_writing = s_recording = false;
    s_file.close();
    FileSystem::deleteFile(path);
    return false;
}

bool Microphone::isRecording() { return s_writing; }

void Microphone::stop() {
    s_recording = false;
    while (s_writing) {
        esp_task_wdt_reset();
        delay(10);
    }
}

#else

bool Microphone::isAvailable() { return false; }
int Microphone::getLevel() { return 0; }
bool Microphone::record(const char*, uint32_t) { return false; }
bool Microphone::isRecording() { return false; }
void Microphone::stop() {}

#endif // BOARD_SOUND_IN_BOARD_LAYER
