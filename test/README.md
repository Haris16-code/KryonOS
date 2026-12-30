### Experimental Test Applications & 3D Demos

This directory contains test applications and experimental 3D games built for internal testing and hardware validation. You are welcome to run and explore them!

These applications utilize the **KryonOS API Level 4** and require **KryonOS v4.0.0** or later.

> **Please Note:** These apps are experimental internal test builds and may be unstable, contain bugs, or undergo breaking changes across revisions.

### Testing a board

`tools/board_test.py` runs the test applications on a connected board and says what passed. It needs nobody at the board: it starts the applications, answers their permission requests by pressing the button on the screen, and reads the screen back.

1. Build and write an image with the test console. Any environment will do:

   ```bash
   PLATFORMIO_BUILD_FLAGS="-D KRYONOS_TEST_CONSOLE=1" pio run -e lilygo-t-deck -t upload
   ```

   In PowerShell, set `$env:PLATFORMIO_BUILD_FLAGS="-D KRYONOS_TEST_CONSOLE=1"` first and clear it afterwards.

2. Run the tests. The first run copies the applications to the internal storage.

   ```bash
   pip install pyserial
   python tools/board_test.py --port COM5
   python tools/board_test.py --port /dev/ttyACM0 --save results images screens
   ```

| Suite | What it checks |
|---|---|
| `screens` | Every page of the settings opens, and the BACK button that is drawn on it leads back. On boards with a back button, that button does too, and it ends a JavaScript and a WebAssembly application. |
| `home` | The pages of the home screen are turned by the arrows, by a finger and by keys. Each is another one and looks as before when it comes back, a page that a finger stops goes on, and the frame of the keys leaves nothing behind. Small apps fill three pages for it and are deleted afterwards. |
| `keys` | The back key leads from each page of the settings where the BACK button on it leads, and out of the help. The back button closes the list of networks. |
| `images` | PNG, BMP and JPEG pictures of many kinds and widths are compared pixel by pixel with the same pattern drawn by `fillRect()`: also cut off at the edge of the screen, in a sprite, and with files that are missing or broken. |
| `installer` | The App Installer replaces an application and a single file from the SD card, an application that is installed again from its own folder stays, its questions can be answered by key, and Help is left with its BACK button. Only with an SD card, of which it uses the folder `board_test` and deletes it afterwards. |
| `api` | `com.kryonos.apitest` reports no failure. With an SD card it also writes, reads and deletes a file on it. |
| `notifications` | `com.kryonos.notificationtest` draws in every way an application can, in both runtimes: a notification looks the same over each picture, and the picture is as before when it is gone. |
| `crypto` | SHA-256 runs, and text comes back unchanged from AES-256-CBC. |
| `permissions` | "Deny", "Allow Once" and "Always Allow" do what they say, and nothing that was allowed before is lost. |
| `sound` | A tone, a WAV and an MP3 file come out at the right pitch and to their end, and so does the sound of a notification. Only on boards with an ES8311 codec, which sends back what it plays; no speaker is needed. It also says how much of a tone the microphone hears. |
| `volume` | Half of the volume in the settings is a quarter of the level, it is kept over a restart, and "Off" is silent. The level is measured on boards with an ES8311 codec. |
| `microphone` | `com.kryonos.microphonetest` records a tone that the board plays; the file has the right length and header, and after "Deny" nothing can be heard or recorded. Only on boards with a microphone. How much of the tone is heard depends on the speaker and is only reported. |
| `benchmark` | Reports the scores of KryonBench 3D. |
| `emulator` | `com.kryonos.emulatortest` writes a tiny Game Boy program and runs it in full screen: 55 to 61 pictures in a second, also while the application draws over it, its tone of 1000 Hz reaches the codec, and a tone after it has the right pitch. |
| `frames` | `com.kryonos.frametest` sends whole frames as fast as it can, in both runtimes: how many in a second is reported, and what is drawn right after a frame must not be hidden by it. |
| `leftovers` | An application switches Bluetooth and a PWM output on, creates a texture and ends: all of it is off and its memory free again. So is the memory of a 3D picture after the back button. |
| `bluetooth` | Bluetooth is switched on and off in the settings four times and gives its memory back each time. Without enough memory it stays off, and it can be switched on when the memory is there again. |
| `webassembly` | KryonBench 3D runs to its end as `.wasm` and as `.aot`. Where the compiled one is for another processor, or needs more fast memory than the board has free, the `.wasm` beside it runs. |
| `mistakes` | `com.kryonos.mistaketest` does what goes wrong in applications: absurd numbers in every drawing function, pins that do not exist or belong to the memory, calls within calls without an end, waits and loops that never end, more memory than there is, sockets before WiFi was ever on. The system goes on after each of them. A WebAssembly application and a game are started while nearly no internal memory is free, and both have to say so. The back button closes the file dialog, the keyboard and a permission request, and not the application behind them. |

Keep your fingers off the screen meanwhile: the board also reacts to them. The tool prints a note when it sees one.

With `--save`, every compared picture is kept, the one on the screen above the expected one. `com.kryonos.imagetest` also works without a computer: the two rows on each of its pages must look the same.

`com.kryonos.ledtest` shows the colours of the RGB LED on boards that have one. No suite can see the LED, so compare it with the framed square on the screen.

> **Never release an image with the test console.** Whoever is connected to the serial port can then operate the device and allow what an application asks for. Without the build flag it is not in the image.

To add a picture, add it to `tools/make_test_pictures.py` and to the list of pages in `com.kryonos.imagetest/main.js`. To add a test for a system screen, use `press`: it looks for a text on the screen and presses it where it is drawn, so it works on every screen size and also finds buttons that react in the wrong place.
