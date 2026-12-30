# KryonOS Architecture: Rules and Proposals

KryonOS runs on eight boards, with two app runtimes, an emulator, a 3D engine and local AI. This page has two parts:
the rules that the code follows for memory, screens, frames and files, and a list of proposals for what could come next.

Numbers were measured on an LCDwiki ES3C28P (ESP32-S3, 240x320, SPI), a Guition JC8048W550C (ESP32-S3, 800x480, RGB) and a
Guition JC4880P443C (ESP32-P4, 480x800, MIPI-DSI).

---

## Part 1: Rules the Code Follows

### 1.1 Internal memory is taken on first use and given back

The PSRAM is large, the internal memory is not, and nothing can replace it: WiFi, Bluetooth and compiled `.aot` apps only work
with internal memory. So an engine that only some apps use must not occupy any before the first call, and large blocks that do not
have to be fast belong in the PSRAM. That also goes for the blocks of a library, if it can be told where to take them:
`TLSHelper::begin()` does it for the encryption of HTTPS.

| What | Created | Removed |
| :--- | :--- | :--- |
| Emulator (`KryonEmuEngine`) | first call of an app | end of the app |
| Local AI (`AIEngine`) | first call of an app | end of the app |
| 3D engine (`Kryon3DEngine`) | first call of an app | end of the app |
| Copy of a frame, and the task that sends it (`FramePusher`) | first frame of an app | end of the app |
| Lists of the App Installer and of Manage Apps | the page is opened | another screen is shown |
| Bluetooth's event queues | Bluetooth is switched on | they stay, in the PSRAM |
| GPS task | the receiver is started | it stays |

For a new engine: write `getInstance()` so that it creates the object, add a `release()` that deletes it, and call that in
`AppResources::release()`. What clears it at the end of an app asks `isUsed()` first: otherwise it would create it there, perhaps
when no memory is left. `InInternalMemory` (`src/Kernel/Core/InternalMemory.h`) is a base class for objects that have to be fast.

Where the internal memory goes on the JC8048W550C when it starts:

| Step of `setup()` | Bytes |
| :--- | ---: |
| Display: buffers of the RGB panel | 33,428 |
| Sound: buffers of the I2S driver, and a task | 23,896 |
| File systems | 2,796 |
| List of the installed apps, about 180 bytes each | 4,604 |
| Everything else together | 1,232 |

### 1.2 An app leaves nothing behind

An app may end without cleaning up, by the back button or an error. `AppResources::release()` runs after every app of both
runtimes and switches off what it used: emulator, local AI, 3D, microphone, LED, PWM, I2C, Bluetooth, GPS. Whatever a new API can
switch on belongs there, too. The runtimes themselves only clean up what is their own.

### 1.3 One table has all screens

`src/Kernel/Screens.h` has the names of all screens, and `SCREENS` in `src/main.cpp` has a row for each of them: what draws it, what
gets touches and keys, where the back key leads, and what to call when another screen is shown. A new screen is a name and a row.

### 1.4 One place sends an app's frames

`FramePusher` sends the frames of both runtimes. If the display is slower than the memory (SPI), it copies the frame, and a task
on the other core sends the copy while the app draws the next one. If the display shows a picture from the board's own memory (RGB,
MIPI-DSI), sending is copying, and the frame goes there directly: the board's `.ini` file has `-D BOARD_FRAMEBUFFER=1`.
Then a fast copy counts: on the JC4880P443C the board's panel class turns the two bytes of two pixels at a time, and a frame needs 15 ms
instead of 27. A board without PSRAM sends its frames directly, too: a copy would take the internal memory that the app needs.

A game of the emulator draws with a task of its own, and the display library is made for one task only. So the display has a lock: the
app holds it from the first thing it draws until it waits or asks for a touch (`FramePusher::letGameDraw()`), and the game sends its
pictures in between. Whatever draws to the display itself while an app runs calls `FramePusher::wait()` first, which waits for the last
frame and takes the lock. In the runtimes `JSBindings::waitForDisplay()` does that.

### 1.5 A file is looked for once

Looking for a file takes 1 to 20 ms, the longer the more files lie beside it, while `loop()` often has nothing else to do in a pass. So
nothing that runs again and again may call `FileSystem::exists()`: a switch that is stored as a file is read once and then kept in
memory, as in `WiFiManager::isEnabled()`.

`FileSystem` asks the file system itself (`stat()`, `open()`, `readdir()`). The Arduino classes `File` and `FS` look for the same file
several times for one question. Use them for writing, and for files that are read piece by piece.

### 1.6 An app cannot stop the system

Whatever an app does wrong ends in an error that the app or its user sees, and KryonOS goes on:

- **Numbers from an app are checked before they are used.** JavaScript has no error for `1 / 0`, the engine makes 2147483647 of it, and a
  library that takes such a number for a radius does not come back for minutes. `limitCoordinates()` is for places and sizes on the
  display, `isUsablePin()` for pins, and long waits go through `waitUnlessLeft()`, so that the back button can end them.
- **A JavaScript app that only computes can be left, too.** Duktape counts its steps and asks `kryon_isAppLeft()` after every 262144 of
  them (`DUK_USE_EXEC_TIMEOUT_CHECK` in `duk_config.h`). The error that ends the app then comes again and again, so catching it does not
  help. For WebAssembly see 2.12.
- **A JavaScript app that calls itself without an end gets a `RangeError`.** Before every call within a call Duktape asks
  `kryon_isStackLow()` (`DUK_USE_NATIVE_STACK_CHECK`), and the error comes with less than 4 KB left. A function that apps can call has to
  manage with that much, so large arrays do not belong on the stack. What is missing in the engines themselves stands at that function in
  `HarixKernel.cpp`.
- **Duktape is only called inside a protected call** (`duk_pcall()`, `duk_safe_call()`). An error outside of one has no way out but the
  fatal handler, which restarts the board. Too little memory is such an error, and it can come from every function that creates something.
- **A new task may get no memory.** Its stack is internal memory in one piece, and WiFi and Bluetooth together leave little of it. So the
  answer of `xTaskCreatePinnedToCore()` or `pthread_create()` is looked at, and the user hears about it: `ErrorPage::showOutOfMemory()`, or
  an answer that the app can show, as the `false` of `KryonEmu.start()`.
- **Every page that waits for a touch asks for the back button and the keys, too**, because not every board has a touch screen. It ends with
  `TouchDriver::waitForRelease()`: the press that closed it must not end the app behind it as well. `ErrorPage::show()` is the page for
  errors in both runtimes.
- **Before the first socket comes `WiFiManager::startTcpIp()`.** A socket stops the whole system as long as WiFi was never on, and without
  memory for the task of TCP/IP it waits for ever. The function starts TCP/IP and says whether that was possible.

**Check:** a new function has to survive `Infinity`, the largest and the smallest number, an empty text, and no argument at all.

---

## Part 2: Proposals

Nothing in this part is done. Every row can be a pull request of its own, and none of them needs another one first.

| | Proposal | Gain | Size | Risk |
| :--- | :--- | :--- | :--- | :--- |
| 2.1 | Build every pull request for all boards | errors show before the merge | small | none |
| 2.2 | One file manager page, compressed | 73 KB of flash, one source | small | low |
| 2.3 | One JSON reader | names and texts with quotes work | small | low |
| 2.4 | Start sound as MP3 | 157 KB of flash on seven boards | small | low |
| 2.5 | Sound takes its memory with the first sound | 24 KB of internal memory | medium | medium |
| 2.6 | A settings page is a list of buttons | a page is written once, not twice | large | medium |
| 2.7 | One description of the API for both runtimes | the runtimes cannot differ | large | medium |
| 2.8 | Boards are asked what they can do, not what they are called | a new board needs no changes elsewhere | medium | low |
| 2.9 | A newer Arduino core for the JC4880P443C | 128 KB of internal memory, but half the speed | small | high |
| 2.10 | The home screen does not wait for WiFi | 4 to 9 s on every start with a saved network | medium | medium |
| 2.11 | The functions of the system are set up when an app uses them | apps start 0.13 s sooner, with a third less memory | medium | medium |
| 2.12 | A WebAssembly app in an endless loop can be left | no RESET for a mistake in an app | medium | medium |
| 2.13 | Five questions about what users expect | | | |

### 2.1 Build every pull request for all boards

**Now:** there are five workflows, and none of them builds a pull request. An error on a board that the author does not have shows
only when a release is made.

**Change:** a workflow with `on: pull_request` and the build step of `release.yml`: `pio run -e <board>` for each of the eight
environments. It needs no secrets and writes nothing.

**Check:** a pull request with an error in one board's code has to turn red for that board only.

### 2.2 One file manager page, compressed

**Now:** the page exists twice, as `filemanager.html` (97,575 bytes) and as text in `filemanager_html.h` (89,442 bytes). They differ in
more than a thousand lines, and only the second one is used, so a change of the first has no effect.

**Change:** keep `filemanager.html`, with the content that is used today. A script before the build compresses it into an array, and
the server sends it with `Content-Encoding: gzip`: 16,056 bytes. Every browser can read that. The login page and the browser app can
follow in the same way.

**Check:** the page looks and works as before; the image gets 73 KB smaller, and the page loads faster.

### 2.3 One JSON reader

**Now:** ArduinoJson reads JSON in 46 places. In 29 others, in the App Installer, the App Store, the home screen and the settings,
`FileSystem::parseJsonValue()` searches the text for `"name"` and takes what follows. It finds the first `"name"` anywhere, also
one inside another object or inside a text, and a value ends at the first quote: `"The \"best\" clock"` becomes `The \`.

**Change:** read `app.json` once with ArduinoJson into a small structure (name, version, author, icon, permissions), and let these four
files use it. That also saves reading the same file several times.

**Check:** an app whose name has quotes in it, and one whose `app.json` has an object with a `name` before its own.

### 2.4 The start sound as MP3

**Now:** the start sound is 3.75 seconds of WAV with 180,204 bytes, the charger's sound has 26,660. That is more than the whole
file manager page twice.

**Change:** both as MP3 with 48 kbit/s: 23,132 and 3,980 bytes. The decoder (minimp3) is in the firmware already.

**Check:** both sounds on a board with a speaker; the time from power-on to the first sound.

### 2.5 Sound takes its memory with the first sound

**Now:** the buffers of the I2S driver and the task that fills them take 24 KB of internal memory on every start, with the volume at
zero as well.

**Change:** set the driver up with the first sound and take it down some seconds after the last one.

**Risk:** the buffers have to be in one piece. When the memory is full of holes the sound stays away, so this needs a test with
WiFi, Bluetooth and a compiled app at the same time. Some amplifiers click when the clock stops.

### 2.6 A settings page is a list of buttons

**Now:** 21 functions draw the settings (2,520 lines) and 18 others find out what was touched (1,384 lines). Both compute where the
buttons are, each for itself, with separate cases for low screens. When only one of them is changed, a button no longer reacts where
it is drawn. Most pages take no key but "back", so a board without a touch screen (M5Stack Cardputer) cannot even join a network.

**Change:** a page is a list, and two functions are enough for all pages:

```cpp
static const Button CONNECTIONS[] = {
    {"WiFi Settings", wifiStatus,      STATE_SETTINGS_WIFI},
    {"Bluetooth",     bluetoothStatus, STATE_SETTINGS_BLUETOOTH},
    {"GPS",           gpsStatus,       STATE_SETTINGS_GPS},
};
```

The arrows and Enter can then work on every page at once.

Page after page, beginning with the simple ones. The page "Display, Sound" already uses one function for both (`forDisplayButtons`).

**Check:** pictures of every page before and after, on a low, a tall and a wide screen.

### 2.7 One description of the API for both runtimes

**Now:** JavaScript has 293 functions, registered in 546 places of `JSBindings.cpp`, and WebAssembly has 336 in `kryon-bindings`. Most of
them do the same, but each is written, checked and documented twice, and they had drifted apart: an app's Bluetooth was switched off
after it in one runtime only, notifications hid what an app had drawn in one runtime only, and frames were sent in two ways.

**Change:** first move the work out of the bindings into the engines, so that a binding only converts its arguments. Then describe the
functions in one file (name, arguments, result, permission) and generate both bindings, `sdk/kryon_wasm.h` and the tables of the
API guide from it.

**Check:** both runtimes with the same test app, function by function.

### 2.8 Ask what a board can do, not what it is called

**Now:** outside `src/Hal/Boards`, 27 conditions ask for the T-Deck by its name, eleven of them for the microphone alone. A new board with
the same microphone chip has to be added to each of them.

**Change:** a board names its parts in its `.ini` file (`-D BOARD_MICROPHONE_ES7210=1`), as it does for the SD card and the sound today,
and the code asks for the part. The updater can get the board's name from there as well, in place of the list in `OTAManager.cpp`.

**Check:** the image of every board has to be the same, byte for byte, before and after.

### 2.9 A newer Arduino core for the JC4880P443C: not yet

**Now:** the board uses core 3.3.11. Its board layer repairs what was wrong around the ESP32-C6, which has the board's WiFi and Bluetooth:
the memory that the driver takes and forgets, and a first attempt to join a network that failed (see "THE LINK TO THE ESP32-C6" and
"JOINING A WI-FI NETWORK" there).

**With core 3.3.13** the driver is repaired, and 128 KB more internal memory are free. But the memory comes from the processor's cache, of
which this core uses only half: KryonBench 3D falls from 164,000 to 79,000. It also needs PlatformIO 6.2.0 or newer.

**Change:** try each new core with KryonBench, and switch when the cache has its full size again, or when a build of our own can set it
(`CONFIG_CACHE_L2_CACHE_256KB`).

### 2.10 The home screen does not wait for WiFi

**Now:** with a saved network, the start looks for it, joins it and asks for updates, one after the other, and only then draws the home
screen:

| | ES3C28P | JC8048W550C | JC4880P443C |
| :--- | ---: | ---: | ---: |
| Start without a saved network | 4.4 s | 2.9 s | 3.1 s |
| Start with a saved network | 9.6 s | 6.6 s | 12.4 s |
| of that: looking for networks | 2.9 s | 2.9 s | 5.2 s |
| joining, and the check for internet access | 2.0 s | 0.6 s | 4.1 s |

Away from home it looks for the network in vain, and in a network without internet access the check takes up to 5 s more. In the settings,
joining a network holds everything up as well.

**Change:** a task of its own looks for the network, joins it and asks for updates, while the home screen is already there. When it is done,
the symbol in the top bar changes, and an update is offered on the home screen. `WiFiManager` then is used by two tasks, so its functions need
a lock, and the settings show "Connecting..." for as long as it takes. On the JC4880P443C, Bluetooth has to wait for the same task,
because both use the link to the ESP32-C6.

**Check:** a start with the network, without it, and with a network that has no internet access; the settings opened while it is
joining; and an app that needs the network as the first thing after the start. Until now the network was always there before an app.

### 2.11 The functions of the system are set up when an app uses them

**Now:** every JavaScript app starts with all functions of the system, whether it uses them or not. On the JC8048W550C:

| | Bytes | ms |
| :--- | ---: | ---: |
| Duktape and its own objects | 65,864 | 22 |
| `System`, `FS`, `Net` and the others up to Bluetooth | 44,304 | 13 |
| `Bluetooth`, with a script that is compiled at every start | 56,004 | 127 |
| PWM, I2C, GPS and the rest | 19,736 | 6 |
| Local AI | 3,460 | 1 |
| Emulator | 16,432 | 4 |

Together that is 205,800 bytes in 3,573 pieces. A board without PSRAM has less, so its JavaScript apps end with a message.

**Change:** `Bluetooth`, `LocalAI` and `System.emu` begin as a property with a getter. Its first use creates the object and puts it in the
place of the getter. An app that uses none of the three saves 75,896 bytes and 133 ms, and sees no difference. For a board without PSRAM
this is only a first step: the rest still needs 130 KB.

**Check:** the API test, and a list of all names before and after.

### 2.12 A WebAssembly app in an endless loop can be left

**Now:** a WebAssembly app ends when it calls `kryon_shouldExit()` and does what the answer says. One that never calls it needs RESET.

**Change:** WAMR's interpreter can count its steps (`WASM_ENABLE_INSTRUCTION_METERING`), but at the limit it ends the app, so
`CHECK_INSTRUCTION_LIMIT()` has to ask `kryon_isAppLeft()` instead, as Duktape does. The app gets some seconds to end by itself, because it
may have something to store.

**Risk:** counting costs time, and nobody has measured how much. Compiled `.aot` apps do not count, so they still need RESET.

**Check:** KryonBench before and after, and `while (1);` in a `.wasm`.

### 2.13 Five questions about what users expect

1. **One second for a serial monitor.** `setup()` begins with `delay(1000)`, so that a serial monitor does not miss the first lines. Everybody
   waits for that at every start: it is a quarter to a third of the time until the home screen. Should only builds for developers have it?
2. **Sound after an app.** When a WebAssembly app ends, its sound stops. When a JavaScript app ends, the sound goes on to its end.
   Should music go on in the background, or stop in both cases?
3. **Bluetooth after an app.** It is switched off after every app and stored as "off", even if the user had switched it on in the settings.
   Should it go back to what it was before the app?
4. **The display is off.** `loop()` still looks for touches a hundred times a second with the processor at full speed. A board with a
   battery could run at a lower clock meanwhile. Nobody has measured yet how much that saves.
5. **A board that hangs.** The code calls `esp_task_wdt_reset()` in about 50 places, but no task is watched, so these calls do nothing (on the
   JC4880P443C each of them writes an error to the serial port). Should a board that hangs restart by itself? Then `loop()` has to be
   added with `esp_task_wdt_add()`, and the time limit has to be longer than its longest wait. If not, the calls can go.
