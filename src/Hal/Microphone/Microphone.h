#ifndef MICROPHONE_H
#define MICROPHONE_H

#include <Arduino.h>

// The microphone of boards whose sound hardware has one. It arrives over the I2S port that AudioEngine
// plays on, at the sample rate of that port. While nothing plays that is 16 kHz, the rate of the recordings.
// Otherwise the samples are converted, so recording and playing at the same time is possible.
//
// The microphone is only read while somebody wants to know something from it.
class Microphone {
public:
    static bool isAvailable();

    // How loud it is now: 0 to 100, where 100 is the loudest it can tell apart and each step is 0.8 dB.
    static int getLevel();

    // Records to a WAV file (16 kHz, mono, 16 bits) and returns at once. False if the file cannot be
    // written, or if a recording is already running.
    static bool record(const char* path, uint32_t seconds);
    static bool isRecording(); // until the file is complete
    static void stop();        // ends the recording early and waits for the file
};

#endif // MICROPHONE_H
