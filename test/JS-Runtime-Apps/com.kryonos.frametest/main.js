// For tools/board_test.py: whole frames as fast as they go, and then something that is drawn straight onto the display while
// the last frame may still be on its way there. It has to stay over the frame. The same as a WebAssembly app:
// com.kryonos.frametest.wasm.
(function () {
    var FRAMES = 60;
    var SQUARES = 8; // one below the other over the whole height, as wide and high as tools/board_test.py expects them
    var SIDE = 12;
    var w = System.screenWidth();
    var h = System.screenHeight();

    function frame(count) {
        var blue = System.color(0, 30, 80 + count);
        System.fillScreen(blue);
        System.setTextColor(0xFFFF, blue);
        System.drawString("THIS IS A TEST", 10, 60, 4); // for whoever looks at the board meanwhile
        System.fillRect(10 + count * 2, 100, 20, 20, 0xFFE0);
        System.pushSprite(0, 0);
    }

    if (!System.createSprite(w, h)) {
        console.log("[FrameTest] no memory for frames: 0");
        return;
    }
    System.bindSprite(true);
    var start = System.millis();
    for (var count = 0; count < FRAMES; count++) frame(count);
    var end = System.millis();
    System.bindSprite(false);
    for (var i = 0; i < SQUARES; i++) System.fillRect(w - 2 * SIDE, Math.floor(i * h / SQUARES), SIDE, SIDE, 0xF800);
    console.log("[FrameTest] ms for " + FRAMES + " frames: " + (end - start));

    while (!System.getTouch().touched) System.delay(20);
})();
