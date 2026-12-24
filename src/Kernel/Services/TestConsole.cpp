#if defined(KRYONOS_TEST_CONSOLE)

#include "TestConsole.h"
#include <LittleFS.h>
#include <TFT_eSPI.h>
#include <WiFi.h>
#include <esp_rom_crc.h>
#include <mbedtls/base64.h>
#include <vector>
#include "IPCManager.h"
#include "../Core/HarixKernel.h"

extern TFT_eSPI tft;
extern int currentState;

static const uint32_t PRESS_MS = 150;     // long enough for the slowest screen, too short to repeat
static const size_t MAX_LINE = 200;
static const size_t TRANSFER_BLOCK = 64;  // tools/board_test.py has the same number
static const int TEXT_HEIGHT = 16;        // font 2, the font of every button in the system

static uint16_t s_pressX = 0, s_pressY = 0;
static uint32_t s_pressedAt = 0, s_pressMs = 0; // 0 ms: nothing is pressed
static String s_line = "";
static String s_appToRun = "";
static String s_number = "";              // of the command being carried out, like "#12 "
static String s_answeredNumber = "", s_lastAnswer = "";
static bool s_busy = false;

// The USB port takes only as much as it has room for, so the rest is offered again.
static void sendLine(const char *line) {
    size_t left = strlen(line);
    for (uint32_t start = millis(); left > 0 && millis() - start < 2000;) {
        size_t sent = Serial.write((const uint8_t *)line, left);
        if (sent == 0) delay(1);
        line += sent;
        left -= sent;
    }
}

static void answer(const String &text) {
    s_answeredNumber = s_number;
    s_lastAnswer = text;
    sendLine(("[TEST] " + s_number + text + "\n").c_str());
    Serial.flush(); // or the USB port may keep the last bytes until there is more to send
}

static uint8_t *allocate(size_t bytes) {
    uint8_t *memory = psramFound() ? (uint8_t *)ps_malloc(bytes) : nullptr;
    return memory ? memory : (uint8_t *)malloc(bytes);
}

static void press(int x, int y, int ms) {
    s_pressX = x;
    s_pressY = y;
    s_pressedAt = millis();
    s_pressMs = ms;
}

// ============================================================
// PRESS A TEXT WHERE IT IS DRAWN
// ============================================================
// The text is drawn into memory and then looked for on the screen, in any colour on any other. A test can
// so press "BACK" without knowing where a screen of this size has it, and it finds out whether the button
// reacts at the place where the user sees it.
static bool findText(const String &text, int *centreX, int *centreY) {
    struct Point { int16_t x, y; };
    std::vector<Point> letters, around;
    int left = INT16_MAX, right = 0;
    {
        TFT_eSprite drawn(&tft);
        drawn.setColorDepth(16);
        int width = tft.textWidth(text, 2) + 4;
        if (!drawn.createSprite(width, TEXT_HEIGHT)) return false;
        drawn.fillSprite(TFT_BLACK);
        drawn.setTextDatum(TL_DATUM);
        drawn.setTextColor(TFT_WHITE, TFT_BLACK);
        drawn.drawString(text, 0, 0, 2);
        for (int y = 0; y < TEXT_HEIGHT; y++) {
            for (int x = 0; x < width; x++) {
                if (drawn.readPixel(x, y) == 0) continue;
                letters.push_back({(int16_t)x, (int16_t)y});
                left = min(left, x);
                right = max(right, x);
            }
        }
        if (letters.empty()) return false;
        // Three clear columns on either side: "BACK" is not found in "BACKUP"
        for (int y = 0; y < TEXT_HEIGHT; y++) {
            for (int x = left - 3; x <= right + 3; x++) {
                bool inside = (x >= 0 && x < width);
                if (!inside || drawn.readPixel(x, y) == 0) around.push_back({(int16_t)x, (int16_t)y});
            }
        }
        drawn.deleteSprite();
    }

    Point beside = letters[0]; // a point inside the text that is not part of a letter
    for (const Point &p : around) {
        if (p.x >= left && p.x <= right) { beside = p; break; }
    }

    const int screenW = tft.width(), screenH = tft.height();
    uint16_t *screen = (uint16_t *)allocate(screenW * screenH * sizeof(uint16_t));
    if (!screen) return false;
    for (int y = 0; y < screenH; y++) tft.readRect(0, y, screenW, 1, screen + y * screenW);

    bool found = false;
    for (int y0 = 0; y0 <= screenH - TEXT_HEIGHT && !found; y0++) {
        for (int x0 = -left; x0 + right < screenW && !found; x0++) {
            const uint16_t *corner = screen + y0 * screenW + x0;
            const uint16_t colour = corner[letters[0].y * screenW + letters[0].x];
            // Most of a screen is of one colour: two points settle that without the whole comparison
            if (corner[beside.y * screenW + beside.x] == colour) continue;
            bool same = true;
            for (const Point &p : letters) {
                if (corner[p.y * screenW + p.x] != colour) { same = false; break; }
            }
            for (size_t i = 0; same && i < around.size(); i++) {
                int x = x0 + around[i].x;
                if (x >= 0 && x < screenW && corner[around[i].y * screenW + around[i].x] == colour) same = false;
            }
            if (same) {
                *centreX = x0 + (left + right) / 2;
                *centreY = y0 + TEXT_HEIGHT / 2;
                found = true;
            }
        }
    }
    free(screen);
    return found;
}

// ============================================================
// READ THE SCREEN
// ============================================================
// One line for each row, so that a message printed by another task in between does no harm. A row is a list
// of runs: how many pixels, then their colour, high byte first.
static void sendScreen(int x, int y, int w, int h) {
    x = constrain(x, 0, tft.width() - 1);
    y = constrain(y, 0, tft.height() - 1);
    w = constrain(w, 1, tft.width() - x);
    h = constrain(h, 1, tft.height() - y);
    std::vector<uint16_t> row(w);
    std::vector<uint8_t> runs(w * 3);
    std::vector<char> text(w * 4 + 32);

    answer("screen " + String(w) + " " + String(h));
    for (int line = 0; line < h; line++) {
        tft.readRect(x, y + line, w, 1, row.data()); // in the display's byte order
        size_t n = 0;
        for (int i = 0; i < w;) {
            int length = 1;
            while (i + length < w && length < 255 && row[i + length] == row[i]) length++;
            runs[n++] = length;
            memcpy(&runs[n], &row[i], 2);
            n += 2;
            i += length;
        }
        size_t written = 0;
        int start = snprintf(text.data(), text.size(), "[TEST] row %d ", line);
        mbedtls_base64_encode((unsigned char *)text.data() + start, text.size() - start - 1, &written, runs.data(), n);
        text[start + written] = '\n';
        text[start + written + 1] = '\0';
        sendLine(text.data());
    }
    answer("ok");
}

// ============================================================
// PUT A TEST APP ON THE BOARD
// ============================================================
static bool localPath(const String &path, String *inside) {
    if (!path.startsWith("/local/")) return false;
    *inside = path.substring(6);
    return true;
}

// receive <path> <size>: the bytes follow in blocks, and the next block is sent only after the answer to the
// last one. The USB port loses bytes that come faster than they are read.
static void receiveFile(const String &arguments) {
    int space = arguments.indexOf(' ');
    String path;
    if (space < 0 || !localPath(arguments.substring(0, space), &path)) return answer("failed: receive <path in /local> <size>");
    size_t left = arguments.substring(space + 1).toInt();
    File file = LittleFS.open(path, "w", true);
    if (!file) return answer("failed: cannot open the file");
    answer("ok");

    uint8_t block[TRANSFER_BLOCK];
    while (left > 0) {
        size_t length = min(left, sizeof(block)), got = 0;
        for (uint32_t start = millis(); got < length;) {
            if (Serial.available()) {
                block[got++] = Serial.read();
            } else if (millis() - start > 2000) {
                file.close();
                return answer("failed: bytes are missing");
            } else {
                delay(1);
            }
        }
        if (file.write(block, length) != length) return answer("failed: no room");
        left -= length;
        if (left == 0) file.close();
        answer("ok");
    }
}

static void checkFile(const String &fullPath) {
    String path;
    if (!localPath(fullPath, &path) || !LittleFS.exists(path)) return answer("ok 0 0");
    File file = LittleFS.open(path, "r");
    uint8_t piece[256];
    uint32_t crc = 0;
    size_t size = 0;
    while (size_t length = file.read(piece, sizeof(piece))) {
        crc = esp_rom_crc32_le(crc, piece, length);
        size += length;
    }
    answer("ok " + String(size) + " " + String(crc));
}

// ============================================================
// COMMANDS
// ============================================================
static void command(String line) {
    // "#12 press BACK". The USB port of some chips loses a line now and then, so the other end asks again
    // under the same number when no answer comes. What was already done is then not done twice.
    s_number = "";
    int space = line.indexOf(' ');
    if (line.startsWith("#") && space > 0) {
        s_number = line.substring(0, space + 1);
        line = line.substring(space + 1);
        if (s_number == s_answeredNumber && !line.startsWith("screen")) return answer(s_lastAnswer);
    }

    space = line.indexOf(' ');
    String name = (space < 0) ? line : line.substring(0, space);
    String arguments = (space < 0) ? "" : line.substring(space + 1);
    int a = 0, b = 0, c = 0, d = 0;
    int numbers = sscanf(arguments.c_str(), "%d %d %d %d", &a, &b, &c, &d);

    if (name == "info") {
        answer("ok KryonOS " KRYONOS_VERSION ", screen " + String(tft.width()) + "x" + String(tft.height()) +
               ", state " + String(currentState) + ", heap " + String(ESP.getFreeHeap()) +
               ", least " + String(ESP.getMinFreeHeap()) + ", psram " + String(ESP.getFreePsram()) + ", up " + String(millis()));
    } else if (name == "tap" && numbers >= 2) {
        press(a, b, numbers >= 3 ? c : PRESS_MS);
        answer("ok");
    } else if (name == "press" && arguments.length() > 0) {
        int x = 0, y = 0;
        if (!findText(arguments, &x, &y)) return answer("failed: \"" + arguments + "\" is not on the screen");
        press(x, y, PRESS_MS);
        answer("ok " + String(x) + " " + String(y));
    } else if (name == "screen") {
        if (numbers >= 4) sendScreen(a, b, c, d);
        else sendScreen(0, 0, tft.width(), tft.height());
    } else if (name == "run" && arguments.length() > 0) {
        s_appToRun = arguments;
        answer("ok");
    } else if (name == "receive") {
        receiveFile(arguments);
    } else if (name == "check") {
        checkFile(arguments);
    } else if (name == "wifi") {
        WiFi.mode(WIFI_STA);
        answer("ok " + String(WiFi.scanNetworks()) + " networks");
        WiFi.scanDelete();
    } else if (name == "reboot") {
        answer("ok");
        Serial.flush();
        delay(100);
        ESP.restart();
    } else {
        answer("failed: info, tap <x> <y> [ms], press <text>, screen [<x> <y> <w> <h>], run <app folder>, "
               "receive <path> <size>, check <path>, wifi, reboot");
    }
}

static void readCommands() {
    if (s_busy) return; // a command may itself end up in a touch reading
    s_busy = true;
    while (Serial.available()) {
        char character = Serial.read();
        if (character == '\n') {
            String line = s_line;
            s_line = "";
            line.trim();
            if (line.length() > 0) command(line);
        } else if (s_line.length() < MAX_LINE) {
            s_line += character;
        }
    }
    s_busy = false;
}

bool TestConsole::getTouch(uint16_t *x, uint16_t *y) {
    readCommands();
    if (s_pressMs == 0) return false;
    if (millis() - s_pressedAt >= s_pressMs) {
        s_pressMs = 0;
        return false;
    }
    *x = s_pressX;
    *y = s_pressY;
    return true;
}

void TestConsole::loop() {
    readCommands();
    if (s_appToRun.length() == 0) return;

    String folder = s_appToRun;
    s_appToRun = "";
    if (!folder.endsWith("/")) folder += "/";
    currentState = 2; // STATE_RUN_APP
    tft.fillScreen(TFT_BLACK);
    tft.setTextDatum(TL_DATUM);
    for (const auto &app : IPCManager::getRegisteredApps()) {
        if (folder.startsWith(app.appPath)) IPCManager::setCurrentAppId(app.appId);
    }
    HarixKernel::runFile((folder + "main.js").c_str());
    sendLine("[TEST] app ended\n");
    currentState = 0; // STATE_LAUNCHER
}

#endif // KRYONOS_TEST_CONSOLE
