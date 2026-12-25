<div align="center">

<h1>KryonOS</h1>

<p>
  <strong>A multi-runtime GUI OS for ESP32</strong>
</p>

<p>
  An open-source multi-runtime GUI operating system and app platform (WAMR WebAssembly &amp; JavaScript) for ESP32 and ESP32-S3, with graphics, hardware APIs, file management, an App Store, and cloud services.
</p>

<p align="center">
  <a href="https://github.com/Haris16-code/KryonOS/releases"><img src="https://img.shields.io/github/v/release/Haris16-code/KryonOS?style=for-the-badge&logo=github" alt="Latest Release" /></a>
  <a href="https://github.com/Haris16-code/KryonOS/stargazers"><img src="https://img.shields.io/github/stars/Haris16-code/KryonOS?style=for-the-badge&logo=github" alt="GitHub Stars" /></a>
  <a href="https://github.com/Haris16-code/KryonOS/blob/main/LICENSE"><img src="https://img.shields.io/badge/license-GPL--3.0-blue?style=for-the-badge" alt="GPL-3.0 license" /></a>
</p>

<p>
  <a href="https://github.com/Haris16-code/KryonOS/wiki">Documentation</a>
  •
  <a href="https://github.com/Haris16-code/KryonOS/releases">Releases</a>
  •
  <a href="https://github.com/Haris16-code/KryonOS/discussions">Discussions</a>
  •
  <a href="https://github.com/Haris16-code/KryonOS/issues">Issues</a>
</p>

---

<div align="center">

### Web Flasher

Flash KryonOS directly to your supported ESP32 device from your browser. No manual firmware downloading or flashing tools required.

<a href="https://kryonos.harislab.tech/flasher">
  <img src="https://img.shields.io/badge/Open-Web%20Flasher-0284C7?style=for-the-badge&logo=googlechrome&logoColor=white" alt="Open KryonOS Web Flasher">
</a>

</div>

---

<p>
  <strong>Support KryonOS Hardware Development</strong>
</p>

<p>
  Help support KryonOS development by contributing toward the hardware, boards, and resources needed for development, testing, and official board support.
</p>
<p>
  <a href="https://patreon.com/KryonOS">
    <img src="https://img.shields.io/badge/Raised-$0-22c55e?style=for-the-badge&logo=cashapp&logoColor=white" alt="Raised $0" />
  </a>
  <a href="https://patreon.com/KryonOS">
    <img src="https://img.shields.io/badge/Goal-$100-0284c7?style=for-the-badge&logo=target&logoColor=white" alt="Funding Goal $100" />
  </a>
  <a href="https://patreon.com/KryonOS">
    <img src="https://img.shields.io/badge/Progress-0%25-ea580c?style=for-the-badge" alt="Funding Progress 0%" />
  </a>
</p>
  <a href="https://www.patreon.com/cw/KryonOS/membership"><img src="https://img.shields.io/badge/Support_KryonOS-ea580c?style=for-the-badge&logo=heart&logoColor=white" alt="Support KryonOS Development" /></a>
<p>
  <a href="https://patreon.com/KryonOS">
    <img src=".github/funding/progress.svg" width="400" height="28" alt="Funding Progress 0%" />
  </a>
</p>
<p>
 <sub> Funds will help support KryonOS development and testing, including acquiring
  development boards and hardware needed for new features, compatibility, and official board support.</sub>
</p>
</div>
<hr>
<p>KryonOS is an <strong>open-source</strong>, lightweight, high-performance <strong>multi-runtime GUI Operating System (WAMR WebAssembly &amp; JavaScript)</strong> designed specifically for the ESP32 and ESP32-S3 microcontrollers. It provides a complete desktop-like experience on embedded devices, featuring WAMR for running standalone WebAssembly apps (<code>.wasm</code> / <code>.aot</code>) written in C, C++, Rust, and other languages, an integrated JS engine (Duktape) for JavaScript applications, the KryonEMU emulation engine, double-buffered graphics for smooth 2D/3D rendering, customizable Home Launchers, a built-in lightweight Web Browser, KryonCloud services, on-device AI streaming, a unified App Store, file management, and direct hardware API access.</p>


<table align="center">
  <thead>
    <tr>
      <th align="center">LilyGO T-Deck Plus<br><sub>Tested, Verified, and Stable</sub></th>
      <th align="center">Multiple Devices Running KryonOS</th>
      <th align="center">M5Stack Cardputer v1.1<br><sub>Experimental</sub></th>
      <th align="center">LilyGO T-HMI<br><sub>Experimental</sub></th>
    </tr>
  </thead>
  <tbody>
    <tr>
      <td align="center">
        <img src="Documentation/assets/imgs/t-deck-plus.jpg" width="260" alt="LilyGO T-Deck Plus">
      </td>
      <td align="center">
        <img src="Documentation/assets/imgs/Devices.jpg" width="190" alt="Multiple devices running KryonOS">
      </td>
      <td align="center">
        <img src="Documentation/assets/imgs/Cardputer-V1.1.jpg" width="190" alt="M5Stack Cardputer v1.1">
      </td>
      <td align="center">
        <img src="Documentation/assets/imgs/Lilygo-T-HMI.jpg" width="190" alt="LilyGO T-HMI">
      </td>
    </tr>
  </tbody>
</table>

<p align="center"><sub>Screenshots read from the boards</sub></p>
<table align="center">
  <tbody>
    <tr>
      <th align="center">LCDwiki ES3C28P<br><sub>240x320, Experimental</sub></th>
      <td align="center"><img src="Documentation/assets/imgs/screenshots/es3c28p_home.png" width="120" alt="LCDwiki ES3C28P: home screen"></td>
      <td align="center"><img src="Documentation/assets/imgs/screenshots/es3c28p_settings.png" width="120" alt="LCDwiki ES3C28P: settings"></td>
      <td align="center"><img src="Documentation/assets/imgs/screenshots/es3c28p_benchmark.png" width="120" alt="LCDwiki ES3C28P: KryonBench 3D"></td>
      <td align="center"><img src="Documentation/assets/imgs/screenshots/es3c28p_permission.png" width="120" alt="LCDwiki ES3C28P: Voice Recorder asks for the microphone"></td>
    </tr>
    <tr>
      <th align="center">Guition JC8048W550C<br><sub>800x480, Experimental</sub></th>
      <td align="center"><img src="Documentation/assets/imgs/screenshots/jc8048w550c_home.png" width="190" alt="Guition JC8048W550C: home screen"></td>
      <td align="center"><img src="Documentation/assets/imgs/screenshots/jc8048w550c_settings.png" width="190" alt="Guition JC8048W550C: settings"></td>
      <td align="center"><img src="Documentation/assets/imgs/screenshots/jc8048w550c_benchmark.png" width="190" alt="Guition JC8048W550C: KryonBench 3D"></td>
      <td align="center"><img src="Documentation/assets/imgs/screenshots/jc8048w550c_piano.png" width="190" alt="Guition JC8048W550C: Concert Grand Piano"></td>
    </tr>
    <tr>
      <th align="center">Guition JC4880P443C<br><sub>480x800, Experimental</sub></th>
      <td align="center"><img src="Documentation/assets/imgs/screenshots/jc4880p443c_home.png" width="120" alt="Guition JC4880P443C: home screen"></td>
      <td align="center"><img src="Documentation/assets/imgs/screenshots/jc4880p443c_settings.png" width="120" alt="Guition JC4880P443C: settings"></td>
      <td align="center"><img src="Documentation/assets/imgs/screenshots/jc4880p443c_benchmark.png" width="120" alt="Guition JC4880P443C: KryonBench 3D"></td>
      <td align="center"><img src="Documentation/assets/imgs/screenshots/jc4880p443c_piano.png" width="120" alt="Guition JC4880P443C: Concert Grand Piano"></td>
    </tr>
  </tbody>
</table>


<hr>
<h2>Features</h2>

<ul>
  <li><strong>WAMR App Runtime (WebAssembly Micro Runtime):</strong> Develop and run high-performance standalone applications built in <strong>C, C++, Rust, Zig, AssemblyScript</strong>, and other WebAssembly-supported languages, supporting both Fast Interpreter (<code>.wasm</code>) and Xtensa AOT (<code>.aot</code>) modules.</li>
  <li><strong>JavaScript App Runtime (API Level 4):</strong> Execute interactive, standalone JavaScript applications natively on ESP32 using the optimized Duktape ECMAScript engine, with expanded hardware integration and new JavaScript APIs.</li>
  <li><strong>KryonEMU Engine:</strong> Built-in multi-system emulation engine supporting <strong>Game Boy (DMG/CGB)</strong> and native <strong>J2ME (CLDC 1.1 / MIDP 2.0)</strong> games and applications.</li>
  <li><strong>Custom UI Home Launcher:</strong> Redesigned AndroidGrid Home Launcher featuring smooth page scrolling, <code>64×64</code> Raw RGB565 icons, and support for custom <code>.wasm</code> Home Launchers via the Launcher Role API.</li>
  <li><strong>Built-in Lightweight Web Browser:</strong> Core WAMR-powered web browser with SD Card / LittleFS data storage, FrogFind search, and proxy support.</li>

  <li><strong>LilyGO T-Deck Plus Support:</strong> Dedicated hardware profile with support for the ST7789 display, GT911 touch controller, physical keyboard, trackball, MicroSD card, battery monitoring, and peripheral power management.</li>

  <li><strong>On-Device AI Image Generation Engine:</strong> Generate images directly on supported ESP32-S3 devices using the integrated 4.0-million-parameter DCGAN-96 neural image generation model.</li>

  <li><strong>Complete Bluetooth Subsystem:</strong> Comprehensive Bluetooth support with JavaScript APIs for BLE scanning, GATT client and server operations, advertising, and BLE HID keyboard functionality.</li>

  <li><strong>Global GPS Subsystem:</strong> Integrated GPS functionality with JavaScript APIs, location tracking, GPS settings, geodesy calculations, and automatic time synchronization.</li>

  <li><strong>Native Audio Engine:</strong> Built-in MP3 audio playback engine, WAV support, and expanded JavaScript audio APIs for audio-enabled applications and hardware.</li>

  <li><strong>Advanced Image Rendering:</strong> Native PNG, JPEG, and BMP image decoding and rendering, enabling image-based applications, viewers, and graphical interfaces.</li>

  <li><strong>SD Card &amp; KryonCloud Backup &amp; Restore:</strong> Complete internal storage backup and restoration with AES-256-CBC encryption, HMAC-SHA256 integrity verification, 4-tier smart staging (SD Card, PSRAM, LittleFS, or direct cloud streaming), and KryonCloud backup sync.</li>

  <li><strong>Expanded Hardware JavaScript APIs:</strong> Dedicated JavaScript interfaces for Trackball, Keyboard, Speaker, and Device functionality, enabling applications to interact directly with supported hardware.</li>

  <li><strong>Advanced Filesystem APIs:</strong> Expanded JavaScript file management with binary and chunk-based reading, binary writing, file copying, file statistics, directory removal, and SD card mount detection.</li>

  <li><strong>Responsive Display Framework:</strong> Improved UI architecture with responsive layouts and support for both portrait and landscape display orientations.</li>

  <li><strong>KryonCloud Services &amp; On-Device AI Integration:</strong> Cloud-connected AI capabilities through <code>Kryon.ai</code> and <code>System.ai</code>, including real-time token streaming (<code>SSE</code>), structured JSON extraction, and vision processing.</li>

  <li><strong>KryonBeam Mesh Messenger:</strong> Hardware-to-hardware communication across paired devices with broadcast and direct messaging channels.</li>

  <li><strong>Kryon3D Graphics Rasterizer:</strong> Native 3D graphics functionality through <code>Kryon3D</code> and <code>System.graphics3d</code>, supporting wireframes, solid shaded polygon meshes, camera controls, lighting vectors, and distance fog.</li>

  <li><strong>FastMath Acceleration Engine:</strong> Optimized mathematical operations through <code>FastMath</code> and <code>System.math</code>, including FPU-accelerated trigonometry, pre-computed 360-degree lookup tables, and hardware True Random Number Generation (<code>TRNG</code>).</li>

  <li><strong>Anti-Rollback Wireless OTA Updater:</strong> Secure firmware updates with manifest resolution, streaming 4KB chunk flashing, integrity verification, and automatic bootloader rollback recovery.</li>

  <li><strong>Rich UI &amp; Graphics Framework:</strong> Built-in graphics library with double-buffering, mini-sprite support, and improved rendering performance for responsive, flicker-free interfaces.</li>

  <li><strong>Kryon Store (Unified WAMR &amp; JS Marketplace):</strong> Browse, download, install, and batch-update WAMR (<code>.wasm</code>/<code>.aot</code>) and JavaScript applications dynamically over Wi-Fi, with Smart Storage management (LFS/SD auto-routing) and package integrity verification.</li>
  <li><strong>KryonCloud (KryonAI, KryonBeam &amp; KryonDrive):</strong> Redesigned cloud suite with clean AI chat streaming, bubble-style KryonBeam messaging, and KryonDrive file management with File Picker uploads.</li>
  <li><strong>Upgraded On-Screen Keyboard:</strong> Smooth multi-screen text input with horizontal cursor scrolling and full touch-based cursor control.</li>

  <li><strong>File Management &amp; Multi-Bus Storage:</strong> Integrated file explorer and text editor with LittleFS internal storage and external MicroSD/SD_MMC support.</li>

  <li><strong>Hardware-Backed Security Architecture:</strong> Silicon-based cryptographic support, encrypted credential storage, TLS certificate verification, JavaScript runtime sandboxing, application permissions management, and authenticated Web Management.</li>

  <li><strong>Expanded System Applications &amp; Diagnostics:</strong> New built-in applications, development examples, and diagnostic utilities for Bluetooth, GPS, audio, images, filesystems, T-Deck Plus hardware, and JavaScript APIs.</li>
</ul>

<hr>

<h2>Supported Hardware</h2>

<table border="1" cellpadding="6" cellspacing="0">
  <thead>
    <tr>
      <th>Hardware Target</th>
      <th>Status</th>
      <th>Microcontroller</th>
      <th>Flash &amp; PSRAM</th>
      <th>Display Driver</th>
      <th>Input Mechanism</th>
    </tr>
  </thead>
  <tbody>
<tr>
  <td><strong>T-Deck Plus</strong></td>
  <td><strong>Default / Stable</strong></td>
  <td>ESP32-S3</td>
  <td>16MB Flash, 8MB Octal PSRAM</td>
  <td>ST7789 320x240 SPI</td>
  <td>Trackball Input, Goodix GT911 Touch</td>
</tr>
    <tr>
      <td><strong>ESP32-S3 DevKitC-1</strong></td>
      <td><strong>Stable</strong></td>
      <td>ESP32-S3</td>
      <td>16MB Flash, 8MB Octal PSRAM</td>
      <td>ILI9341 240x320 SPI</td>
      <td>XPT2046 Touch</td>
    </tr>
    <tr>
      <td><strong>M5Stack Cardputer v1.1</strong></td>
      <td><em>Experimental</em></td>
      <td>ESP32-S3 (Stamp-S3)</td>
      <td>8MB Flash (Dual OTA)</td>
      <td>ST7789V2 240x135 SPI</td>
      <td>56-Key Physical Matrix Keyboard</td>
    </tr>
    <tr>
      <td><strong>LilyGO T-HMI</strong></td>
      <td><em>Experimental</em></td>
      <td>ESP32-S3</td>
      <td>16MB Flash, 8MB Octal PSRAM</td>
      <td>ST7789 240x320 8-Bit Parallel</td>
      <td>XPT2046 Touch &amp; SD_MMC</td>
    </tr>
    <tr>
      <td><strong>LCDwiki ES3C28P</strong></td>
      <td><em>Experimental</em></td>
      <td>ESP32-S3</td>
      <td>16MB Flash, 8MB Octal PSRAM</td>
      <td>ILI9341 240x320 SPI</td>
      <td>FT6336 Capacitive Touch</td>
    </tr>
    <tr>
      <td><strong>Guition JC8048W550C</strong></td>
      <td><em>Experimental</em></td>
      <td>ESP32-S3</td>
      <td>16MB Flash, 8MB Octal PSRAM</td>
      <td>800x480 16-Bit RGB Parallel</td>
      <td>GT911 Capacitive Touch</td>
    </tr>
    <tr>
      <td><strong>Guition JC4880P443C</strong></td>
      <td><em>Experimental</em></td>
      <td>ESP32-P4</td>
      <td>16MB Flash, 32MB PSRAM, ESP32-C6 for Wi-Fi</td>
      <td>ST7701S 480x800 MIPI-DSI</td>
      <td>GT911 Capacitive Touch</td>
    </tr>
  </tbody>
</table>

<p><strong>Note on Experimental Boards (M5Stack Cardputer, LilyGO T-HMI):</strong> Target boards marked as <em>Experimental</em> are implemented at the driver and HAL level but currently lack hands-on physical verification due to unavailable test hardware. If you test or flash KryonOS on these boards and encounter any issues or calibration offsets, please submit an issue on GitHub. Community feedback and contributions for these devices are strongly encouraged!</p>

<blockquote>
  <p><strong>ESP32-S3 N16R8 Setup:</strong> For wiring schematics, PSRAM configuration, and PlatformIO setup for the default reference board, see the <strong><a href="Documentation/ESP32_S3_N16R8_Guide.md">ESP32-S3 N16R8 Guide</a></strong>.</p>
  <p><strong>Multi-Board Architecture:</strong> For pinout tables and build configurations across all supported boards, see the <strong><a href="Documentation/Hardware_Architecture.md">Hardware Architecture Guide</a></strong>.</p>
</blockquote>
<hr>

<h2>Runtime Performance Benchmarks</h2>

<p>Tested on <strong>LilyGO T-Deck Plus</strong> (<strong>ESP32-S3 N16R8</strong>, 16MB Flash, 8MB Octal PSRAM). All WebAssembly (<code>.wasm</code>) and AOT (<code>.aot</code>) benchmark applications were written in C.</p>

<p>Both <strong>WAMR</strong> and <strong>JavaScript</strong> share the same API level support across KryonOS - the primary difference is execution performance.</p>

<table border="1" cellpadding="6" cellspacing="0">
  <thead>
    <tr>
      <th>Test</th>
      <th>WAMR Interpreter (<code>.wasm</code>)</th>
      <th>WAMR AOT (<code>.aot</code>)</th>
      <th>JavaScript (Duktape)</th>
    </tr>
  </thead>
  <tbody>
    <tr>
      <td><strong>FastMath FPU</strong></td>
      <td>741</td>
      <td>927</td>
      <td>157</td>
    </tr>
    <tr>
      <td><strong>2D Graphics</strong></td>
      <td>1,459</td>
      <td>1,490</td>
      <td>909</td>
    </tr>
    <tr>
      <td><strong>Solid 3D Cube</strong></td>
      <td>15,000 (100 FPS)</td>
      <td>15,000 (100 FPS)</td>
      <td>14,850 (99 FPS)</td>
    </tr>
    <tr>
      <td><strong>Multi-Cube 9x</strong></td>
      <td>13,650 (91 FPS)</td>
      <td>13,800 (92 FPS)</td>
      <td>14,850 (99 FPS)</td>
    </tr>
    <tr>
      <td><strong>Complex 3D</strong></td>
      <td>7,400 (37 FPS)</td>
      <td>11,200 (56 FPS)</td>
      <td>1,600 (8 FPS)</td>
    </tr>
    <tr>
      <td><strong>Total Score</strong></td>
      <td><strong>38,250</strong></td>
      <td><strong>42,417</strong></td>
      <td><strong>32,366</strong></td>
    </tr>
  </tbody>
</table>

<h3>LCDwiki and Guition Boards</h3>

<table border="1" cellpadding="6" cellspacing="0">
  <thead>
    <tr>
      <th>Board</th>
      <th>Runtime</th>
      <th>FastMath FPU</th>
      <th>2D Graphics</th>
      <th>Solid 3D Cube</th>
      <th>Multi-Cube 9x</th>
      <th>Complex 3D</th>
      <th>Total Score</th>
    </tr>
  </thead>
  <tbody>
    <tr>
      <td rowspan="3"><strong>LCDwiki ES3C28P</strong><br>ESP32-S3, 240x320</td>
      <td>WAMR Interpreter (<code>.wasm</code>)</td>
      <td>740</td>
      <td>1,048</td>
      <td>9,900 (66 FPS)</td>
      <td>9,900 (66 FPS)</td>
      <td>8,200 (41 FPS)</td>
      <td><strong>29,788</strong></td>
    </tr>
    <tr>
      <td>WAMR AOT (<code>.aot</code>)</td>
      <td>926</td>
      <td>1,098</td>
      <td>9,900 (66 FPS)</td>
      <td>9,900 (66 FPS)</td>
      <td>10,400 (52 FPS)</td>
      <td><strong>32,224</strong></td>
    </tr>
    <tr>
      <td>JavaScript (Duktape)</td>
      <td>411</td>
      <td>892</td>
      <td>10,200 (68 FPS)</td>
      <td>10,350 (69 FPS)</td>
      <td>3,200 (16 FPS)</td>
      <td><strong>25,053</strong></td>
    </tr>
    <tr>
      <td rowspan="2"><strong>Guition JC8048W550C</strong><br>ESP32-S3, 800x480</td>
      <td>WAMR Interpreter (<code>.wasm</code>)</td>
      <td>732</td>
      <td>2,557</td>
      <td>10,950 (73 FPS)</td>
      <td>9,450 (63 FPS)</td>
      <td>7,200 (36 FPS)</td>
      <td><strong>30,889</strong></td>
    </tr>
    <tr>
      <td>JavaScript (Duktape)</td>
      <td>405</td>
      <td>1,745</td>
      <td>11,550 (77 FPS)</td>
      <td>12,900 (86 FPS)</td>
      <td>2,800 (14 FPS)</td>
      <td><strong>29,400</strong></td>
    </tr>
    <tr>
      <td rowspan="2"><strong>Guition JC4880P443C</strong><br>ESP32-P4, 480x800</td>
      <td>WAMR Interpreter (<code>.wasm</code>)</td>
      <td>1,517</td>
      <td>7,092</td>
      <td>73,650 (491 FPS)</td>
      <td>55,650 (371 FPS)</td>
      <td>26,400 (132 FPS)</td>
      <td><strong>164,309</strong></td>
    </tr>
    <tr>
      <td>JavaScript (Duktape)</td>
      <td>693</td>
      <td>4,115</td>
      <td>72,750 (485 FPS)</td>
      <td>82,950 (553 FPS)</td>
      <td>5,400 (27 FPS)</td>
      <td><strong>165,908</strong></td>
    </tr>
  </tbody>
</table>

<p>The two Guition boards run the <code>.wasm</code> of KryonBench in place of its <code>.aot</code>. On the JC8048W550C its 55 KB of native code do not fit into the free internal RAM, so KryonOS offers the <code>.wasm</code>; smaller <code>.aot</code> apps run there. The JC4880P443C has a RISC-V processor, and an <code>.aot</code> compiled for the ESP32-S3 is replaced by the <code>.wasm</code> beside it.</p>

<h3>Understanding the 3D Benchmarks</h3>
<ul>
  <li><strong>Solid 3D Cube:</strong> A simple 3D cube rendering test.</li>
  <li><strong>Multi-Cube 9x:</strong> The same cube rendering test, but with nine cubes.</li>
  <li><strong>Complex 3D:</strong> A more demanding 3D workload.</li>
</ul>

<p>The results show particularly significant improvements in computationally intensive workloads. For example, in the <strong>Complex 3D</strong> benchmark:</p>
<ul>
  <li><strong>WAMR Interpreter (<code>.wasm</code>):</strong> 37 FPS</li>
  <li><strong>WAMR AOT (<code>.aot</code>):</strong> 56 FPS</li>
  <li><strong>JavaScript (Duktape):</strong> 8 FPS</li>
</ul>

<p><strong>Why Non-AOT (<code>.wasm</code>) is Preferred for Larger Apps:</strong></p>
<ul>
  <li><strong>PSRAM vs. Internal IRAM:</strong> Non-AOT <code>.wasm</code> bytecode and WAMR Fast Interpreter buffers run in <strong>8 MB PSRAM</strong>, making it ideal for large apps, UI/network apps, and most high-performance tasks. By contrast, <code>.aot</code> native machine code must load into limited ESP32 <strong>Internal IRAM</strong> (keeping <code>.aot</code> binaries under <strong>45 KB</strong>).</li>
  <li><strong>Bundle Both for Best Compatibility:</strong> It is recommended to use <strong>WebAssembly (<code>.wasm</code> or <code>.aot</code>)</strong> for 3D, physics, emulators, and compute-heavy apps (and compile both <code>.wasm</code> and <code>.aot</code> when using AOT so KryonOS can fall back to <code>.wasm</code> if free Internal RAM is low), while using <strong>JS</strong> for lightweight apps and quick scripts.</li>
</ul>

<hr>
<h2>How to Flash</h2>

<h3>Option 1: Using Precompiled Binaries</h3>
<p>You can download the latest precompiled firmware <code>.bin</code> files directly from our <a href="https://github.com/Haris16-code/KryonOS/releases">Releases Page</a>.</p>

<p>Use an ESP32 flasher tool (such as <code>esptool.py</code> or the official ESP Flash Download Tool) to write the binaries:</p>
<pre>esptool.py --chip esp32s3 --port COM14 --baud 921600 write_flash -z \
  0x0 bootloader.bin \
  0x8000 partitions.bin \
  0xe000 boot_app0.bin \
  0x10000 firmware.bin</pre>

<h3>Option 2: Build &amp; Flash via PlatformIO</h3>
<p>To compile and flash from source:</p>

<pre># 1. Clone repository
git clone https://github.com/Haris16-code/KryonOS.git
cd KryonOS

# 2. Build &amp; Upload for Default Board (LilyGO T-Deck / T-Deck Plus)
pio run -e lilygo-t-deck -t upload
  

# Or compile for other boards:
pio run -e esp32-s3-devkitc-1-n16r8 -t upload  # ESP32 S3 N16R8 DevKit
pio run -e m5stack-cardputer -t upload   # M5Stack Cardputer
pio run -e lilygo-t-hmi -t upload        # LilyGO T-HMI
pio run -e lcdwiki-es3c28p -t upload     # LCDwiki ES3C28P (ESP32-S3 CYD)
pio run -e guition-jc8048w550c -t upload # Guition JC8048W550C (5.0", 800x480)
pio run -e guition-jc4880p443c -t upload # Guition JC4880P443C (4.3", ESP32-P4)
</pre>

<hr>
<h2>Documentation</h2>

<table>
  <tr>
    <td><a href="Documentation/Hardware_Architecture.md"><strong>Hardware Architecture</strong></a></td>
    <td>Hardware configuration and system architecture.</td>
  </tr>
    <tr>
    <td><a href="https://github.com/Haris16-code/KryonOS/wiki/How-To-Setup-KryonCloud"><strong>Setup Your KryonCloud</strong></a></td>
    <td>Connect your device to access KryonCloud services</td>
  </tr>
    <tr>
    <td><a href="Documentation/WAMR-Docs/README.md"><strong>WAMR Docs</strong></a></td>
    <td>Build and run C, C++, and WebAssembly apps on KryonOS.</td>
  </tr>
  <tr>
    <td><a href="Documentation/KryonEMU_Engine_Guide.md"><strong>KryonEMU Engine Docs</strong></a></td>
    <td>Game Boy &amp; J2ME emulation architecture and <a href="Documentation/WAMR-Docs/WAMR_KryonEMU_Engine_Guide.md">WAMR KryonEMU API</a>.</td>
  </tr>
  <tr>
    <td><a href="Documentation/App_Development_Guide.md"><strong>App Development Guide</strong></a></td>
    <td>Build applications for KryonOS.</td>
  </tr>
  <tr>
    <td><a href="Documentation/JS_API_Guide.md"><strong>JavaScript API Docs</strong></a></td>
    <td>APIs available to JavaScript applications.</td>
  </tr>
  <tr>
    <td><a href="Documentation/Kryon3D_Engine_Guide.md"><strong>Kryon3D Engine Docs</strong></a></td>
    <td>Developing with the Kryon3D graphics engine.</td>
  </tr>
    <tr>
    <td><a href="Documentation/OnDeviceAI-Docs"><strong>On-Device AI Docs</strong></a></td>
    <td>Docs Related to Local On Device AI</td>
  </tr>
  <tr>
    <td><a href="https://blog.kryonos.harislab.tech/what-can-you-build-with-kryonos-cloud-ai"><strong>What Can You Build with KryonOS Cloud AI?</strong></a></td>
    <td>Discover practical applications and real-world possibilities of KryonOS Cloud AI</td>
</tr>
  <tr>
    <td><a href="CHANGELOG.md"><strong>Changelog</strong></a></td>
    <td>Changes, additions, fixes, and breaking changes.</td>
  </tr>
  <tr>
    <td><a href="https://github.com/Haris16-code/KryonOS/discussions"><strong>Discussions</strong></a></td>
    <td>Community discussions and development topics.</td>
  </tr>
</table>

<p align="center">
  <a href="https://github.com/Haris16-code/KryonOS/wiki">
    <strong>Visit the KryonOS Documentation →</strong>
  </a>
</p>

<h2>Community</h2>

<p>
Have a question, found a bug, want to contribute, or want to discuss a new feature?
Join the KryonOS community.
</p>
<p>
  <a href="https://github.com/Haris16-code/KryonOS/discussions">GitHub Discussions</a> 
  •
  <a href="https://github.com/Haris16-code/KryonOS/issues">Issues</a>
  •
  <a href="https://github.com/Haris16-code/KryonOS/pulls">Pull Requests</a>
</p>
<a href="https://discord.gg/kFvctGJy93" target="_blank" rel="noopener noreferrer">
  <img src="https://img.shields.io/badge/chat-on%20discord-5865F2?style=for-the-badge&logo=discord&logoColor=white" alt="Discord">
</a>
<hr>
<h2>Contributing</h2>

<p>
Contributions are welcome.
Before opening a pull request, please review the project documentation and existing architecture.
</p>

<p>
Areas where contributions are especially useful include:
</p>

<ul>
  <li>New board support</li>
  <li>Display and touch drivers</li>
  <li>Hardware integrations</li>
  <li>WAMR &amp; JavaScript APIs</li>
  <li>WAMR &amp; JavaScript applications for KryonOS</li>
  <li>Graphics and 3D engine improvements</li>
  <li>Bug fixes</li>
  <li>Documentation</li>
  <li>Hardware testing and validation</li>
</ul>
<hr>
<h3>☁️ KryonCloud Contributor Plan</h3>

<p>
  Are you contributing to KryonOS? Apply for the
  <strong>free KryonCloud Contributor Plan</strong> and receive
  expanded access to KryonCloud AI and Cloud Storage as a
  thank-you for your contributions to the project.
</p>

<p>
  <a href="https://kryonos.harislab.tech/apply-contributor">
    <strong>Apply for Free →</strong>
  </a>
</p>
<h2>Support KryonOS</h2>
<p>KryonOS is an independent, open-source project. Developing an operating system, maintaining multi-board hardware drivers, and building runtime engines requires significant time and physical test equipment.</p>
<p>Due to budget constraints, experimental board ports (Cardputer, T-HMI) cannot yet be bench-tested in person. Your financial support directly funds the acquisition of hardware test boards, displays, sensors, and continuous software development.</p>
<p>&rarr; <a href="https://patreon.com/KryonOS">Support KryonOS Development</a></p>
<h2>Contributors</h2>

Thanks to everyone who contributes to making KryonOS better!

<a href="https://github.com/Haris16-code/KryonOS/graphs/contributors">
  <img src="https://contrib.rocks/image?repo=Haris16-code/KryonOS" />
</a>

---
<h3>🌟 KryonOS Community Showcase</h3>

<p>
  Have you built something related to KryonOS? Share your creations
  with the community and explore projects made by fellow developers.
  Showcase your web-based tools, utilities, developer resources,
  hardware projects, tutorials, experiments, and much more!
</p>

<p>
  <a href="https://kryonos.harislab.tech/showcase">
    <strong>Explore Community Showcase →</strong>
  </a>
</p>
<hr>
<h2 align="center">Our Sponsors</h2>
<p align="center">
  We would like to thank our sponsors for supporting KryonOS
  and helping us make this project possible.
</p>

<table align="center">
  <tr>
    <td align="center">
      <a href="https://ameridroid.com/" target="_blank">
        <img
          src="Documentation/assets/imgs/sponsors/ameri-droid.svg"
          alt="Sponsor Name"
          width="180"
        />
      </a>
    </td>
  </tr>
</table>

<p align="center">
  <sub>Interested in sponsoring KryonOS? 
    <a href="mailto:kryonos@harislab.tech">Contact us</a>.
  </sub>
</p>
<hr>
<h2>Stay Updated: Firmware Releases &amp; Development News</h2>
<p>Subscribe to official KryonOS development updates to receive email notifications about new releases, newly supported hardware boards, architecture deep dives, and upcoming features:</p>
<p>&rarr; <a href="https://kryonos.harislab.tech/subscribe">Subscribe to KryonOS Updates</a></p>
<hr>

<h2>Star the Project</h2>
<p>If you like KryonOS or find this project useful, please consider giving our repository a <strong>Star on GitHub</strong>! Every star boosts project visibility, helps grow the embedded WAMR &amp; JavaScript community, and motivates ongoing development.</p>
<p>&rarr; <a href="https://github.com/Haris16-code/KryonOS">Star KryonOS on GitHub</a></p>

<hr>
<h2>Contact Us</h2>

<p>
  For sponsorships and technical support, contact us at
  <a href="mailto:kryonos@harislab.tech"><strong>kryonos@harislab.tech</strong></a>
</p>
<hr>
<h2>License</h2>
<p>KryonOS is licensed under the <a href="./LICENSE">GNU General Public License v3.0</a>.</p>
