/**
 * KryonEMU - Retro Game Boy Console Engine Frontend
 * Hardware-accelerated DMG/CGB Emulation for KryonOS
 */

(function() {
    var SCREEN_W = 320;
    var SCREEN_H = 240;

    // Built-in Game Boy Palettes (RGB565)
    var PALETTES = [
        { name: "DMG Classic Green", colors: [0x9E70, 0x8648, 0x4B68, 0x1A44] },
        { name: "Pocket Grayscale",   colors: [0xFFFF, 0xAD55, 0x52AA, 0x0000] },
        { name: "Cyberpunk Neon",     colors: [0x07FF, 0x03E0, 0xF81F, 0x1805] },
        { name: "Autumn Amber",       colors: [0xFFE0, 0xFD20, 0xA1A0, 0x3800] },
        { name: "Game Boy Light",     colors: [0x7FEF, 0x4ECB, 0x2446, 0x0A82] }
    ];
    var currentPaletteIdx = 0;

    // App Navigation States
    var STATE_BROWSER = 0;
    var STATE_PLAYING = 1;
    var STATE_MENU    = 2;
    var STATE_HELP    = 3;
    var appState = STATE_BROWSER;
    var helpFromState = STATE_BROWSER;

    // ROM Browser State
    var romList = [];
    var selectedRomIdx = 0;
    var browserScroll = 0;
    var maxVisibleRoms = 4;
    var sdMounted = false;
    var running = true;

    // Emulation State
    var activeRomPath = "";
    var activeRomTitle = "GAME BOY";
    var currentSlot = 0;
    var fastForward = false;
    var inGameMenuIdx = 0;
    var lastFpsText = "59.7 FPS";
    var fpsCheckTimer = 0;
    var currentVolume = 80;
    var volumeLevels = [100, 80, 60, 40, 20, 0];
    var volumeIdx = 1; // 80% default

    var menuOptions = [
        "Resume Game",
        "Save State (Slot " + currentSlot + ")",
        "Load State (Slot " + currentSlot + ")",
        "Change State Slot",
        "Volume: 80%",
        "Color Palette",
        "Fast-Forward: OFF",
        "Controls Guide",
        "Reset Console",
        "Exit to ROM Browser",
        "Exit to KryonOS"
    ];

    // Safe File System Helper
    function getFs() {
        if (typeof FS !== "undefined") return FS;
        if (typeof System !== "undefined" && System.fs) return System.fs;
        return null;
    }

    function isSDReady() {
        var fsObj = getFs();
        if (!fsObj) return false;
        if (typeof fsObj.isSDMounted === "function") return fsObj.isSDMounted();
        if (typeof fsObj.exists === "function") return fsObj.exists("/sd");
        return false;
    }

    function scanFolder(folder) {
        try {
            var fsObj = getFs();
            if (!fsObj) return;

            // Guard against scanning /sd if not mounted
            if (folder.indexOf("/sd") === 0 && !sdMounted) return;

            if (typeof fsObj.exists === "function" && !fsObj.exists(folder)) return;

            var files = null;
            if (typeof fsObj.listDir === "function") files = fsObj.listDir(folder);
            else if (typeof fsObj.list === "function") files = fsObj.list(folder);

            if (!files || !files.length) return;

            for (var i = 0; i < files.length; ++i) {
                var p = files[i];
                var raw = typeof p === "string" ? p : (p.name || "");
                if (!raw) continue;

                var lower = raw.toLowerCase();
                var isGb = (lower.length > 3 && lower.substring(lower.length - 3) === ".gb");
                var isGbc = (lower.length > 4 && lower.substring(lower.length - 4) === ".gbc");

                if (isGb || isGbc) {
                    var fullPath = raw;
                    var fileName = raw;
                    var lastSlash = raw.lastIndexOf('/');
                    if (lastSlash >= 0) {
                        fileName = raw.substring(lastSlash + 1);
                        fullPath = raw; // Already an absolute path returned by listDir
                    } else {
                        // Relative filename: prepend folder
                        fullPath = folder;
                        if (fullPath.charAt(fullPath.length - 1) !== '/') fullPath += '/';
                        fullPath += raw;
                    }

                    // Avoid duplicate entries if scanning parent and subfolder
                    var exists = false;
                    for (var k = 0; k < romList.length; ++k) {
                        if (romList[k].path === fullPath) {
                            exists = true;
                            break;
                        }
                    }
                    if (exists) continue;

                    var sz = 0;
                    if (typeof fsObj.getFileSize === "function") sz = fsObj.getFileSize(fullPath);
                    else if (p.size) sz = p.size;

                    // Clean title for display without file extension
                    var displayTitle = fileName;
                    var dotIdx = displayTitle.lastIndexOf('.');
                    if (dotIdx > 0) displayTitle = displayTitle.substring(0, dotIdx);

                    romList.push({
                        fileName: fileName,
                        title: displayTitle,
                        path: fullPath,
                        size: sz,
                        isGbc: isGbc,
                        folder: folder
                    });
                }
            }
        } catch (e) {}
    }

    function refreshRoms() {
        romList = [];
        sdMounted = isSDReady();

        // 1. Scan SD card ROM directories if SD is inserted
        if (sdMounted) {
            scanFolder("/sd/roms/gb");
            scanFolder("/sd/roms");
        }

        // 2. Scan internal storage
        scanFolder("/local/roms");
        scanFolder("/local/apps/com.kryonos.emulator/roms");

        if (selectedRomIdx >= romList.length) selectedRomIdx = 0;
    }

    // ==========================================
    // UI Rendering
    // ==========================================

    function drawBrowser() {
        System.setTextSize(1);
        System.fillScreen(0x0821); // Slate navy background

        // 1. Top Header Bar (Height: 26px)
        System.fillRect(0, 0, SCREEN_W, 26, 0x10A2);
        System.drawFastHLine(0, 26, SCREEN_W, 0x2965);

        // Header Title in Font 2 (16px high)
        System.setTextColor(0x07FF, 0x10A2); // Bright cyan
        System.drawString("KryonEMU", 8, 5, 2);

        // Core Badge
        System.fillRect(92, 5, 52, 16, 0x03E0);
        System.setTextColor(0xFFFF, 0x03E0);
        System.drawString("GB/GBC", 97, 9, 1);

        // SD Status Badge
        var sdCol = sdMounted ? 0x05E0 : 0x4208;
        System.fillRect(150, 5, 48, 16, sdCol);
        System.setTextColor(0xFFFF, sdCol);
        System.drawString(sdMounted ? "SD: OK" : "SD: N/A", 155, 9, 1);

        // ROM count
        if (romList.length > 0) {
            System.setTextColor(0x94B2, 0x10A2);
            System.drawString(romList.length + " ROMs", 206, 9, 1);
        }

        // Top-Right Controls Guide Button: [ ? ]
        System.fillRect(254, 3, 26, 20, 0x03E0);
        System.drawRect(254, 3, 26, 20, 0x07E0);
        System.setTextColor(0xFFFF, 0x03E0);
        System.drawString("?", 263, 5, 2);

        // Top-Right Close Button: [ X ]
        System.fillRect(288, 3, 26, 20, 0xC800);
        System.drawRect(288, 3, 26, 20, 0xF800);
        System.setTextColor(0xFFFF, 0xC800);
        System.drawString("X", 297, 5, 2);

        // 2. ROM List or Empty State
        if (romList.length === 0) {
            var boxW = 280;
            var boxH = 150;
            var boxX = (SCREEN_W - boxW) / 2;
            var boxY = 40;

            System.fillRect(boxX, boxY, boxW, boxH, 0x1082);
            System.drawRect(boxX, boxY, boxW, boxH, 0x07FF);

            System.fillRect(boxX + 2, boxY + 2, boxW - 4, 22, 0x2124);
            System.setTextColor(0xFD20, 0x2124);
            System.drawString("NO GAME BOY ROMS FOUND", boxX + 44, boxY + 5, 2);

            System.setTextColor(0xFFFF, 0x1082);
            System.drawString("Place .gb or .gbc ROM files on SD Card:", boxX + 16, boxY + 36, 1);
            System.setTextColor(0x07FF, 0x1082);
            System.drawString("/sd/roms/gb/  or  /sd/roms/", boxX + 16, boxY + 52, 1);

            System.setTextColor(0xAD55, 0x1082);
            System.drawString(sdMounted ? "SD Card is mounted and active." : "SD Card is not detected.", boxX + 16, boxY + 74, 1);
            System.drawString("Or store locally in: /local/roms/", boxX + 16, boxY + 90, 1);

            // Buttons: [ REFRESH ] & [ EXIT ]
            System.fillRect(boxX + 24, boxY + 112, 100, 26, 0x03E0);
            System.setTextColor(0xFFFF, 0x03E0);
            System.drawString("REFRESH", boxX + 46, boxY + 117, 2);

            System.fillRect(boxX + 156, boxY + 112, 100, 26, 0x8800);
            System.setTextColor(0xFFFF, 0x8800);
            System.drawString("EXIT APP", boxX + 178, boxY + 117, 2);
        } else {
            // Render 4 ROM Cards
            // Start at Y=30, cardH=42, gap=4 -> card 0: 30, card 1: 76, card 2: 122, card 3: 168 (bottom: 210)
            var startY = 30;
            var cardH = 42;
            var cardGap = 4;

            for (var i = 0; i < maxVisibleRoms; ++i) {
                var idx = browserScroll + i;
                if (idx >= romList.length) break;

                var r = romList[idx];
                var isSel = (idx === selectedRomIdx);
                var y = startY + (i * (cardH + cardGap));

                var bgCol = isSel ? 0x0A55 : 0x10A2;
                var borderCol = isSel ? 0x07FF : 0x2124;

                // Card background & border
                System.fillRect(6, y, SCREEN_W - 12, cardH, bgCol);
                System.drawRect(6, y, SCREEN_W - 12, cardH, borderCol);

                if (isSel) {
                    // Active selection bar on left edge
                    System.fillRect(6, y, 4, cardH, 0x07FF);
                }

                // Format Pill: GBC (Magenta) or GB (Gold)
                var tagBg = r.isGbc ? 0x981F : 0xD3C0;
                System.fillRect(16, y + 11, 30, 20, tagBg);
                System.setTextColor(0xFFFF, tagBg);
                System.drawString(r.isGbc ? "GBC" : "GB", 20, y + 15, 1);

                // Title in Font 2 (16px high) - truncated cleanly
                var titleText = r.title;
                if (titleText.length > 27) {
                    titleText = titleText.substring(0, 25) + "..";
                }
                System.setTextColor(isSel ? 0xFFFF : 0xCE79, bgCol);
                System.drawString(titleText, 54, y + 4, 2);

                // Subtitle in Font 1 (8px high)
                var szKb = Math.round(r.size / 1024);
                var subText = (szKb > 0 ? (szKb + " KB") : "") + " | " + r.folder;
                if (subText.length > 40) {
                    subText = subText.substring(0, 38) + "..";
                }
                System.setTextColor(isSel ? 0x9DF8 : 0x7BEF, bgCol);
                System.drawString(subText, 54, y + 25, 1);
            }
        }

        // 3. Footer Bar (Height: 24px, Y: 216 to 239)
        System.fillRect(0, SCREEN_H - 24, SCREEN_W, 24, 0x10A2);
        System.drawFastHLine(0, SCREEN_H - 24, SCREEN_W, 0x2965);

        if (romList.length > 0) {
            var pageText = (selectedRomIdx + 1) + "/" + romList.length;
            System.setTextColor(0x07FF, 0x10A2);
            System.drawString(pageText, SCREEN_W - 48, SCREEN_H - 17, 1);
            System.setTextColor(0xAD55, 0x10A2);
            System.drawString("[?] Controls   [ENTER] Play   [X] Exit", 8, SCREEN_H - 17, 1);
        } else {
            System.setTextColor(0xAD55, 0x10A2);
            System.drawString("[Trackball/Touch] Tap Refresh or Exit to OS", 8, SCREEN_H - 17, 1);
        }
    }

    function showStartError(title, hint) {
        System.fillRect(35, 75, 250, 90, 0x6000);
        System.drawRect(35, 75, 250, 90, 0xF800);
        System.setTextColor(0xFFFF, 0x6000);
        System.drawString(title, 55, 95, 2);
        System.setTextColor(0xFFE0, 0x6000);
        System.drawString(hint, 50, 125, 1);
        System.delay(1800);
        drawBrowser();
    }

    function launchSelectedRom() {
        if (!romList.length || selectedRomIdx >= romList.length) return;
        var rom = romList[selectedRomIdx];
        activeRomPath = rom.path;
        activeRomTitle = rom.title.toUpperCase();
        if (activeRomTitle.length > 18) activeRomTitle = activeRomTitle.substring(0, 16) + "..";

        // Black splash screen
        System.setTextSize(1);
        System.fillScreen(0x0000);
        System.fillRect(35, 75, 250, 90, 0x10A2);
        System.drawRect(35, 75, 250, 90, 0x07FF);
        System.setTextColor(0xFFFF, 0x10A2);
        System.drawString("STARTING GAME BOY...", 50, 92, 2);
        System.setTextColor(0x07FF, 0x10A2);
        var dispName = rom.fileName;
        if (dispName.length > 32) dispName = dispName.substring(0, 30) + "..";
        System.drawString(dispName, 45, 122, 1);

        System.delay(40);

        var loaded = KryonEmu.load("gb", rom.path);
        if (!loaded) {
            showStartError("Failed to load ROM file!", "Check header or SD card format.");
            return;
        }

        // Clear entire screen to pure black (0x0000) so blank spaces have zero UI artifacts
        System.fillScreen(0x0000);

        // Configure optimal full-screen scaling with pure black blank space
        KryonEmu.setPalette(PALETTES[currentPaletteIdx].colors);
        KryonEmu.setViewport(0, 0, SCREEN_W, SCREEN_H, KryonEmu.SCALE_ASPECT);
        KryonEmu.setVolume(currentVolume);

        // Reset input masks on game start
        touchMask = 0;
        kbMask = 0;
        tbHeldMask = 0;
        btnHoldFrames = {};
        KryonEmu.setInputMask(0, 0);

        // Start dual-core hardware-paced emulation (Core 1: CPU+APU+Audio, Core 0: Async Display)
        if (!KryonEmu.start()) {
            KryonEmu.unload();
            showStartError("Not enough memory!", "Turn off WiFi or Bluetooth in the settings.");
            return;
        }
        appState = STATE_PLAYING;
    }

    function drawInGameMenu() {
        System.setTextSize(1);
        var menuW = 260;
        var menuH = 224;
        var menuX = (SCREEN_W - menuW) / 2;
        var menuY = (SCREEN_H - menuH) / 2;

        // Shadow & Frame
        System.fillRect(menuX + 3, menuY + 3, menuW, menuH, 0x0000);
        System.fillRect(menuX, menuY, menuW, menuH, 0x10A2);
        System.drawRect(menuX, menuY, menuW, menuH, 0x07FF);

        // Title Header
        System.fillRect(menuX + 2, menuY + 2, menuW - 4, 22, 0x03E0);
        System.setTextColor(0xFFFF, 0x03E0);
        System.drawString("KRYONEMU QUICK MENU", menuX + 36, menuY + 5, 2);

        menuOptions[1] = "Save State (Slot " + currentSlot + ")";
        menuOptions[2] = "Load State (Slot " + currentSlot + ")";
        menuOptions[3] = "Change Slot: [ " + currentSlot + " ]";
        menuOptions[4] = "Volume: " + (currentVolume > 0 ? (currentVolume + "%") : "MUTE");
        menuOptions[5] = "Palette: " + PALETTES[currentPaletteIdx].name;
        menuOptions[6] = "Fast-Forward: " + (fastForward ? "ON (2.0x)" : "OFF");

        var optY = menuY + 26;
        for (var i = 0; i < menuOptions.length; ++i) {
            var isSel = (i === inGameMenuIdx);
            if (isSel) {
                System.fillRect(menuX + 6, optY, menuW - 12, 16, 0x07FF);
                System.setTextColor(0x0000, 0x07FF);
            } else {
                System.setTextColor(0xFFFF, 0x10A2);
            }
            System.drawString(menuOptions[i], menuX + 14, optY + 1, 2);
            optY += 17;
        }
    }

    function resumePlayingClean() {
        touchMask = 0;
        kbMask = 0;
        tbHeldMask = 0;
        btnHoldFrames = {};
        KryonEmu.setInputMask(0, 0);
        System.fillScreen(0x0000);
        KryonEmu.resume();
        appState = STATE_PLAYING;
    }

    function drawHelpGuide() {
        System.setTextSize(1);
        System.fillScreen(0x0821);

        // Header Bar (Height: 26px)
        System.fillRect(0, 0, SCREEN_W, 26, 0x10A2);
        System.drawFastHLine(0, 26, SCREEN_W, 0x2965);
        System.setTextColor(0x07FF, 0x10A2);
        System.drawString("KRYONEMU CONTROLS GUIDE", 8, 5, 2);

        // Close Button [ X ]
        System.fillRect(288, 3, 26, 20, 0xC800);
        System.drawRect(288, 3, 26, 20, 0xF800);
        System.setTextColor(0xFFFF, 0xC800);
        System.drawString("X", 297, 5, 2);

        // Main Container Frame
        System.fillRect(6, 29, SCREEN_W - 12, 185, 0x1082);
        System.drawRect(6, 29, SCREEN_W - 12, 185, 0x07FF);

        // Section 1: Physical Keyboard
        System.fillRect(10, 32, SCREEN_W - 20, 15, 0x2124);
        System.setTextColor(0x07FF, 0x2124);
        System.drawString("1. PHYSICAL KEYBOARD (T-DECK / CARDPUTER)", 14, 35, 1);

        System.setTextColor(0xFFFF, 0x1082);
        System.drawString("D-Pad:  W / A / S / D  or  Arrow Keys", 16, 50, 1);
        System.drawString("A Button: K, X, L, I, O    B Button: J, Z, H, U, B", 16, 64, 1);
        System.drawString("START: Enter, Return, N    SELECT: Space, Tab, C, V", 16, 78, 1);
        System.drawString("Menu: Esc, M, Q            Turbo: F (2x)   Palette: P", 16, 92, 1);

        // Section 2: Trackball
        System.fillRect(10, 107, SCREEN_W - 20, 15, 0x2124);
        System.setTextColor(0xFFE0, 0x2124);
        System.drawString("2. LILYGO 5-WAY TRACKBALL", 14, 110, 1);

        System.setTextColor(0xFFFF, 0x1082);
        System.drawString("D-Pad Movement: Roll Up, Down, Left, Right", 16, 125, 1);
        System.drawString("Button A (0ms): Click / Hold trackball center down", 16, 139, 1);

        // Section 3: Touchscreen
        System.fillRect(10, 154, SCREEN_W - 20, 15, 0x2124);
        System.setTextColor(0x07E0, 0x2124);
        System.drawString("3. ON-SCREEN TOUCHSCREEN ZONES", 14, 157, 1);

        System.setTextColor(0xFFFF, 0x1082);
        System.drawString("Left Third: D-Pad          Right Third: Top=A, Bottom=B", 16, 172, 1);
        System.drawString("Center-Bottom: Sel/Start   Top-Center Bar: Quick Menu", 16, 186, 1);

        // Footer Bar
        System.fillRect(0, 218, SCREEN_W, 22, 0x10A2);
        System.drawFastHLine(0, 218, SCREEN_W, 0x2965);
        System.setTextColor(0x07FF, 0x10A2);
        System.drawString("[ Tap anywhere or press any key to close ]", 34, 224, 1);
    }

    function executeMenuOption() {
        switch (inGameMenuIdx) {
            case 0: // Resume
                resumePlayingClean();
                break;
            case 1: // Save State
                KryonEmu.saveState(currentSlot.toString());
                resumePlayingClean();
                break;
            case 2: // Load State
                KryonEmu.loadState(currentSlot.toString());
                resumePlayingClean();
                break;
            case 3: // Next Slot
                currentSlot = (currentSlot + 1) % 10;
                break;
            case 4: // Volume Cycle
                volumeIdx = (volumeIdx + 1) % volumeLevels.length;
                currentVolume = volumeLevels[volumeIdx];
                KryonEmu.setVolume(currentVolume);
                break;
            case 5: // Palette
                currentPaletteIdx = (currentPaletteIdx + 1) % PALETTES.length;
                KryonEmu.setPalette(PALETTES[currentPaletteIdx].colors);
                break;
            case 6: // Fast Forward
                fastForward = !fastForward;
                KryonEmu.setSpeed(fastForward ? 2.0 : 1.0);
                break;
            case 7: // Controls Guide
                helpFromState = STATE_MENU;
                appState = STATE_HELP;
                drawHelpGuide();
                break;
            case 8: // Reset
                KryonEmu.reset(false);
                resumePlayingClean();
                break;
            case 9: // Exit to Browser
                KryonEmu.unload();
                appState = STATE_BROWSER;
                drawBrowser();
                break;
            case 10: // Exit to KryonOS
                KryonEmu.unload();
                running = false;
                break;
        }
    }

    // Separate input bitmasks for Touch, Keyboard/Trackball Pulses, and Trackball GPIO Hold
    var touchMask = 0;
    var kbMask = 0;
    var tbHeldMask = 0;
    var btnHoldFrames = {};

    function handleTouchControls(tx, ty, pressed) {
        if (!pressed) {
            touchMask = 0;
            return;
        }

        // Tap on Top Right Exit Button (X)
        if (tx >= 280 && ty <= 26) {
            KryonEmu.unload();
            running = false;
            return;
        }

        // Tap on Top Center Menu Zone
        if (tx >= 110 && tx < 210 && ty <= 26) {
            touchMask = 0;
            KryonEmu.pause();
            appState = STATE_MENU;
            inGameMenuIdx = 0;
            drawInGameMenu();
            return;
        }

        var mask = 0;
        // Virtual D-Pad (Left 110px of display)
        if (tx < 110) {
            if (ty < 85) mask |= KryonEmu.BTN_UP;
            else if (ty > 155) mask |= KryonEmu.BTN_DOWN;
            else if (tx < 55) mask |= KryonEmu.BTN_LEFT;
            else mask |= KryonEmu.BTN_RIGHT;
        }
        // Virtual Action Buttons (Right 110px of display)
        else if (tx > 210) {
            if (ty >= 28 && ty < 135) mask |= KryonEmu.BTN_A;
            else if (ty >= 135) mask |= KryonEmu.BTN_B;
        }
        // Center Bottom: Select & Start, or Center Screen tap = Start
        else if (ty > 175) {
            if (tx < 160) mask |= KryonEmu.BTN_SELECT;
            else mask |= KryonEmu.BTN_START;
        } else {
            mask |= KryonEmu.BTN_START;
        }

        touchMask = mask;
    }

    function nowMs() { return System.millis(); }
    var tbActivityMs = -1000;

    function pulseButton(btn, frames) {
        // Opposite D-Pad directions cancel immediately for crisp direction reversal
        var opp = 0;
        if (btn === KryonEmu.BTN_LEFT) opp = KryonEmu.BTN_RIGHT;
        else if (btn === KryonEmu.BTN_RIGHT) opp = KryonEmu.BTN_LEFT;
        else if (btn === KryonEmu.BTN_UP) opp = KryonEmu.BTN_DOWN;
        else if (btn === KryonEmu.BTN_DOWN) opp = KryonEmu.BTN_UP;
        if (opp) { delete btnHoldFrames[opp]; kbMask &= ~opp; }

        // Hold duration is wall-clock based (frames * 16.7ms) so it is independent of FPS
        btnHoldFrames[btn] = nowMs() + Math.round((frames || 10) * 16.7);
        kbMask |= btn;
    }

    function updateButtonHolds() {
        var t = nowMs();
        for (var b in btnHoldFrames) {
            if (t >= btnHoldFrames[b]) {
                kbMask &= ~parseInt(b, 10);
                delete btnHoldFrames[b];
            }
        }
    }
    // ==========================================
    // App Initialization
    // ==========================================

    refreshRoms();
    drawBrowser();

    // Main App Event Loop
    while (running) {
        // ----------------------------------------------------
        // 1. Process Hardware Keyboard Input (Drain all queued events)
        // ----------------------------------------------------
        var kb = (typeof Keyboard !== "undefined" ? Keyboard : (System.keyboard ? System.keyboard : null));
        if (kb) {
            for (var kPoll = 0; kPoll < 4; ++kPoll) {
                var kCode = 0;
                var kChar = '';
                var kName = "";
                var gotKey = false;

                if (typeof kb.getEvent === "function") {
                    var ev = kb.getEvent();
                    if (ev) {
                        kCode = ev.code || 0;
                        kChar = ev.char || '';
                        kName = ev.name || "";
                        gotKey = true;
                    }
                } else if (kb.hasKey && kb.hasKey() && typeof kb.getKey === "function") {
                    var rawK = kb.getKey();
                    if (rawK !== null && typeof rawK !== "undefined") {
                        kCode = typeof rawK === "number" ? rawK : rawK.charCodeAt(0);
                        kChar = typeof rawK === "string" ? rawK : String.fromCharCode(rawK);
                        gotKey = true;
                    }
                }

                if (!gotKey) break;

                var isUp = (kName === "UP" || kCode === 1 || kCode === 19 || kChar === 'w' || kChar === 'W' || kChar === '1');
                var isDown = (kName === "DOWN" || kCode === 2 || kCode === 20 || kChar === 's' || kChar === 'S' || kChar === '4');
                var isLeft = (kName === "LEFT" || kCode === 3 || kChar === 'a' || kChar === 'A' || kChar === '*');
                var isRight = (kName === "RIGHT" || kCode === 4 || kChar === 'd' || kChar === 'D' || kChar === '5');
                var isEnter = (kName === "ENTER" || kCode === 13 || kCode === 10 || kChar === '\n' || kChar === '\r');
                var isSpace = (kName === "SPACE" || kCode === 32 || kChar === ' ');
                var isBack = (kName === "ESC" || kName === "BACKSPACE" || kCode === 27 || kCode === 8 || kCode === 127 || kChar === 'q' || kChar === 'Q' || kChar === '#');

                if (appState === STATE_HELP) {
                    if (helpFromState === STATE_PLAYING) resumePlayingClean();
                    else if (helpFromState === STATE_MENU) { appState = STATE_MENU; drawInGameMenu(); }
                    else { appState = STATE_BROWSER; drawBrowser(); }
                    break;
                } else if (appState === STATE_BROWSER) {
                    if (kChar === '?' || kChar === 'h' || kChar === 'H') {
                        helpFromState = STATE_BROWSER;
                        appState = STATE_HELP;
                        drawHelpGuide();
                        break;
                    } else if (isUp) {
                        if (selectedRomIdx > 0) {
                            selectedRomIdx--;
                            if (selectedRomIdx < browserScroll) browserScroll = selectedRomIdx;
                            drawBrowser();
                        }
                    } else if (isDown) {
                        if (selectedRomIdx < romList.length - 1) {
                            selectedRomIdx++;
                            if (selectedRomIdx >= browserScroll + maxVisibleRoms) browserScroll = selectedRomIdx - maxVisibleRoms + 1;
                            drawBrowser();
                        }
                    } else if (isEnter || isSpace || kChar === 'j' || kChar === 'J' || kChar === 'k' || kChar === 'K') {
                        if (romList.length > 0) {
                            launchSelectedRom();
                        } else {
                            refreshRoms();
                            drawBrowser();
                        }
                    } else if (isBack) {
                        running = false;
                        break;
                    }
                } else if (appState === STATE_PLAYING) {
                    if (isBack || kChar === 'm' || kChar === 'M' || kChar === '.') {
                        touchMask = 0;
                        kbMask = 0;
                        tbHeldMask = 0;
                        btnHoldFrames = {};
                        KryonEmu.setInputMask(0, 0);
                        KryonEmu.pause();
                        appState = STATE_MENU;
                        inGameMenuIdx = 0;
                        drawInGameMenu();
                        break;
                    } else if (kChar === '?' || kChar === '/') {
                        touchMask = 0;
                        kbMask = 0;
                        tbHeldMask = 0;
                        btnHoldFrames = {};
                        KryonEmu.setInputMask(0, 0);
                        KryonEmu.pause();
                        helpFromState = STATE_PLAYING;
                        appState = STATE_HELP;
                        drawHelpGuide();
                        break;
                    } else if (kChar === 'f' || kChar === 'F' || kChar === '6') {
                        fastForward = !fastForward;
                        KryonEmu.setSpeed(fastForward ? 2.0 : 1.0);
                    } else if (kChar === 'p' || kChar === 'P' || kChar === '@') {
                        currentPaletteIdx = (currentPaletteIdx + 1) % PALETTES.length;
                        KryonEmu.setPalette(PALETTES[currentPaletteIdx].colors);
                    } else if (isUp) {
                        pulseButton(KryonEmu.BTN_UP, 10);
                    } else if (isDown) {
                        pulseButton(KryonEmu.BTN_DOWN, 10);
                    } else if (isLeft) {
                        pulseButton(KryonEmu.BTN_LEFT, 10);
                    } else if (isRight) {
                        pulseButton(KryonEmu.BTN_RIGHT, 10);
                    } else if (kChar === 'k' || kChar === 'K' || kChar === '\'' ||
                               kChar === 'l' || kChar === 'L' || kChar === '"' ||
                               kChar === 'x' || kChar === 'X' || kChar === '8' ||
                               kChar === 'i' || kChar === 'I' || kChar === '-' ||
                               kChar === 'o' || kChar === 'O' || kChar === '+') {
                        pulseButton(KryonEmu.BTN_A, 10);
                    } else if (kChar === 'j' || kChar === 'J' || kChar === ';' ||
                               kChar === 'h' || kChar === 'H' || kChar === ':' ||
                               kChar === 'z' || kChar === 'Z' || kChar === '7' ||
                               kChar === 'b' || kChar === 'B' || kChar === '!' ||
                               kChar === 'u' || kChar === 'U' || kChar === '_') {
                        pulseButton(KryonEmu.BTN_B, 10);
                    } else if (isEnter) {
                        var tbStateNow = (tb && typeof tb.getState === "function") ? tb.getState() : null;
                        if (tbStateNow && (tbStateNow.pressed || tbStateNow.clicked)) {
                            pulseButton(KryonEmu.BTN_A, 10);
                        } else {
                            pulseButton(KryonEmu.BTN_START, 12);
                        }
                    } else if (kChar === 'n' || kChar === 'N' || kChar === ',') {
                        pulseButton(KryonEmu.BTN_START, 12);
                    } else if (isSpace || kName === "TAB" ||
                               kChar === 'c' || kChar === 'C' || kChar === '9' ||
                               kChar === 'v' || kChar === 'V' || kChar === '?') {
                        pulseButton(KryonEmu.BTN_SELECT, 12);
                    }
                } else if (appState === STATE_MENU) {
                    if (isUp) {
                        inGameMenuIdx = (inGameMenuIdx > 0) ? inGameMenuIdx - 1 : menuOptions.length - 1;
                        drawInGameMenu();
                    } else if (isDown) {
                        inGameMenuIdx = (inGameMenuIdx + 1) % menuOptions.length;
                        drawInGameMenu();
                    } else if (isEnter || isSpace) {
                        executeMenuOption();
                        if (appState === STATE_MENU) drawInGameMenu();
                    } else if (isBack) {
                        resumePlayingClean();
                    }
                }
            }
        }

        // ----------------------------------------------------
        // 2. Process LilyGO T-Deck Trackball Input
        // ----------------------------------------------------
        var tb = (typeof Trackball !== "undefined" ? Trackball : (System.trackball ? System.trackball : null));
        if (tb && typeof tb.getState === "function") {
            var ts = tb.getState();
            if (ts) {
                if (appState === STATE_PLAYING) {
                    // Direct GPIO hold on Trackball Center Click = Button A (0ms latency)
                    tbHeldMask = (ts.pressed || ts.clicked) ? KryonEmu.BTN_A : 0;

                    var uCnt = Math.max(ts.up || 0, ts.dy < 0 ? -ts.dy : 0);
                    var dCnt = Math.max(ts.down || 0, ts.dy > 0 ? ts.dy : 0);
                    var lCnt = Math.max(ts.left || 0, ts.dx < 0 ? -ts.dx : 0);
                    var rCnt = Math.max(ts.right || 0, ts.dx > 0 ? ts.dx : 0);
                    var maxV = uCnt > dCnt ? uCnt : dCnt;
                    var maxH = lCnt > rCnt ? lCnt : rCnt;

                    if (ts.pressed || maxV > 0 || maxH > 0) tbActivityMs = nowMs();
                    if (maxV >= 1 || maxH >= 1) {
                        if (maxV >= maxH) {
                            if (uCnt >= dCnt) pulseButton(KryonEmu.BTN_UP, 8);
                            else pulseButton(KryonEmu.BTN_DOWN, 8);
                        } else {
                            if (lCnt >= rCnt) pulseButton(KryonEmu.BTN_LEFT, 8);
                            else pulseButton(KryonEmu.BTN_RIGHT, 8);
                        }
                    }
                } else {
                    tbHeldMask = 0;
                    var tbMoved = false;

                    if (ts.clicked) {
                        if (appState === STATE_HELP) {
                            if (helpFromState === STATE_PLAYING) resumePlayingClean();
                            else if (helpFromState === STATE_MENU) { appState = STATE_MENU; drawInGameMenu(); }
                            else { appState = STATE_BROWSER; drawBrowser(); }
                        } else if (appState === STATE_BROWSER) {
                            if (romList.length > 0) {
                                launchSelectedRom();
                            } else {
                                refreshRoms();
                                drawBrowser();
                            }
                        } else if (appState === STATE_MENU) {
                            executeMenuOption();
                            if (appState === STATE_MENU) drawInGameMenu();
                        }
                    } else if (ts.dy !== 0 || ts.up || ts.down) {
                        var goingDown = (ts.dy > 0 || ts.down > 0);
                        var goingUp = (ts.dy < 0 || ts.up > 0);

                        if (appState === STATE_BROWSER && romList.length > 0) {
                            if (goingUp && selectedRomIdx > 0) {
                                selectedRomIdx--;
                                if (selectedRomIdx < browserScroll) browserScroll = selectedRomIdx;
                                tbMoved = true;
                            } else if (goingDown && selectedRomIdx < romList.length - 1) {
                                selectedRomIdx++;
                                if (selectedRomIdx >= browserScroll + maxVisibleRoms) browserScroll = selectedRomIdx - maxVisibleRoms + 1;
                                tbMoved = true;
                            }
                            if (tbMoved) drawBrowser();
                        } else if (appState === STATE_MENU) {
                            if (goingUp) {
                                inGameMenuIdx = (inGameMenuIdx > 0) ? inGameMenuIdx - 1 : menuOptions.length - 1;
                                drawInGameMenu();
                            } else if (goingDown) {
                                inGameMenuIdx = (inGameMenuIdx + 1) % menuOptions.length;
                                drawInGameMenu();
                            }
                        }
                    }
                }
            }
        }

        // ----------------------------------------------------
        // 3. Process Touchscreen Input
        // ----------------------------------------------------
        if (System.getTouch) {
            var t = System.getTouch();
            if (t && t.touched) {
                // Top-Right Exit Button [ X ] (Coordinates: X >= 288, Y <= 28)
                if (t.x >= 288 && t.y <= 28) {
                    if (appState === STATE_HELP) {
                        if (helpFromState === STATE_PLAYING) resumePlayingClean();
                        else if (helpFromState === STATE_MENU) { appState = STATE_MENU; drawInGameMenu(); }
                        else { appState = STATE_BROWSER; drawBrowser(); }
                    } else {
                        KryonEmu.unload();
                        running = false;
                        break;
                    }
                } else if (appState === STATE_HELP) {
                    // Tap anywhere in Help screen to return
                    if (helpFromState === STATE_PLAYING) resumePlayingClean();
                    else if (helpFromState === STATE_MENU) { appState = STATE_MENU; drawInGameMenu(); }
                    else { appState = STATE_BROWSER; drawBrowser(); }
                } else if (appState === STATE_PLAYING) {
                    handleTouchControls(t.x, t.y, true);
                } else if (appState === STATE_BROWSER) {
                    // Tap on Help Button [ ? ] (Coordinates: X: 248..284, Y <= 28)
                    if (t.x >= 248 && t.x <= 284 && t.y <= 28) {
                        helpFromState = STATE_BROWSER;
                        appState = STATE_HELP;
                        drawHelpGuide();
                        break;
                    }

                    if (romList.length === 0) {
                        // Empty state buttons: Refresh or Exit
                        var boxX = (SCREEN_W - 280) / 2;
                        var boxY = 40;
                        if (t.y >= boxY + 110 && t.y <= boxY + 140) {
                            if (t.x >= boxX + 24 && t.x <= boxX + 124) {
                                refreshRoms();
                                drawBrowser();
                            } else if (t.x >= boxX + 156 && t.x <= boxX + 256) {
                                running = false;
                                break;
                            }
                        }
                    } else {
                        // Tap on ROM card (startY=30, cardH=42, gap=4 -> height 46 per slot)
                        var tappedRow = Math.floor((t.y - 30) / 46);
                        if (tappedRow >= 0 && tappedRow < maxVisibleRoms) {
                            var targetIdx = browserScroll + tappedRow;
                            if (targetIdx < romList.length) {
                                if (selectedRomIdx === targetIdx) {
                                    launchSelectedRom();
                                } else {
                                    selectedRomIdx = targetIdx;
                                    drawBrowser();
                                }
                            }
                        }
                    }
                } else if (appState === STATE_MENU) {
                    var menuY = (SCREEN_H - 224) / 2 + 26;
                    var tappedOpt = Math.floor((t.y - menuY) / 19);
                    if (tappedOpt >= 0 && tappedOpt < menuOptions.length) {
                        inGameMenuIdx = tappedOpt;
                        executeMenuOption();
                        if (appState === STATE_MENU) drawInGameMenu();
                    }
                }
            } else if (appState === STATE_PLAYING) {
                // Touch released: only clear virtual touch mask (preserve keyboard & trackball!)
                touchMask = 0;
            }
        }

        // ----------------------------------------------------
        // 4. Input Commit & Telemetry (Dual-Core Engine Runs Independently)
        // ----------------------------------------------------
        if (appState === STATE_PLAYING) {
            updateButtonHolds();
            KryonEmu.setInputMask(touchMask | kbMask | tbHeldMask, 0);

            fpsCheckTimer++;
            if (fpsCheckTimer >= 120) {
                fpsCheckTimer = 0;
                var stats = KryonEmu.getStats();
                if (stats && stats.fps) {
                    lastFpsText = stats.fps.toFixed(1) + " FPS";
                }
            }

            // 120 Hz input polling yield (Core 1 emuTask + Core 0 displayTask run in hardware)
            System.delay(8);
        } else {
            // Browser / Menu pacing: 20ms (~50 Hz)
            System.delay(20);
        }
    }

    // Clean shutdown on app exit back to KryonOS home screen
    KryonEmu.unload();
})();
