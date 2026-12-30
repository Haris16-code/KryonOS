// ============================================================================
// KryonOS Emulator Test
//
// Runs a Game Boy program that this app writes itself: it switches the first
// voice on, with a tone of 1000 Hz, and draws stripes. After some seconds the app
// draws a square over it. Touch the screen to end it. A Game Boy draws 59.73
// pictures in a second, and the tone must be steady.
// ============================================================================

(function () {
    var CODE = [
        0xF3,                          // di
        0x3E, 0x80, 0xE0, 0x26,        // sound on
        0x3E, 0x77, 0xE0, 0x24,        // both sides at full volume
        0x3E, 0x11, 0xE0, 0x25,        // the first voice on both sides
        0x3E, 0x00, 0xE0, 0x10,        // no sweep
        0x3E, 0x80, 0xE0, 0x11,        // half of each wave high
        0x3E, 0xF0, 0xE0, 0x12,        // loud, and it stays so
        0x3E, 0x7D, 0xE0, 0x13,        // 131072 / (2048 - 0x77D) = 1000.5 Hz
        0x3E, 0x87, 0xE0, 0x14,        // start
        0x3E, 0xE4, 0xE0, 0x47,        // the four greys in their order
        0xF0, 0x44, 0xE0, 0x43,        // the line that is drawn moves the picture: slanted stripes
        0x18, 0xFA                     // for ever
    ];
    var rom = new Uint8Array(32768);
    rom[0x100] = 0x00;                 // nop
    rom[0x101] = 0xC3;                 // jp 0x150
    rom[0x102] = 0x50;
    rom[0x103] = 0x01;
    var title = "KRYON TEST";
    for (var i = 0; i < title.length; i++) rom[0x134 + i] = title.charCodeAt(i);
    for (i = 0; i < CODE.length; i++) rom[0x150 + i] = CODE[i];

    System.fillScreen(0);
    System.emu.setVolume(60);
    System.emu.setViewport(0, 0, System.screenWidth(), System.screenHeight(), System.emu.SCALE_ASPECT);
    var loaded = System.emu.loadBuffer("gb", rom);
    var started = loaded && System.emu.start();
    console.log("[EmulatorTest] " + JSON.stringify({ loaded: loaded, started: started }));

    while (started && System.getTouch().touched) System.delay(20); // the finger that started the app
    for (i = 1; started && !System.getTouch().touched; i++) {
        System.delay(20);
        var drawing = i > 200;         // later the app draws as well, over the picture of the game
        if (drawing) System.fillRect(i % 80, 0, 20, 20, i * 77);
        if (i % 50 === 0) {
            var stats = System.emu.getStats();
            stats.drawing = drawing;
            console.log("[EmulatorTest] " + JSON.stringify(stats));
        }
    }
    System.emu.unload();
    System.fillScreen(0);
    console.log("[EmulatorTest] done");
})();
