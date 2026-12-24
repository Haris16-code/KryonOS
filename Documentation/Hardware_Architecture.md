# KryonOS Hardware Architecture & Multi-Board HAL

KryonOS features a modular **Hardware Abstraction Layer (HAL)** designed to run seamlessly across various ESP32 and ESP32-S3 hardware devices.

All board-specific pinouts, bus initializations, display controllers, and input mechanisms are encapsulated inside `src/Hal/Boards/`.

---

## 1. Supported Board Targets

| Board Target | Environment Name | MCU | Flash / PSRAM | Display | Input Device | Storage |
| :--- | :--- | :--- | :--- | :--- | :--- | :--- |
| **ESP32-S3 DevKitC-1 N16R8** *(Default)* | `esp32-s3-devkitc-1-n16r8` | ESP32-S3 | 16MB / 8MB OPI | ILI9341 240x320 SPI | XPT2046 Touch | SPI SD Card |
| **M5Stack Cardputer v1.1 (Experimental)** | `m5stack-cardputer` | ESP32-S3 (Stamp-S3) | 8MB / None | ST7789V2 240x135 SPI | 56-Key Matrix Keyboard | SPI SD Card |
| **LilyGO T-HMI (Experimental)** | `lilygo-t-hmi` | ESP32-S3 | 16MB / 8MB OPI | ST7789 240x320 8-bit Parallel | XPT2046 Touch | SD_MMC (1-bit) |
| **LCDwiki ES3C28P (Experimental)** *(ESP32-S3 CYD)* | `lcdwiki-es3c28p` | ESP32-S3 | 16MB / 8MB OPI | ILI9341 240x320 SPI | FT6336 Capacitive Touch | SPI SD Card |
| **Guition JC8048W550C (Experimental)** *(5.0")* | `guition-jc8048w550c` | ESP32-S3 | 16MB / 8MB OPI | 800x480 RGB Parallel | GT911 Capacitive Touch | SPI SD Card |
| **Guition JC4880P443C (Experimental)** *(4.3")* | `guition-jc4880p443c` | ESP32-P4 | 16MB / 32MB | ST7701S 480x800 MIPI-DSI | GT911 Capacitive Touch | SD_MMC (4-bit) |
| **ESP32-CYD-28 (Experimental)** *(Cheap Yellow Display)* | `esp32-cyd-28` | ESP32 | 4MB / None | ILI9341 240x320 SPI | XPT2046 Touch | SPI SD Card |
| **ESP32 DevKit v1** | `esp32doit-devkit-v1` | ESP32 | 4MB / None | ILI9341 240x320 SPI | XPT2046 Touch | SPI SD Card |

### Speaker and battery sockets

These boards have a speaker amplifier. The speaker plugs into a 2-pin MX1.25 socket, and so does the battery:

| Board Target | Sound | Speaker | Battery | Microphone |
| :--- | :--- | :--- | :--- | :--- |
| **LCDwiki ES3C28P** | ES8311 codec | JP3 | JP1 | on the board |
| **Guition JC8048W550C** | I2S amplifier | P6 | P7 | none |
| **Guition JC4880P443C** | ES8311 codec | CN1 (SPEAK) | CN4 (BAT) | on the board |

> **The two sockets are identical and the print beside them is small.** A speaker in the battery socket gets the
> charger's voltage: it whistles without end, stays silent when something plays, and can be damaged.

The Guition JC8048W550C charges a battery and runs from it, but cannot measure it as it is sold: the link R31 is empty.
With a drop of solder across it the system shows the voltage after the next start. A charger is then shown only when
the battery is nearly full, and an empty socket looks like a battery. While a sound plays, the voltage is not measured.

---

## 2. Directory Structure

```
src/Hal/Boards/
├── Board.h                             <-- Central HAL interface
├── board_configs/                      <-- PlatformIO environment snippets
│   ├── cardputer.ini
│   ├── cyd.ini
│   ├── es3c28p.ini
│   ├── jc8048w550c.ini
│   ├── jc4880p443c.ini
│   └── t_hmi.ini
├── cardputer/                          <-- M5Stack Cardputer driver implementation
│   ├── BoardConfig.h
│   ├── BoardConfig.cpp
│   └── partitions_cardputer.csv
├── cyd/                                <-- ESP32-CYD-28 driver implementation
│   ├── BoardConfig.h
│   └── BoardConfig.cpp
├── es3c28p/                            <-- LCDwiki ES3C28P driver implementation
│   ├── BoardConfig.h
│   └── BoardConfig.cpp
├── jc8048w550c/                        <-- Guition JC8048W550C driver implementation
│   ├── BoardConfig.h
│   ├── BoardConfig.cpp
│   ├── BufferedRgbBus.h
│   ├── BufferedRgbBus.cpp
│   └── Panel.h
├── jc4880p443c/                        <-- Guition JC4880P443C driver implementation
│   ├── BoardConfig.h
│   ├── BoardConfig.cpp
│   └── Panel.h
├── t_hmi/                              <-- LilyGO T-HMI driver implementation
│   ├── BoardConfig.h
│   └── BoardConfig.cpp
└── esp32s3/                            <-- ESP32-S3 DevKitC-1 reference implementation
    ├── BoardConfig.h
    └── BoardConfig.cpp
```

---

## 3. Input Abstraction Model

KryonOS abstracts input across touch-driven devices and keyboard-driven devices:

```cpp
#include "Hal/Boards/Board.h"

// Capability queries
if (hasTouch()) {
    uint16_t x, y;
    if (getTouch(&x, &y)) {
        // Handle touch interaction
    }
}

if (hasKeyboard()) {
    BoardKey key = getKeyInput();
    if (key != BOARD_KEY_NONE) {
        char ch = keyToChar(key);
        // Handle physical keypress or navigation arrow
    }
}
```

### Cardputer Keyboard Modifier Layers:
- **`Fn` + `;` / `.` / `,` / `/`**: Arrow Up / Down / Left / Right
- **`Fn` + `` ` ``**: Real `ESC`
- **`Fn` + `Backspace`**: Real `DELETE`
- **`Shift`**: Toggles uppercase / special punctuation symbols

---

## 4. How to Build for Different Boards

### Build Default ESP32-S3 DevKitC-1:
```powershell
pio run -e esp32-s3-devkitc-1-n16r8
```

### Build for M5Stack Cardputer:
```powershell
pio run -e m5stack-cardputer
```

### Build for LilyGO T-HMI:
```powershell
pio run -e lilygo-t-hmi
```

### Build for LCDwiki ES3C28P (ESP32-S3 CYD):
```powershell
pio run -e lcdwiki-es3c28p
```

### Build for Guition JC8048W550C:
```powershell
pio run -e guition-jc8048w550c
```

### Build for Guition JC4880P443C:
```powershell
pio run -e guition-jc4880p443c
```

### Build for ESP32-CYD-28:
```powershell
pio run -e esp32-cyd-28
```
