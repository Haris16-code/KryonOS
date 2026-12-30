#if defined(KRYONOS_TEST_CONSOLE)

#include "TestConsole.h"
#include <ArduinoJson.h>
#include <TFT_eSPI.h>
#include <WiFi.h>
#include <esp_heap_caps.h>
#include <esp_rom_crc.h>
#include <esp_timer.h>
#include <mbedtls/base64.h>
#include <vector>
#include "IPCManager.h"
#include "NotificationManager.h"
#include "../Core/HarixKernel.h"
#include "../Screens.h"
#include "../../FileSystem/FileSystem.h"
#include "../../Hal/Audio/AudioEngine.h"
#include "../../Hal/Boards/Board.h"
#include "../../Hal/Graphics/FramePusher.h"
#include "../../Runtime/JSBindings.h"
#include "../../Settings/TouchDriver.h"
#if defined(BOARD_SOUND_IN_BOARD_LAYER)
#include <Wire.h>
#include <driver/i2s.h>
#include "../../Hal/Audio/ES8311.h"
#endif

extern TFT_eSPI tft;

static const uint32_t PRESS_MS = 150;     // long enough for the slowest screen, too short to repeat
static const uint32_t ARRIVES_MS = 500;   // a permission question ignores fingers for its first 400 ms
static const size_t MAX_LINE = 200;
static const size_t TRANSFER_BLOCK = 64;  // tools/board_test.py has the same number

static int s_pressX = 0, s_pressY = 0;
static int s_pressToX = 0, s_pressToY = 0; // where the finger leaves the screen
static uint32_t s_pressMs = 0;            // 0: nothing is pressed or about to be
static uint32_t s_pressAfter = 0, s_pressedAt = 0;
static bool s_pressBegan = false;
static String s_line = "";
static String s_appToRun = "";
static BoardKey s_key = BOARD_KEY_NONE;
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

static void swipe(int x, int y, int toX, int toY, int ms, uint32_t after = ARRIVES_MS) {
    s_pressX = x;
    s_pressY = y;
    s_pressToX = toX;
    s_pressToY = toY;
    s_pressAfter = millis() + after;
    s_pressBegan = false;
    s_pressMs = ms;
}

static void press(int x, int y, int ms, uint32_t after = ARRIVES_MS) { swipe(x, y, x, y, ms, after); }

// ============================================================
// PRESS A TEXT WHERE IT IS DRAWN
// ============================================================
// The text is drawn into memory and then looked for on the screen, in any colour on any other. A test can
// so press "BACK" without knowing where a screen of this size has it, and it finds out whether the button
// reacts at the place where the user sees it.
static bool findText(const String &text, int font, int height, int *centreX, int *centreY) {
    struct Point { int16_t x, y; };
    std::vector<Point> letters, around;
    int left = INT16_MAX, right = 0;
    {
        TFT_eSprite drawn(&tft);
        drawn.setColorDepth(16);
        int width = drawn.textWidth(text, font) + 4; // not of the display: an app may have changed its text size
        if (!drawn.createSprite(width, height)) return false;
        drawn.fillSprite(TFT_BLACK);
        drawn.setTextDatum(TL_DATUM);
        drawn.setTextColor(TFT_WHITE, TFT_BLACK);
        drawn.drawString(text, 0, 0, font);
        for (int y = 0; y < height; y++) {
            for (int x = 0; x < width; x++) {
                if (drawn.readPixel(x, y) == 0) continue;
                letters.push_back({(int16_t)x, (int16_t)y});
                left = min(left, x);
                right = max(right, x);
            }
        }
        if (letters.empty()) return false;
        // Three clear columns on either side: "BACK" is not found in "BACKUP"
        for (int y = 0; y < height; y++) {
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
    FramePusher::wait();
    for (int y = 0; y < screenH; y++) tft.readRect(0, y, screenW, 1, screen + y * screenW);

    bool found = false;
    for (int y0 = 0; y0 <= screenH - height && !found; y0++) {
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
                *centreY = y0 + height / 2;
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
static void clip(int &x, int &y, int &w, int &h) {
    x = constrain(x, 0, tft.width() - 1);
    y = constrain(y, 0, tft.height() - 1);
    w = constrain(w, 1, tft.width() - x);
    h = constrain(h, 1, tft.height() - y);
}

static void sendScreen(int x, int y, int w, int h) {
    clip(x, y, w, h);
    std::vector<uint16_t> row(w);
    FramePusher::wait();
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

// sum <x> <y> <w> <h>: one number for a part of the screen. It is the same again only for the same picture, and much
// faster than the picture itself.
static void sumScreen(int x, int y, int w, int h) {
    clip(x, y, w, h);
    std::vector<uint16_t> row(w);
    uint32_t crc = 0;
    FramePusher::wait();
    for (int line = 0; line < h; line++) {
        tft.readRect(x, y + line, w, 1, row.data());
        crc = esp_rom_crc32_le(crc, (const uint8_t *)row.data(), w * sizeof(uint16_t));
    }
    answer("ok " + String(crc));
}

// ============================================================
// PUT A TEST APP ON THE BOARD
// ============================================================
// receive <path> <size>: the bytes follow in blocks, and the next block is sent only after the answer to the
// last one. The USB port loses bytes that come faster than they are read.
static void receiveFile(const String &arguments) {
    int space = arguments.indexOf(' ');
    if (space < 0) return answer("failed: receive <path in /local or /sd> <size>");
    size_t left = arguments.substring(space + 1).toInt();
    File file = FileSystem::openFile(arguments.substring(0, space).c_str(), "w"); // makes the folders too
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

static void checkFile(const String &path) {
    if (!FileSystem::exists(path.c_str())) return answer("ok 0 0");
    File file = FileSystem::openFile(path.c_str(), "r");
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
// HEAR WHAT THE BOARD PLAYS
// ============================================================
// sound <ms> [tone <frequency> <ms> | notification | <file>]: records for that long and plays it meanwhile. The
// codec sends back what it gets for the speaker in the left slot, and what its microphone hears in the right
// one. The answer gives the measured sample rate, and the samples follow, some in each line.
static void sendSound(int ms, const String &what) {
#if defined(BOARD_SOUND_IN_BOARD_LAYER)
    if (!AudioEngine::init()) return answer("failed: the sound hardware does not start");
    int frequency = 0, length = 0;
    const bool tone = sscanf(what.c_str(), "tone %d %d", &frequency, &length) == 2;
    auto play = [&]() {
        if (tone) return AudioEngine::playTone(frequency, length, 30);
        if (what == "notification") return NotificationManager::post("Test", "With a sound", "info", 500, true) >= 0;
        return AudioEngine::play(what.c_str());
    };
    if (getSoundPins().in < 0) { // it can only be heard
        if (what.length() > 0) play();
        return answer("failed: no sound comes back on this board");
    }
    static const size_t FRAMES = 512; // as many as AudioEngine has in one DMA buffer
    static int16_t piece[FRAMES * 2];
    const size_t room = (size_t)ms * 48 + FRAMES;
    int16_t *recorded = (int16_t *)allocate(room * 2 * sizeof(int16_t));
    if (!recorded) return answer("failed: no memory");

    ES8311 codec(Wire1);
    codec.setLoopback(true);
    size_t bytes = 0;
    while (i2s_read(I2S_NUM_0, piece, sizeof(piece), &bytes, 0) == ESP_OK && bytes > 0) {} // from before
    // The next one was partly filled before the switch: with the microphone, also in the left slot
    for (int i = 0; i < 2; i++) i2s_read(I2S_NUM_0, piece, sizeof(piece), &bytes, pdMS_TO_TICKS(200));

    const bool plays = what.length() == 0 || play();

    // A read ends with the DMA buffer, so the time between two of them gives the real sample rate.
    size_t frames = 0, halfway = 0;
    uint32_t start = millis(), halfwayAt = 0, endedAt = 0;
    while (plays && millis() - start < (uint32_t)ms && frames + FRAMES <= room) {
        if (i2s_read(I2S_NUM_0, piece, sizeof(piece), &bytes, pdMS_TO_TICKS(200)) != ESP_OK || bytes < sizeof(piece)) break;
        endedAt = micros();
        memcpy(recorded + frames * 2, piece, bytes);
        frames += FRAMES;
        if (halfway == 0 && millis() - start >= (uint32_t)ms / 2) {
            halfway = frames;
            halfwayAt = endedAt;
        }
    }
    codec.setLoopback(false);

    if (halfway == 0 || frames <= halfway) {
        free(recorded);
        return answer(plays ? "failed: nothing arrives" : "failed: it is not played");
    }
    int rate = (int)((frames - halfway) * 1000000.0 / (endedAt - halfwayAt) + 0.5);
    answer("sound " + String(rate) + " " + String(frames));
    static const size_t IN_A_LINE = 128;
    char text[IN_A_LINE * 6 + 40];
    for (size_t i = 0; i < frames; i += IN_A_LINE) {
        size_t written = 0;
        int begin = snprintf(text, sizeof(text), "[TEST] samples %u ", (unsigned)i);
        mbedtls_base64_encode((unsigned char *)text + begin, sizeof(text) - begin - 1, &written,
                              (const uint8_t *)(recorded + i * 2), IN_A_LINE * 2 * sizeof(int16_t));
        text[begin + written] = '\n';
        text[begin + written + 1] = '\0';
        sendLine(text);
    }
    free(recorded);
    answer("ok");
#else
    answer("failed: no sound on this board");
#endif
}

// ============================================================
// FILES TO THE COMPUTER
// ============================================================
static void sendFile(const String &path) {
    if (FileSystem::isSystemPath(path.c_str())) return answer("failed: not a file for others");
    File file = FileSystem::openFile(path.c_str(), "r");
    if (!file) return answer("failed: no such file");
    uint8_t piece[384];
    char text[sizeof(piece) * 4 / 3 + 40];
    for (size_t at = 0, got; (got = file.read(piece, sizeof(piece))) > 0; at += got) {
        size_t written = 0;
        int begin = snprintf(text, sizeof(text), "[TEST] bytes %u ", (unsigned)at);
        mbedtls_base64_encode((unsigned char *)text + begin, sizeof(text) - begin - 1, &written, piece, got);
        text[begin + written] = '\n';
        text[begin + written + 1] = '\0';
        sendLine(text);
    }
    answer("ok " + String(file.size()));
    file.close();
}

// ============================================================
// STORED PERMISSIONS
// ============================================================
// permissions <package> [<name>,<name> | none]: what the user has allowed this app for good. With names, or
// "none", that is changed first.
static void storedPermissions(const String &arguments) {
    static const char *PATH = "/local/system/app_permissions.json"; // as in JSBindings.cpp
    int space = arguments.indexOf(' ');
    String package = (space < 0) ? arguments : arguments.substring(0, space);

    JsonDocument stored;
    if (FileSystem::exists(PATH)) deserializeJson(stored, FileSystem::readTextFile(PATH));
    if (space >= 0) {
        String names = arguments.substring(space + 1);
        stored.remove(package);
        while (names.length() > 0 && names != "none") {
            int comma = names.indexOf(',');
            stored[package].add((comma < 0) ? names : names.substring(0, comma));
            names = (comma < 0) ? "" : names.substring(comma + 1);
        }
        String text;
        serializeJson(stored, text);
        FileSystem::writeTextFile(PATH, text.c_str());
        JSBindings::revokeSessionPermission(package);
    }

    String names;
    for (JsonVariant name : stored[package].as<JsonArray>()) names += (names.length() > 0 ? "," : "") + name.as<String>();
    answer("ok " + (names.length() > 0 ? names : String("none")));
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
        if (s_number == s_answeredNumber && !line.startsWith("screen") && !line.startsWith("sound") &&
            !line.startsWith("send")) return answer(s_lastAnswer);
    }

    space = line.indexOf(' ');
    String name = (space < 0) ? line : line.substring(0, space);
    String arguments = (space < 0) ? "" : line.substring(space + 1);
    int a = 0, b = 0, c = 0, d = 0, e = 0;
    int numbers = sscanf(arguments.c_str(), "%d %d %d %d %d", &a, &b, &c, &d, &e);

    if (name == "info") {
        answer("ok KryonOS " KRYONOS_VERSION ", screen " + String(tft.width()) + "x" + String(tft.height()) +
               ", state " + String(currentState) + ", heap " + String(ESP.getFreeHeap()) +
               ", least " + String(ESP.getMinFreeHeap()) + ", psram " + String(ESP.getFreePsram()) + ", up " + String(millis()));
    } else if (name == "tap" && numbers >= 2) {
        press(a, b, numbers >= 3 ? c : PRESS_MS, numbers >= 4 ? d : ARRIVES_MS);
        answer("ok");
    } else if (name == "swipe" && numbers >= 5) {
        swipe(a, b, c, d, e);
        answer("ok");
    } else if (name == "key") {
        s_key = arguments == "left" ? BOARD_KEY_LEFT : arguments == "right" ? BOARD_KEY_RIGHT : arguments == "up" ? BOARD_KEY_UP :
                arguments == "down" ? BOARD_KEY_DOWN : arguments == "back" ? BOARD_KEY_BACK : BOARD_KEY_NONE;
        answer(s_key == BOARD_KEY_NONE ? "failed: left, right, up, down or back" : "ok");
    } else if ((name == "press" || name == "find") && arguments.length() > 0) {
        int x = 0, y = 0;
        // Font 2 is that of every button, and the home screen has font 1
        if (!findText(arguments, 2, 16, &x, &y) && !findText(arguments, 1, 8, &x, &y)) {
            return answer("failed: \"" + arguments + "\" is not on the screen");
        }
        if (name == "press") press(x, y, PRESS_MS);
        answer("ok " + String(x) + " " + String(y));
    } else if (name == "screen") {
        if (numbers >= 4) sendScreen(a, b, c, d);
        else sendScreen(0, 0, tft.width(), tft.height());
    } else if (name == "sum" && numbers >= 4) {
        sumScreen(a, b, c, d);
    } else if (name == "sound" && numbers >= 1) {
        int space = arguments.indexOf(' ');
        sendSound(constrain(a, 100, 5000), space < 0 ? "" : arguments.substring(space + 1));
    } else if (name == "volume") {
        if (numbers >= 1) AudioEngine::setUserVolume(constrain(a, 0, 100));
        answer("ok " + String(AudioEngine::getUserVolume()));
    } else if (name == "light") { // light <percent>: how bright the display is, until the next start
        setBacklightLevel(constrain(a, 0, 100));
        answer("ok");
    } else if (name == "take") { // take <bytes>: how does it behave with that much less internal memory? 0 gives it back
        static void* taken[32] = {};
        for (void*& block : taken) {
            heap_caps_free(block);
            block = nullptr;
        }
        const uint32_t kind = MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT; // all that a task can get, not only what is good for DMA
        for (void*& block : taken) { // the largest pieces first. The largest free one cannot always be had as a whole
            int size = min(a, (int)heap_caps_get_largest_free_block(kind));
            while (size > 64 && !(block = heap_caps_malloc(size, kind))) size -= size / 8;
            if (!block) break;
            a -= size;
        }
        answer(a > 0 ? "failed: there is not that much" : "ok");
    } else if (name == "back") {
        if (getBackButtonPin() < 0) return answer("failed: this board has no such button");
        // A timer lets go of it, as a finger would by itself: a page that waits for that reads no touches meanwhile
        static esp_timer_handle_t letGo = nullptr;
        esp_timer_create_args_t timer = {};
        timer.callback = [](void *) { pinMode(getBackButtonPin(), INPUT_PULLUP); };
        if (!letGo && esp_timer_create(&timer, &letGo) != ESP_OK) return answer("failed: no memory for a timer");
        esp_timer_stop(letGo);
        pinMode(getBackButtonPin(), OUTPUT_OPEN_DRAIN); // pulls it to ground, as the button does
        digitalWrite(getBackButtonPin(), LOW);
        esp_timer_start_once(letGo, (numbers >= 1 ? a : PRESS_MS) * 1000ULL);
        answer("ok");
    } else if (name == "run" && arguments.length() > 0) {
        s_appToRun = arguments;
        answer("ok");
    } else if (name == "permissions" && arguments.length() > 0) {
        storedPermissions(arguments);
    } else if (name == "receive") {
        receiveFile(arguments);
    } else if (name == "send") {
        sendFile(arguments);
    } else if (name == "check") {
        checkFile(arguments);
    } else if (name == "delete") {
        if (FileSystem::isSystemPath(arguments.c_str())) return answer("failed: a file of the system");
        const bool folder = FileSystem::isDirectory(arguments.c_str());
        const bool done = folder ? FileSystem::rmdir(arguments.c_str(), true) : FileSystem::deleteFile(arguments.c_str());
        answer(done ? "ok" : "failed: not deleted");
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
        answer("failed: info, tap <x> <y> [ms [after]], swipe <x> <y> <to x> <to y> <ms>, press <text>, find <text>, "
               "key <left|right|up|down|back>, screen [<x> <y> <w> <h>], sum <x> <y> <w> <h>, run <app folder>, "
               "back [ms], volume [0 to 100], sound <ms> [tone <frequency> <ms> | notification | <file>], "
               "permissions <package> [<name>,<name> | none], receive <path> <size>, send <path>, check <path>, delete <path>, wifi, reboot");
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
            if (line.length() > 0) {
                command(line);
                break; // the app has its turn before the next one, however fast that comes
            }
        } else if (s_line.length() < MAX_LINE) {
            s_line += character;
        }
    }
    s_busy = false;
}

bool TestConsole::getTouch(uint16_t *x, uint16_t *y) {
    // Not while the finger is on the screen: a search for a text takes longer than a tap, and more than one may look at it
    if (s_pressMs == 0 || !s_pressBegan) readCommands();
    if (s_pressMs == 0) return false;
    if (!s_pressBegan) {
        if ((int32_t)(millis() - s_pressAfter) < 0) return false;
        s_pressBegan = true; // counted from here, so that an app that rarely looks sees it too
        s_pressedAt = millis();
    }
    if (millis() - s_pressedAt >= s_pressMs) {
        s_pressMs = 0;
        return false;
    }
    const int gone = millis() - s_pressedAt;
    *x = s_pressX + (s_pressToX - s_pressX) * gone / (int)s_pressMs;
    *y = s_pressY + (s_pressToY - s_pressY) * gone / (int)s_pressMs;
    return true;
}

BoardKey TestConsole::getKey() {
    const BoardKey key = s_key;
    s_key = BOARD_KEY_NONE;
    return key;
}

void TestConsole::reportFinger(uint16_t x, uint16_t y) {
    static uint32_t lastAt = 0;
    static bool ever = false;
    const uint32_t now = millis();
    if (!ever || now - lastAt > 1000) sendLine(("[TEST] finger " + String(x) + " " + y + "\n").c_str());
    ever = true;
    lastAt = now;
}

void TestConsole::loop() {
    readCommands();
    if (s_appToRun.length() == 0) return;

    String folder = s_appToRun;
    s_appToRun = "";
    if (!folder.endsWith("/")) folder += "/";
    currentState = STATE_RUN_APP;
    tft.fillScreen(TFT_BLACK);
    tft.setTextDatum(TL_DATUM);
    for (const auto &app : IPCManager::getRegisteredApps()) {
        if (folder.startsWith(app.appPath)) IPCManager::setCurrentAppId(app.appId);
    }
    String mainFile = FileSystem::parseJsonValue(FileSystem::readTextFile((folder + "app.json").c_str()), "main");
    HarixKernel::runFile((folder + (mainFile.length() > 0 ? mainFile : String("main.js"))).c_str());
    TouchDriver::waitForRelease(); // as the home screen does: the touch that ended the app must not open another one
    sendLine("[TEST] app ended\n");
    currentState = STATE_LAUNCHER;
    lastState = -1; // it did not see the change, and would not draw the home screen again
}

#endif // KRYONOS_TEST_CONSOLE
