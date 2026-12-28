#ifndef MICROPHONE_H
#define MICROPHONE_H

#include <Arduino.h>

// The microphone of boards whose sound hardware has one. On BOARD_SOUND_IN_BOARD_LAYER boards it shares
// I2S_NUM_0 with AudioEngine; on TARGET_T_DECK it uses the ES7210 codec on I2S_NUM_1.
// The microphone is only read while an app requests level, recording, or PCM streaming.
class Microphone {
public:
    static bool isAvailable();

    // Live loudness level: 0 to 100 (0.8 dB per step).
    static int getLevel();

    // Records to a mono 16-bit WAV file and returns immediately.
    // sampleRate defaults to 16000 Hz (clamped to 8000..44100 Hz).
    static bool record(const char* path, uint32_t seconds, uint32_t sampleRate = 16000);
    static bool isRecording();
    static void stop();

    // Recording progress & diagnostics.
    static uint32_t getElapsedMs();
    static const char* getLastError();

    // Real-time raw 16-bit mono PCM streaming (zero overhead when idle).
    static bool startStream(uint32_t sampleRate = 16000);
    static void stopStream();
    static bool isStreaming();
    static size_t readSamples(int16_t* outBuf, size_t maxSamples);
};

#endif // MICROPHONE_H
