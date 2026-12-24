// ============================================================================
// KryonOS LED Colours
//
// Shows the colours of the board's RGB LED one after another, three seconds
// each. Touch a colour to keep it, PLAY to go on. The LED must look like the
// square with the frame.
// ============================================================================

(function () {
    var SW = System.screenWidth();
    var SH = System.screenHeight();
    var SHOWN_MS = 3000;

    var BLACK = System.color(0, 0, 0);
    var WHITE = System.color(255, 255, 255);
    var GREY = System.color(50, 54, 60);

    var COLORS = [
        ["RED", 255, 0, 0], ["GREEN", 0, 255, 0], ["BLUE", 0, 0, 255],
        ["YELLOW", 255, 255, 0], ["CYAN", 0, 255, 255], ["MAGENTA", 255, 0, 255],
        ["WHITE", 255, 255, 255], ["DIM WHITE", 20, 20, 20], ["OFF", 0, 0, 0]
    ];
    var TOP = 64;                               // of the squares
    var BOTTOM = SH - 48;                       // of the squares; the buttons are below
    var W = Math.floor(SW / 3);
    var H = Math.floor((BOTTOM - TOP) / 3);
    var shown = 0;
    var playing = true;

    function square(index, frame) {
        var c = COLORS[index];
        var x = (index % 3) * W, y = TOP + Math.floor(index / 3) * H;
        System.fillRect(x, y, W, H, BLACK);
        if (frame) System.fillRect(x + 1, y + 1, W - 2, H - 2, WHITE);
        System.fillRect(x + 5, y + 5, W - 10, H - 10, BLACK);
        System.fillRect(x + 7, y + 7, W - 14, H - 14, System.color(c[1], c[2], c[3]));
    }

    function button(label, x) {
        System.fillRoundRect(x, SH - 40, SW / 2 - 12, 34, 4, GREY);
        System.setTextColor(WHITE, GREY);
        System.drawString(label, x + 14, SH - 31, 2);
    }

    function show(index) {
        var c = COLORS[index];
        square(shown, false);
        shown = index;
        square(shown, true);
        System.fillRect(0, 36, SW, 20, BLACK);
        System.setTextColor(WHITE, BLACK);
        System.drawString(c[0], 10, 38, 2);
        console.log("[LED] " + c[0] + ": " + Device.setLED(c[1], c[2], c[3]));
    }

    System.fillScreen(BLACK);
    System.setTextSize(1);
    System.setTextColor(WHITE, BLACK);
    System.drawString("LED Colours", 10, 10, 2);
    if (!Device.hasLED()) {
        System.drawString("This board has no RGB LED", 10, 38, 2);
        console.log("[LED] none");
        System.delay(3000);
        return;
    }

    for (var i = 0; i < COLORS.length; i++) square(i, false);
    button("PLAY", 8);
    button("EXIT", SW / 2 + 4);
    show(0);

    var since = Date.now();
    var wasTouched = true;                      // by the finger that started the app
    while (true) {
        var touch = System.getTouch();
        if (touch.touched && !wasTouched) {
            if (touch.y >= BOTTOM) {
                if (touch.x >= SW / 2) break;
                playing = true;
                since = Date.now() - SHOWN_MS;
            } else if (touch.y >= TOP) {
                playing = false;
                show(Math.min(2, Math.floor((touch.y - TOP) / H)) * 3 + Math.min(2, Math.floor(touch.x / W)));
            }
        }
        wasTouched = touch.touched;
        if (playing && Date.now() - since >= SHOWN_MS) {
            since = Date.now();
            show((shown + 1) % COLORS.length);
        }
        System.delay(20);
    }
    Device.setLED(0, 0, 0);
})();
