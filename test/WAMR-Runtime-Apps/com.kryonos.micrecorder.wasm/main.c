#include "../../../sdk/kryon_wasm.h"

// Kryon Mic Studio v2.0 - High-Performance Real-Time Audio Recorder & Analyzer
// Features:
//  - Live PCM streaming (micStartStream / micReadSamples)
//  - 3 Visualizer modes: Oscilloscope, 16-Band Spectrum Analyzer, History VU
//  - Configurable sample rate (8000 / 16000 / 32000 / 44100 Hz)
//  - Configurable max duration (5s / 10s / 30s / 60s / 120s)
//  - 5-slot WAV take manager (take_1.wav .. take_5.wav) with Play & Delete
//  - Live micGetElapsedMs() progress bar, Clipping indicator & micGetLastError()

#define C_BG       0x0821
#define C_HEADER   0x10A2
#define C_PANEL    0x10C3
#define C_CARD     0x18E4
#define C_BORDER   0x3186
#define C_TEXT     0xFFFF
#define C_MUTED    0x94B2
#define C_CYAN     0x07FF
#define C_BLUE     0x1B3F
#define C_GREEN    0x07E0
#define C_DKGREEN  0x0320
#define C_YELLOW   0xFFE0
#define C_AMBER    0xFD20
#define C_RED      0xF800
#define C_DKRED    0x8800
#define C_PURPLE   0xA11F

#define PCM_SAMPLES 128
#define NUM_BANDS   16
#define HIST_LEN    48
#define NUM_SLOTS   5

static const int32_t RATES[4] = { 8000, 16000, 32000, 44100 };
static const char* RATE_LABELS[4] = { "8k", "16k", "32k", "44.1k" };
static const int32_t DURS[5] = { 5, 10, 30, 60, 120 };
static const char* DUR_LABELS[5] = { "5s", "10s", "30s", "60s", "120s" };
static const char* VIZ_LABELS[3] = { "SCOPE", "SPEC", "HIST" };
static const char* SLOT_PATHS[NUM_SLOTS] = {
    "take_1.wav", "take_2.wav", "take_3.wav", "take_4.wav", "take_5.wav"
};

static int16_t g_pcm[PCM_SAMPLES];
static int32_t g_pcmCount = 0;

// Precomputed 16-band DFT twiddle tables (over 64-sample window)
static float g_cosTbl[NUM_BANDS][64];
static float g_sinTbl[NUM_BANDS][64];
static float g_bandVal[NUM_BANDS];
static float g_bandPeak[NUM_BANDS];
static uint8_t g_hist[HIST_LEN];
static int g_histIdx = 0;

// Cached slot metadata (refreshed only on init, record stop, or delete — never per frame)
static uint8_t g_slotExists[NUM_SLOTS];
static uint32_t g_slotSizeKb[NUM_SLOTS];

static void refreshSlots(void) {
    for (int s = 0; s < NUM_SLOTS; s++) {
        g_slotExists[s] = kryon_fsExists(SLOT_PATHS[s]) ? 1 : 0;
        if (g_slotExists[s]) {
            int32_t kb = kryon_fsGetFileSize(SLOT_PATHS[s]) / 1024;
            g_slotSizeKb[s] = (uint32_t)(kb > 0 ? kb : 1);
        } else {
            g_slotSizeKb[s] = 0;
        }
    }
}

// Minimal string/format helpers
static void s_copy(char* d, const char* s, int m) {
    int i = 0;
    while (s && s[i] && i < m - 1) { d[i] = s[i]; i++; }
    d[i] = '\0';
}
static void appendStr(char* dst, int* pos, int maxLen, const char* s) {
    while (s && *s && *pos < maxLen - 1) dst[(*pos)++] = *s++;
    dst[*pos] = '\0';
}
static void appendUInt(char* dst, int* pos, int maxLen, uint32_t v) {
    char tmp[12];
    int n = 0;
    if (v == 0) tmp[n++] = '0';
    while (v > 0 && n < 12) { tmp[n++] = (char)('0' + (v % 10)); v /= 10; }
    while (n > 0 && *pos < maxLen - 1) dst[(*pos)++] = tmp[--n];
    dst[*pos] = '\0';
}
static void appendTimeMs(char* dst, int* pos, int maxLen, uint32_t ms) {
    uint32_t totSec = ms / 1000u;
    uint32_t m = totSec / 60u;
    uint32_t s = totSec % 60u;
    uint32_t d = (ms % 1000u) / 100u;
    if (m < 10) appendStr(dst, pos, maxLen, "0");
    appendUInt(dst, pos, maxLen, m);
    appendStr(dst, pos, maxLen, ":");
    if (s < 10) appendStr(dst, pos, maxLen, "0");
    appendUInt(dst, pos, maxLen, s);
    appendStr(dst, pos, maxLen, ".");
    appendUInt(dst, pos, maxLen, d);
}
static int hit(int32_t tx, int32_t ty, int32_t x, int32_t y, int32_t w, int32_t h) {
    return (tx >= x && tx <= x + w && ty >= y && ty <= y + h);
}

static void initSpectrumTables(void) {
    const float twoPi = 6.2831853f;
    for (int b = 0; b < NUM_BANDS; b++) {
        float k = (float)(b + 1); // Bins 1..16
        for (int n = 0; n < 64; n++) {
            float ang = twoPi * k * (float)n / 64.0f;
            g_cosTbl[b][n] = kryon_mathCos(ang);
            g_sinTbl[b][n] = kryon_mathSin(ang);
        }
        g_bandVal[b] = 0.0f;
        g_bandPeak[b] = 0.0f;
    }
    for (int i = 0; i < HIST_LEN; i++) g_hist[i] = 0;
}

static void setStatusLed(int recording, int playing, int streaming) {
    if (!kryon_deviceHasRGB()) return;
    if (recording)      kryon_deviceSetRGB(255, 0, 0);
    else if (playing)   kryon_deviceSetRGB(0, 200, 40);
    else if (streaming) kryon_deviceSetRGB(0, 24, 48);
    else                kryon_deviceSetRGB(0, 0, 0);
}

static void analyzePcm(int count, int runSpectrum, int* outLevel, int* outClip) {
    if (count <= 0) {
        *outLevel = 0;
        *outClip = 0;
        return;
    }
    int32_t peak = 0;
    uint32_t sumAbs = 0;
    int clip = 0;
    for (int i = 0; i < count; i++) {
        int32_t v = g_pcm[i];
        int32_t av = v < 0 ? -v : v;
        if (av > peak) peak = av;
        if (av >= 31500) clip = 1;
        sumAbs += (uint32_t)av;
    }
    int avg = (int)(sumAbs / (uint32_t)count);
    int lvl = (avg * 100) / 10000;
    if (lvl > 100) lvl = 100;
    *outLevel = lvl;
    *outClip = clip;

    // 16-band DFT on first 64 samples (only when Spectrum mode is active)
    if (runSpectrum && count >= 64) {
        for (int b = 0; b < NUM_BANDS; b++) {
            float re = 0.0f, im = 0.0f;
            for (int n = 0; n < 64; n++) {
                float s = (float)g_pcm[n] * (1.0f / 32768.0f);
                re += s * g_cosTbl[b][n];
                im -= s * g_sinTbl[b][n];
            }
            float mag = kryon_mathSqrt(re * re + im * im) * 3.2f;
            if (mag > 100.0f) mag = 100.0f;
            // Smooth attack/decay
            if (mag > g_bandVal[b]) g_bandVal[b] = g_bandVal[b] * 0.35f + mag * 0.65f;
            else                    g_bandVal[b] = g_bandVal[b] * 0.72f + mag * 0.28f;
            if (g_bandVal[b] > g_bandPeak[b]) g_bandPeak[b] = g_bandVal[b];
            else g_bandPeak[b] *= 0.96f;
        }
    }
}

static void drawBootProgress(int32_t sw, int32_t sh, int hasSprite, int pct, const char* stepTxt, const char* subTxt) {
    kryon_fillScreen(C_BG);

    const int32_t cardW = sw - 36;
    const int32_t cardH = 112;
    const int32_t cardX = 18;
    const int32_t cardY = (sh - cardH) / 2;

    kryon_fillRoundRect(cardX, cardY, cardW, cardH, 8, C_PANEL);
    kryon_drawRoundRect(cardX, cardY, cardW, cardH, 8, C_CYAN);

    kryon_setTextColor(C_CYAN, C_PANEL);
    kryon_drawString("Mic Studio v2.0", cardX + 14, cardY + 12, 2);

    kryon_setTextColor(C_TEXT, C_PANEL);
    kryon_drawString(stepTxt, cardX + 14, cardY + 38, 1);

    if (subTxt && subTxt[0]) {
        kryon_setTextColor(C_MUTED, C_PANEL);
        kryon_drawString(subTxt, cardX + 14, cardY + 52, 1);
    }

    const int32_t barX = cardX + 14;
    const int32_t barY = cardY + 72;
    const int32_t barW = cardW - 28;
    const int32_t barH = 16;
    kryon_fillRoundRect(barX, barY, barW, barH, 5, C_BG);
    kryon_drawRoundRect(barX, barY, barW, barH, 5, C_BORDER);

    int32_t fillW = ((barW - 4) * pct) / 100;
    if (fillW > 0) {
        kryon_fillRoundRect(barX + 2, barY + 2, fillW, barH - 4, 3, (pct >= 100) ? C_GREEN : C_CYAN);
    }

    char pbuf[8];
    int p = 0;
    appendUInt(pbuf, &p, sizeof(pbuf), (uint32_t)pct);
    appendStr(pbuf, &p, sizeof(pbuf), "%");
    kryon_setTextColor(C_TEXT, C_PANEL);
    kryon_drawString(pbuf, barX + barW - 28, cardY + 14, 1);

    if (hasSprite) kryon_pushSprite(0, 0);
}

int main(void) {
    const int32_t sw = kryon_screenWidth();
    const int32_t sh = kryon_screenHeight();
    const int hasSprite = kryon_createSprite(sw, sh);
    if (hasSprite) kryon_bindSprite(1);

    int vizMode = 0;   // 0=SCOPE, 1=SPEC, 2=HIST
    int rateIdx = 1;   // 16000 Hz default
    int durIdx  = 1;   // 10s default
    int slotIdx = 0;   // take_1.wav
    int monitorOn = 1; // Live PCM stream enabled when idle

    int prevTouch = 0;
    int wasRecording = 0;
    int lastLevel = 0;
    int peakLevel = 0;
    uint32_t peakHoldMs = 0;
    uint32_t clipHoldMs = 0;
    uint32_t lastHistMs = 0;
    char errMsg[64] = "";
    uint32_t errHoldMs = 0;

    // Step 1: Hardware check
    drawBootProgress(sw, sh, hasSprite, 20, "Checking audio hardware...", "Mic / Speaker / RGB LED");
    const int hasMic = kryon_micIsAvailable();
    const int hasSpk = kryon_deviceHasSpeaker();
    kryon_delay(60);

    // Step 2: Build 16-band DFT lookup tables
    drawBootProgress(sw, sh, hasSprite, 50, "Building 16-band DFT tables...", "Precomputing sin/cos LUT");
    initSpectrumTables();
    kryon_delay(40);

    // Step 3: Scan WAV take slots
    drawBootProgress(sw, sh, hasSprite, 75, "Scanning WAV take slots...", "take_1.wav .. take_5.wav");
    refreshSlots();
    kryon_delay(40);

    // Step 4: Start live PCM stream monitor
    drawBootProgress(sw, sh, hasSprite, 95,
                     hasMic ? "Starting live PCM stream..." : "No mic detected (playback only)",
                     hasSpk ? "Speaker ready" : "No speaker");
    if (hasMic && monitorOn) {
        if (!kryon_micStartStream(RATES[rateIdx])) {
            kryon_micGetLastError(errMsg, sizeof(errMsg));
            errHoldMs = kryon_millis();
        }
    }
    drawBootProgress(sw, sh, hasSprite, 100, "Ready!", errMsg[0] ? errMsg : "All systems initialized");
    kryon_delay(120);

    // Responsive layout
    const int32_t m = 8;
    const int32_t hdrH = 26;
    const int32_t vizY = hdrH + 4;
    const int32_t ctrlH = 24;
    const int32_t btnH = 34;
    const int32_t btnY = sh - btnH - 6;
    const int32_t slotY = btnY - 26;
    const int32_t ctrlY = slotY - ctrlH - 4;
    const int32_t meterH = 14;
    const int32_t meterY = ctrlY - meterH - 5;
    const int32_t vizH = meterY - vizY - 4;

    while (!kryon_shouldExit()) {
        const uint32_t now = kryon_millis();
        const int isRec = kryon_micIsRecording();
        const int isPlay = kryon_speakerIsPlaying();
        int isStream = kryon_micIsStreaming();
        const int hasFile = g_slotExists[slotIdx];

        // Auto-resume live stream monitor and refresh slot sizes when recording finishes
        if (wasRecording && !isRec) {
            refreshSlots();
            if (hasMic && monitorOn && !isPlay) {
                kryon_micStartStream(RATES[rateIdx]);
                isStream = kryon_micIsStreaming();
            }
        }
        wasRecording = isRec;
        setStatusLed(isRec, isPlay, isStream);

        // Read audio data
        int level = 0;
        int clip = 0;
        if (hasMic) {
            if (isStream && !isRec && !isPlay) {
                int32_t rd = kryon_micReadSamples(g_pcm, PCM_SAMPLES);
                if (rd > 0) {
                    g_pcmCount = rd;
                    analyzePcm(rd, vizMode == 1, &level, &clip);
                    lastLevel = level;
                } else {
                    lastLevel = (lastLevel * 7) / 8;
                    level = lastLevel;
                }
            } else {
                g_pcmCount = 0;
                level = isPlay ? 0 : kryon_micGetLevel();
                lastLevel = level;
                if (vizMode == 1) {
                    for (int b = 0; b < NUM_BANDS; b++) {
                        g_bandVal[b] *= 0.85f;
                        g_bandPeak[b] *= 0.90f;
                    }
                }
            }
            if (level >= peakLevel || now - peakHoldMs > 1200) {
                peakLevel = level;
                peakHoldMs = now;
            }
            if (clip) clipHoldMs = now;
            if (now - lastHistMs >= 80) {
                g_hist[g_histIdx] = (uint8_t)level;
                g_histIdx = (g_histIdx + 1) % HIST_LEN;
                lastHistMs = now;
            }
        }

        // Action helpers
        int doToggleRec = 0;
        int doTogglePlay = 0;
        int doDelete = 0;

        // Touch handling (rising edge)
        int32_t tx = 0, ty = 0;
        const int touched = kryon_getTouch(&tx, &ty);
        if (touched && !prevTouch) {
            // Header Viz toggle pill (top right)
            if (hit(tx, ty, sw - 70, 2, 64, 22)) {
                vizMode = (vizMode + 1) % 3;
            }
            // Control row: [Rate] [Dur] [Mon]
            else if (ty >= ctrlY && ty <= ctrlY + ctrlH) {
                int32_t cw = (sw - m * 2 - 8) / 3;
                if (tx < m + cw) {
                    rateIdx = (rateIdx + 1) % 4;
                    if (isStream && !isRec && !isPlay) {
                        kryon_micStopStream();
                        kryon_micStartStream(RATES[rateIdx]);
                    }
                } else if (tx < m + cw * 2 + 4) {
                    durIdx = (durIdx + 1) % 5;
                } else {
                    monitorOn = !monitorOn;
                    if (monitorOn && hasMic && !isRec && !isPlay) {
                        if (!kryon_micStartStream(RATES[rateIdx])) {
                            kryon_micGetLastError(errMsg, sizeof(errMsg));
                            errHoldMs = now;
                        }
                    } else if (!monitorOn && isStream) {
                        kryon_micStopStream();
                    }
                }
            }
            // Slot selector row (5 slots)
            else if (ty >= slotY && ty <= slotY + 22) {
                int32_t swSlot = (sw - m * 2 - (NUM_SLOTS - 1) * 4) / NUM_SLOTS;
                for (int s = 0; s < NUM_SLOTS; s++) {
                    int32_t sx = m + s * (swSlot + 4);
                    if (hit(tx, ty, sx, slotY, swSlot, 22)) {
                        if (!isRec && !isPlay) slotIdx = s;
                        break;
                    }
                }
            }
            // Bottom buttons: [REC/STOP] [PLAY/STOP] [DEL]
            else if (ty >= btnY && ty <= btnY + btnH) {
                int32_t delW = 54;
                int32_t mainW = (sw - m * 2 - delW - 12) / 2;
                if (tx < m + mainW) doToggleRec = 1;
                else if (tx < m + mainW * 2 + 6) doTogglePlay = 1;
                else doDelete = 1;
            }
        }
        prevTouch = touched;

        // Keyboard shortcuts
        if (kryon_kbHasKey()) {
            const int32_t k = kryon_kbGetKey();
            if (k == ' ' || k == '\n' || k == '\r') doToggleRec = 1;
            else if (k == 'p' || k == 'P') doTogglePlay = 1;
            else if (k == 'v' || k == 'V') vizMode = (vizMode + 1) % 3;
            else if (k == 'r' || k == 'R') {
                rateIdx = (rateIdx + 1) % 4;
                if (isStream && !isRec && !isPlay) {
                    kryon_micStopStream();
                    kryon_micStartStream(RATES[rateIdx]);
                }
            }
            else if (k == 'd' || k == 'D') durIdx = (durIdx + 1) % 5;
            else if (k == 'x' || k == 'X' || k == 8) doDelete = 1;
            else if (k >= '1' && k <= '5' && !isRec && !isPlay) slotIdx = k - '1';
        }

        if (doToggleRec) {
            if (isRec) {
                kryon_micStop();
            } else if (hasMic) {
                if (isPlay) kryon_speakerStop();
                if (isStream) kryon_micStopStream();
                if (!kryon_micRecordWithRate(SLOT_PATHS[slotIdx], DURS[durIdx], RATES[rateIdx])) {
                    kryon_micGetLastError(errMsg, sizeof(errMsg));
                    if (!errMsg[0]) s_copy(errMsg, "Record start failed", sizeof(errMsg));
                    errHoldMs = now;
                    if (monitorOn) kryon_micStartStream(RATES[rateIdx]);
                } else {
                    errMsg[0] = '\0';
                }
            }
        }
        if (doTogglePlay) {
            if (isPlay) {
                kryon_speakerStop();
                if (hasMic && monitorOn && !isRec) kryon_micStartStream(RATES[rateIdx]);
            } else if (hasSpk && hasFile && !isRec) {
                if (isStream) kryon_micStopStream();
                if (!kryon_speakerPlayWav(SLOT_PATHS[slotIdx])) {
                    s_copy(errMsg, "Playback failed", sizeof(errMsg));
                    errHoldMs = now;
                    if (hasMic && monitorOn) kryon_micStartStream(RATES[rateIdx]);
                }
            }
        }
        if (doDelete && hasFile && !isRec && !isPlay) {
            kryon_fsDelete(SLOT_PATHS[slotIdx]);
            refreshSlots();
        }

        if (errMsg[0] && now - errHoldMs > 3500) errMsg[0] = '\0';

        // ================= RENDER =================
        kryon_fillScreen(C_BG);

        // 1. Header Bar
        kryon_fillRect(0, 0, sw, hdrH, C_HEADER);
        kryon_drawFastHLine(0, hdrH, sw, isRec ? C_RED : (isPlay ? C_GREEN : C_CYAN));
        kryon_fillCircle(12, 13, 4, isRec ? C_RED : (isPlay ? C_GREEN : (isStream ? C_CYAN : C_MUTED)));
        kryon_setTextColor(C_TEXT, C_HEADER);
        kryon_drawString("Mic Studio", 22, 5, 2);

        // Status badge
        const char* stTxt = isRec ? "REC" : (isPlay ? "PLAY" : (isStream ? "LIVE" : "IDLE"));
        uint32_t stCol = isRec ? C_RED : (isPlay ? C_GREEN : (isStream ? C_BLUE : C_CARD));
        kryon_fillRoundRect(sw - 118, 4, 42, 18, 4, stCol);
        kryon_setTextColor(C_TEXT, stCol);
        kryon_drawString(stTxt, sw - 110, 9, 1);

        // Viz mode pill
        kryon_fillRoundRect(sw - 70, 4, 62, 18, 4, C_CARD);
        kryon_drawRoundRect(sw - 70, 4, 62, 18, 4, C_CYAN);
        kryon_setTextColor(C_CYAN, C_CARD);
        kryon_drawString(VIZ_LABELS[vizMode], sw - 58, 9, 1);

        // 2. Real-time Visualizer Panel
        kryon_fillRoundRect(m, vizY, sw - m * 2, vizH, 6, C_PANEL);
        kryon_drawRoundRect(m, vizY, sw - m * 2, vizH, 6, isRec ? C_RED : (isPlay ? C_GREEN : C_BORDER));

        const int32_t vx = m + 4;
        const int32_t vy = vizY + 4;
        const int32_t vw = sw - (m + 4) * 2;
        const int32_t vh = vizH - 8;

        if (!hasMic) {
            kryon_setTextColor(C_RED, C_PANEL);
            kryon_drawString("No Microphone Detected", vx + 16, vy + vh / 2 - 8, 2);
        } else if (errMsg[0]) {
            kryon_fillRoundRect(vx + 4, vy + vh / 2 - 14, vw - 8, 28, 5, C_DKRED);
            kryon_setTextColor(C_TEXT, C_DKRED);
            kryon_drawString(errMsg, vx + 12, vy + vh / 2 - 5, 1);
        } else if (isRec) {
            // Recording progress & live timer using micGetElapsedMs()
            uint32_t elMs = kryon_micGetElapsedMs();
            uint32_t maxMs = (uint32_t)DURS[durIdx] * 1000u;
            char tbuf[32];
            int p = 0;
            appendTimeMs(tbuf, &p, sizeof(tbuf), elMs);
            appendStr(tbuf, &p, sizeof(tbuf), " / ");
            appendUInt(tbuf, &p, sizeof(tbuf), (uint32_t)DURS[durIdx]);
            appendStr(tbuf, &p, sizeof(tbuf), "s");

            kryon_fillCircle(vx + 12, vy + 14, 5, (elMs % 600 < 300) ? C_RED : C_DKRED);
            kryon_setTextColor(C_RED, C_PANEL);
            kryon_drawString("RECORDING", vx + 24, vy + 7, 2);
            kryon_setTextColor(C_TEXT, C_PANEL);
            kryon_drawString(tbuf, vx + 24, vy + 28, 2);

            int32_t pbW = vw - 16;
            int32_t pbFill = maxMs > 0 ? (int32_t)((elMs * (uint32_t)pbW) / maxMs) : 0;
            if (pbFill > pbW) pbFill = pbW;
            kryon_fillRoundRect(vx + 8, vy + vh - 20, pbW, 10, 4, C_BG);
            if (pbFill > 0) kryon_fillRoundRect(vx + 8, vy + vh - 20, pbFill, 10, 4, C_RED);
        } else if (isPlay) {
            kryon_setTextColor(C_GREEN, C_PANEL);
            kryon_drawString("PLAYING", vx + 14, vy + 10, 2);
            kryon_setTextColor(C_TEXT, C_PANEL);
            kryon_drawString(SLOT_PATHS[slotIdx], vx + 14, vy + 32, 2);
        } else if (vizMode == 0 && g_pcmCount > 1) {
            // Oscilloscope mode with center line
            const int32_t midY = vy + vh / 2;
            kryon_drawFastHLine(vx, midY, vw, C_BORDER);
            int32_t prevX = vx;
            int32_t prevY = midY;
            for (int32_t x = 0; x < vw; x += 3) {
                int idx = (x * (g_pcmCount - 1)) / (vw > 1 ? vw - 1 : 1);
                int32_t s = g_pcm[idx];
                int32_t py = midY - (s * (vh / 2 - 2)) / 16384;
                if (py < vy) py = vy;
                if (py > vy + vh - 1) py = vy + vh - 1;
                if (x > 0) kryon_drawLine(prevX, prevY, vx + x, py, C_CYAN);
                prevX = vx + x;
                prevY = py;
            }
        } else if (vizMode == 1 && isStream) {
            // 16-Band Spectrum Analyzer
            int32_t bw = (vw - (NUM_BANDS - 1) * 2) / NUM_BANDS;
            if (bw < 2) bw = 2;
            for (int b = 0; b < NUM_BANDS; b++) {
                int32_t bx = vx + b * (bw + 2);
                int32_t bh = (int32_t)(g_bandVal[b] * (float)(vh - 4) / 100.0f);
                if (bh > vh - 4) bh = vh - 4;
                if (bh > 0) {
                    uint32_t col = (g_bandVal[b] > 75.0f) ? C_RED : (g_bandVal[b] > 45.0f ? C_YELLOW : C_CYAN);
                    kryon_fillRect(bx, vy + vh - bh, bw, bh, col);
                }
                int32_t pk = (int32_t)(g_bandPeak[b] * (float)(vh - 4) / 100.0f);
                if (pk > 2) kryon_drawFastHLine(bx, vy + vh - pk, bw, C_TEXT);
            }
        } else {
            // History VU mode (or paused stream info)
            int32_t hw = vw / HIST_LEN;
            if (hw < 2) hw = 2;
            for (int i = 0; i < HIST_LEN; i++) {
                int hi = (g_histIdx + i) % HIST_LEN;
                int32_t hval = g_hist[hi];
                int32_t bh = (hval * (vh - 4)) / 100;
                int32_t bx = vx + i * hw;
                if (bx + hw > vx + vw) break;
                if (bh > 0) {
                    uint32_t col = (hval > 80) ? C_RED : (hval > 50 ? C_YELLOW : C_GREEN);
                    kryon_fillRect(bx, vy + vh - bh, hw - 1, bh, col);
                }
            }
        }

        // Clipping badge overlay
        if (now - clipHoldMs < 600) {
            kryon_fillRoundRect(vx + vw - 38, vy + 2, 36, 14, 3, C_RED);
            kryon_setTextColor(C_TEXT, C_RED);
            kryon_drawString("CLIP", vx + vw - 33, vy + 5, 1);
        }

        // 3. VU Meter + Peak Hold Bar
        kryon_fillRoundRect(m, meterY, sw - m * 2, meterH, 4, C_PANEL);
        kryon_drawRoundRect(m, meterY, sw - m * 2, meterH, 4, C_BORDER);
        int32_t fillW = ((sw - m * 2 - 4) * level) / 100;
        if (fillW > 0) {
            uint32_t col = (level > 80) ? C_RED : (level > 50 ? C_YELLOW : C_GREEN);
            kryon_fillRoundRect(m + 2, meterY + 2, fillW, meterH - 4, 3, col);
        }
        if (peakLevel > 0) {
            int32_t pkX = m + 2 + ((sw - m * 2 - 4) * peakLevel) / 100;
            kryon_drawFastVLine(pkX, meterY + 2, meterH - 4, C_TEXT);
        }

        // 4. Control Pills: [Rate] [Duration] [Monitor]
        {
            int32_t cw = (sw - m * 2 - 8) / 3;
            char ctxt[24];
            int p = 0;
            appendStr(ctxt, &p, sizeof(ctxt), "Rate: ");
            appendStr(ctxt, &p, sizeof(ctxt), RATE_LABELS[rateIdx]);
            kryon_fillRoundRect(m, ctrlY, cw, ctrlH, 5, C_CARD);
            kryon_drawRoundRect(m, ctrlY, cw, ctrlH, 5, C_BORDER);
            kryon_setTextColor(C_CYAN, C_CARD);
            kryon_drawString(ctxt, m + 8, ctrlY + 8, 1);

            p = 0;
            appendStr(ctxt, &p, sizeof(ctxt), "Max: ");
            appendStr(ctxt, &p, sizeof(ctxt), DUR_LABELS[durIdx]);
            kryon_fillRoundRect(m + cw + 4, ctrlY, cw, ctrlH, 5, C_CARD);
            kryon_drawRoundRect(m + cw + 4, ctrlY, cw, ctrlH, 5, C_BORDER);
            kryon_setTextColor(C_AMBER, C_CARD);
            kryon_drawString(ctxt, m + cw + 12, ctrlY + 8, 1);

            kryon_fillRoundRect(m + cw * 2 + 8, ctrlY, cw, ctrlH, 5, monitorOn ? C_DKGREEN : C_CARD);
            kryon_drawRoundRect(m + cw * 2 + 8, ctrlY, cw, ctrlH, 5, monitorOn ? C_GREEN : C_BORDER);
            kryon_setTextColor(C_TEXT, monitorOn ? C_DKGREEN : C_CARD);
            kryon_drawString(monitorOn ? "Mon: ON" : "Mon: OFF", m + cw * 2 + 16, ctrlY + 8, 1);
        }

        // 5. Take Slots Row (1..5)
        {
            int32_t swSlot = (sw - m * 2 - (NUM_SLOTS - 1) * 4) / NUM_SLOTS;
            for (int s = 0; s < NUM_SLOTS; s++) {
                int32_t sx = m + s * (swSlot + 4);
                int exists = g_slotExists[s];
                int sel = (s == slotIdx);
                uint32_t sbg = sel ? C_BLUE : (exists ? C_CARD : C_PANEL);
                uint32_t sbd = sel ? C_CYAN : (exists ? C_GREEN : C_BORDER);
                kryon_fillRoundRect(sx, slotY, swSlot, 22, 4, sbg);
                kryon_drawRoundRect(sx, slotY, swSlot, 22, 4, sbd);

                char slbl[16];
                int p = 0;
                appendStr(slbl, &p, sizeof(slbl), "T");
                appendUInt(slbl, &p, sizeof(slbl), (uint32_t)(s + 1));
                if (exists) {
                    appendStr(slbl, &p, sizeof(slbl), " ");
                    appendUInt(slbl, &p, sizeof(slbl), g_slotSizeKb[s]);
                    appendStr(slbl, &p, sizeof(slbl), "K");
                }
                kryon_setTextColor(C_TEXT, sbg);
                kryon_drawString(slbl, sx + 5, slotY + 7, 1);
            }
        }

        // 6. Action Buttons: [REC/STOP] [PLAY/STOP] [DEL]
        {
            int32_t delW = 54;
            int32_t mainW = (sw - m * 2 - delW - 12) / 2;

            uint32_t recBg = !hasMic ? C_CARD : (isRec ? C_RED : C_DKRED);
            kryon_fillRoundRect(m, btnY, mainW, btnH, 6, recBg);
            kryon_drawRoundRect(m, btnY, mainW, btnH, 6, isRec ? C_TEXT : C_RED);
            kryon_setTextColor(C_TEXT, recBg);
            kryon_drawString(isRec ? "STOP REC" : "RECORD", m + mainW / 2 - 28, btnY + 10, 2);

            int canPlay = hasSpk && hasFile && !isRec;
            uint32_t playBg = isPlay ? C_AMBER : (canPlay ? C_DKGREEN : C_CARD);
            kryon_fillRoundRect(m + mainW + 6, btnY, mainW, btnH, 6, playBg);
            kryon_drawRoundRect(m + mainW + 6, btnY, mainW, btnH, 6, canPlay || isPlay ? C_GREEN : C_BORDER);
            kryon_setTextColor(isPlay ? C_BG : C_TEXT, playBg);
            kryon_drawString(isPlay ? "STOP" : "PLAY", m + mainW + 6 + mainW / 2 - 20, btnY + 10, 2);

            int canDel = hasFile && !isRec && !isPlay;
            uint32_t delBg = canDel ? C_CARD : C_PANEL;
            kryon_fillRoundRect(m + mainW * 2 + 12, btnY, delW, btnH, 6, delBg);
            kryon_drawRoundRect(m + mainW * 2 + 12, btnY, delW, btnH, 6, canDel ? C_RED : C_BORDER);
            kryon_setTextColor(canDel ? C_RED : C_MUTED, delBg);
            kryon_drawString("DEL", m + mainW * 2 + 24, btnY + 10, 2);
        }

        if (hasSprite) kryon_pushSprite(0, 0);
        kryon_delay(25);
    }

    kryon_micStopStream();
    kryon_micStop();
    kryon_speakerStop();
    setStatusLed(0, 0, 0);
    if (hasSprite) kryon_deleteSprite();
    return 0;
}
