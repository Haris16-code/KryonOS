#include "../../../sdk/kryon_wasm.h"

static void appendStr(char* dst, int* pos, int maxLen, const char* s) {
    while (*s && *pos < maxLen - 1) dst[(*pos)++] = *s++;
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

#define C_BG       0x0841
#define C_PANEL    0x18E3
#define C_BORDER   0x4A69
#define C_TEXT     0xFFFF
#define C_MUTED    0xAD55
#define C_GREEN    0x07E0
#define C_YELLOW   0xFFE0
#define C_RED      0xF800
#define C_CYAN     0x07FF
#define C_DARKBAR  0x2104

static const char* REC_PATH = "recording.wav";

static void setStatusLed(int recording, int playing) {
    if (!kryon_deviceHasRGB()) return;
    if (recording)      kryon_deviceSetRGB(255, 0, 0);
    else if (playing)   kryon_deviceSetRGB(0, 200, 40);
    else                kryon_deviceSetRGB(0, 0, 0);
}

int main(void) {
    const int32_t sw = kryon_screenWidth();
    const int32_t sh = kryon_screenHeight();
    const int hasSprite = kryon_createSprite(sw, sh);
    if (hasSprite) kryon_bindSprite(1);

    const int hasMic = kryon_micIsAvailable();
    const int hasSpk = kryon_deviceHasSpeaker();

    // Responsive layout
    const int32_t margin = 14;
    const int32_t meterX = margin;
    const int32_t meterY = 58;
    const int32_t meterW = sw - margin * 2;
    const int32_t meterH = 28;

    const int32_t btnH = 40;
    const int32_t btnY = sh - btnH - 16;
    const int32_t btnGap = 12;
    const int32_t btnW = (sw - margin * 2 - btnGap) / 2;
    const int32_t recBtnX = margin;
    const int32_t playBtnX = margin + btnW + btnGap;

    int prevTouch = 0;
    int wasRecording = 0;
    uint32_t recStartMs = 0;
    int peakLevel = 0;
    uint32_t peakHoldMs = 0;

    while (!kryon_shouldExit()) {
        const uint32_t now = kryon_millis();
        const int isRec = kryon_micIsRecording();
        const int isPlay = kryon_speakerIsPlaying();
        const int hasFile = kryon_fsExists(REC_PATH);

        if (wasRecording && !isRec) {
            // Recording just finished
            setStatusLed(0, isPlay);
        }
        wasRecording = isRec;

        // Read live microphone level (0-100) while not playing
        int level = 0;
        if (hasMic) {
            level = kryon_micGetLevel();
            if (level >= peakLevel || now - peakHoldMs > 1200) {
                peakLevel = level;
                peakHoldMs = now;
            }
        }

        // Touch handling (rising edge)
        int32_t tx = 0, ty = 0;
        const int touched = kryon_getTouch(&tx, &ty);
        if (touched && !prevTouch) {
            if (tx >= recBtnX && tx <= recBtnX + btnW && ty >= btnY && ty <= btnY + btnH) {
                if (isRec) {
                    kryon_micStop();
                    setStatusLed(0, 0);
                } else if (hasMic) {
                    if (isPlay) kryon_speakerStop();
                    if (kryon_micRecord(REC_PATH, 10)) {
                        recStartMs = now;
                        setStatusLed(1, 0);
                    }
                }
            } else if (tx >= playBtnX && tx <= playBtnX + btnW && ty >= btnY && ty <= btnY + btnH) {
                if (isPlay) {
                    kryon_speakerStop();
                    setStatusLed(isRec, 0);
                } else if (hasSpk && hasFile && !isRec) {
                    if (kryon_speakerPlayWav(REC_PATH)) {
                        setStatusLed(0, 1);
                    }
                }
            }
        }
        prevTouch = touched;

        // Keyboard / Trackball shortcuts (Space/Enter = Record/Stop, P = Play/Stop)
        if (kryon_kbHasKey()) {
            const int32_t k = kryon_kbGetKey();
            if (k == ' ' || k == '\n' || k == '\r') {
                if (isRec) { kryon_micStop(); setStatusLed(0, 0); }
                else if (hasMic) {
                    if (isPlay) kryon_speakerStop();
                    if (kryon_micRecord(REC_PATH, 10)) { recStartMs = now; setStatusLed(1, 0); }
                }
            } else if (k == 'p' || k == 'P') {
                if (isPlay) { kryon_speakerStop(); setStatusLed(isRec, 0); }
                else if (hasSpk && hasFile && !isRec) {
                    if (kryon_speakerPlayWav(REC_PATH)) setStatusLed(0, 1);
                }
            }
        }

        // Draw UI
        kryon_fillScreen(C_BG);
        kryon_setTextColor(C_CYAN, C_BG);
        kryon_drawString("Mic Recorder", margin, 12, 4);

        char info[64];
        if (!hasMic) {
            kryon_setTextColor(C_RED, C_BG);
            kryon_drawString("No microphone on this board", margin, 40, 2);
        } else {
            int p = 0;
            appendStr(info, &p, sizeof(info), "Level: ");
            appendUInt(info, &p, sizeof(info), (uint32_t)level);
            appendStr(info, &p, sizeof(info), "%  Peak: ");
            appendUInt(info, &p, sizeof(info), (uint32_t)peakLevel);
            appendStr(info, &p, sizeof(info), "%");
            kryon_setTextColor(C_MUTED, C_BG);
            kryon_drawString(info, margin, 38, 2);
        }

        // Live VU Meter bar
        kryon_fillRoundRect(meterX, meterY, meterW, meterH, 6, C_DARKBAR);
        kryon_drawRoundRect(meterX, meterY, meterW, meterH, 6, C_BORDER);
        const int32_t fillW = (meterW - 6) * level / 100;
        if (fillW > 0) {
            const uint32_t barCol = (level > 80) ? C_RED : (level > 50 ? C_YELLOW : C_GREEN);
            kryon_fillRoundRect(meterX + 3, meterY + 3, fillW, meterH - 6, 4, barCol);
        }
        const int32_t peakX = meterX + 3 + (meterW - 6) * peakLevel / 100;
        if (peakLevel > 0) {
            kryon_drawFastVLine(peakX, meterY + 2, meterH - 4, C_TEXT);
        }

        // Status Card
        const int32_t cardY = meterY + meterH + 14;
        const int32_t cardH = btnY - cardY - 12;
        if (cardH >= 36) {
            kryon_fillRoundRect(margin, cardY, meterW, cardH, 8, C_PANEL);
            kryon_drawRoundRect(margin, cardY, meterW, cardH, 8, isRec ? C_RED : (isPlay ? C_GREEN : C_BORDER));
            if (isRec) {
                uint32_t sec = (now - recStartMs) / 1000;
                int p = 0;
                appendStr(info, &p, sizeof(info), "RECORDING... ");
                appendUInt(info, &p, sizeof(info), sec);
                appendStr(info, &p, sizeof(info), "s / 10s");
                kryon_setTextColor(C_RED, C_PANEL);
                kryon_drawString(info, margin + 12, cardY + 12, 2);
            } else if (isPlay) {
                kryon_setTextColor(C_GREEN, C_PANEL);
                kryon_drawString("PLAYING recording.wav...", margin + 12, cardY + 12, 2);
            } else if (hasFile) {
                int32_t sz = kryon_fsGetFileSize(REC_PATH);
                int p = 0;
                appendStr(info, &p, sizeof(info), "Ready: recording.wav (");
                appendUInt(info, &p, sizeof(info), (uint32_t)(sz > 0 ? sz / 1024 : 0));
                appendStr(info, &p, sizeof(info), " KB)");
                kryon_setTextColor(C_TEXT, C_PANEL);
                kryon_drawString(info, margin + 12, cardY + 12, 2);
            } else {
                kryon_setTextColor(C_MUTED, C_PANEL);
                kryon_drawString("Tap Record to capture audio", margin + 12, cardY + 12, 2);
            }
        }

        // Record / Stop button
        const uint32_t recBg = !hasMic ? C_DARKBAR : (isRec ? C_RED : 0xB000);
        kryon_fillRoundRect(recBtnX, btnY, btnW, btnH, 8, recBg);
        kryon_setTextColor(C_TEXT, recBg);
        kryon_drawString(isRec ? "STOP REC" : "RECORD", recBtnX + btnW / 2 - 28, btnY + 12, 2);

        // Play / Stop button
        const int canPlay = hasSpk && hasFile && !isRec;
        const uint32_t playBg = isPlay ? C_YELLOW : (canPlay ? 0x04E0 : C_DARKBAR);
        kryon_fillRoundRect(playBtnX, btnY, btnW, btnH, 8, playBg);
        kryon_setTextColor(isPlay ? C_BG : C_TEXT, playBg);
        kryon_drawString(isPlay ? "STOP PLAY" : "PLAY", playBtnX + btnW / 2 - 22, btnY + 12, 2);

        if (hasSprite) kryon_pushSprite(0, 0);
        kryon_delay(30);
    }

    kryon_micStop();
    kryon_speakerStop();
    setStatusLed(0, 0);
    if (hasSprite) kryon_deleteSprite();
    return 0;
}
