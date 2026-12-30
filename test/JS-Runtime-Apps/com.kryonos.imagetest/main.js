// ============================================================================
// KryonOS Picture Test
//
// Each page shows a picture from the pictures folder and, below it, the same
// pattern drawn with fillRect(). The two must look the same. A touch goes on.
//
// On the serial console every page is one line of JSON that says which two parts
// of the screen must be equal. tools/board_test.py reads them back and compares.
// The pictures come from tools/make_test_pictures.py, which has the same pattern.
// ============================================================================

(function () {
    var SW = System.screenWidth();
    var SH = System.screenHeight();
    var FOLDER = "/local/apps/com.kryonos.imagetest/pictures/";
    var HEIGHT = 32;               // of every picture
    var GAP = 4;
    var TRANSPARENT = 6;           // this colour is left out in pictures with transparency

    var COLOURS = [
        [255, 0, 0], [0, 255, 0], [0, 0, 255], [255, 255, 255],
        [200, 100, 48], [16, 132, 72], [0, 0, 0], [248, 252, 0]
    ];
    var GREYS = [
        [0, 0, 0], [36, 36, 36], [72, 72, 72], [108, 108, 108],
        [144, 144, 144], [180, 180, 180], [216, 216, 216], [252, 252, 252]
    ];
    var FRAME = [255, 0, 255];     // one pixel wide, shows a missing first or last column
    var GREY_FRAME = [255, 255, 255];
    var BACKGROUND = [16, 24, 96];

    function rgb(c) { return System.color(c[0], c[1], c[2]); }

    function mix(c, alpha) {
        var out = [];
        for (var i = 0; i < 3; i++) out.push(Math.floor((c[i] * alpha + BACKGROUND[i] * (255 - alpha)) / 255));
        return out;
    }

    // The pattern of a picture that is w wide, from its column "from" on, with its left edge at x.
    function drawPattern(x, y, w, from, page) {
        var block = page.block || 8;
        var colours = page.grey ? GREYS : COLOURS;
        for (var by = 0; by * block < HEIGHT; by++) {
            for (var bx = Math.floor(from / block); bx * block < w; bx++) {
                var index = (bx + 3 * by + Math.floor(bx / 8)) % 8;
                var colour = colours[index];
                if (page.transparent && index === TRANSPARENT) colour = BACKGROUND;
                else if (page.alpha) colour = mix(colour, page.alpha);
                var left = Math.max(bx * block, from);
                var right = Math.min((bx + 1) * block, w);
                if (x + left - from >= SW) break;
                System.fillRect(x + left - from, y + by * block, right - left, block, rgb(colour));
            }
        }
        if (page.frame === false) return;
        var frame = rgb(page.grey ? GREY_FRAME : FRAME);
        System.fillRect(x, y, w - from, 1, frame);
        System.fillRect(x, y + HEIGHT - 1, w - from, 1, frame);
        if (from === 0) System.fillRect(x, y, 1, HEIGHT, frame);
        System.fillRect(x + w - from - 1, y, 1, HEIGHT, frame);
    }

    var PAGES = [
        // The first page is wrong on purpose, in one pixel: a comparison that does not see it is worth nothing.
        { name: "self-check", pattern: true, w: 200, wrongPixels: 1 },

        { name: "rgb_200.png", w: 200 },
        { name: "rgb_500.png", w: 500 },
        { name: "rgb_800.png", w: 800 },
        { name: "rgba_200.png", w: 200, transparent: true },
        { name: "rgba_320.png", w: 320, transparent: true },
        { name: "rgba_800.png", w: 800, transparent: true },
        { name: "rgba_half_200.png", w: 200, alpha: 128, frame: false, tolerance: 8 },
        { name: "grey_200.png", w: 200, grey: true },
        { name: "palette_200.png", w: 200 },
        { name: "grey_alpha_200.png", w: 200, grey: true, transparent: true, tolerance: 8 }, // PNGdec keeps only five bits of green here
        { name: "palette_600.png", w: 600, transparent: true, tolerance: 8 }, // and rounds these colours down
        { name: "palette_16_201.png", w: 201 },
        { name: "bmp24_201.bmp", w: 201 },
        { name: "bmp24_500.bmp", w: 500 },
        { name: "bmp32_200.bmp", w: 200 },
        { name: "bmp16_201.bmp", w: 201 },
        { name: "jpeg_192.jpg", w: 192, block: 16, frame: false, tolerance: 12 },

        // Partly outside the screen
        { name: "rgb_200.png", w: 200, x: SW - 100, title: "rgb_200.png, cut off on the right" },
        { name: "rgb_200.png", w: 200, x: -24, title: "rgb_200.png, cut off on the left" },
        { name: "rgba_200.png", w: 200, x: -24, transparent: true, title: "rgba_200.png, cut off on the left" },
        { name: "bmp24_201.bmp", w: 201, x: SW - 100, title: "bmp24_201.bmp, cut off on the right" },

        // Drawn into a sprite first
        { name: "rgb_200.png", w: 200, sprite: true, title: "rgb_200.png in a sprite" },
        { name: "rgba_200.png", w: 200, sprite: true, transparent: true, title: "rgba_200.png in a sprite" },
        { name: "bmp24_201.bmp", w: 201, sprite: true, title: "bmp24_201.bmp in a sprite" },
        { name: "jpeg_192.jpg", w: 192, sprite: true, block: 16, frame: false, tolerance: 12, title: "jpeg_192.jpg in a sprite" },

        // Not a picture: the call must say so and leave the screen alone
        { name: "missing.png", w: 200, unusable: true },
        { name: "broken.png", w: 200, unusable: true },
        { name: "missing.bmp", w: 200, unusable: true },
        { name: "missing.jpg", w: 192, unusable: true }
    ];

    function drawPicture(page, x, y) {
        var path = FOLDER + page.name;
        if (page.name.indexOf(".png") > 0) return System.drawPNG(path, x, y);
        if (page.name.indexOf(".bmp") > 0) return System.drawBMP(path, x, y);
        return System.drawJPG(path, x, y);
    }

    function showPage(page, number) {
        var x = page.x || 0;
        var from = Math.max(0, -x);                                  // columns cut off on the left
        var left = Math.max(0, x);
        var width = Math.min(page.w - from, SW - left);              // what is visible of it
        var top = 0, reference = HEIGHT + GAP;

        System.fillScreen(rgb(BACKGROUND));
        var drawn = true;
        if (page.pattern) {
            drawPattern(x, top, page.w, 0, page);
            System.fillRect(100, 13, 1, 1, rgb(FRAME));
        } else if (page.sprite && System.createSprite(page.w, HEIGHT)) {
            System.bindSprite(true);
            System.fillRect(0, 0, page.w, HEIGHT, rgb(BACKGROUND));
            drawn = drawPicture(page, 0, 0);
            System.bindSprite(false);
            System.pushSprite(x, top);
            System.deleteSprite();
        } else {
            drawn = drawPicture(page, x, top);
        }
        if (!page.unusable) drawPattern(left, reference, page.w, from, page);

        System.setTextSize(1);
        System.setTextColor(rgb([255, 255, 255]), rgb(BACKGROUND));
        System.drawString((number + 1) + "/" + PAGES.length + "  " + (page.title || page.name), 4, 2 * HEIGHT + 2 * GAP, 2);
        System.drawString(page.unusable ? "Nothing to be seen above" : page.wrongPixels ? "One wrong pixel above" : "Both rows must look the same", 4, 2 * HEIGHT + 2 * GAP + 18, 2);

        return "[ImageTest] " + JSON.stringify({
            number: number,
            page: page.title || page.name,
            drawn: drawn,
            mustDraw: !page.unusable && page.w <= Math.max(SW, 320), // a wider one may be refused
            mustRefuse: !!page.unusable,
            picture: [left, top, width, HEIGHT],
            reference: [left, reference, width, HEIGHT],
            tolerance: page.tolerance || 0,
            wrongPixels: page.wrongPixels || 0
        });
    }

    // The line is said again from time to time, in case the computer has missed it.
    function waitForTouch(touched, line) {
        for (var i = 0; System.getTouch().touched !== touched; i++) {
            if (line && i % 200 === 0) console.log(line);
            System.delay(20);
        }
    }

    waitForTouch(false);           // the finger that started the app
    for (var i = 0; i < PAGES.length; i++) {
        waitForTouch(true, showPage(PAGES[i], i));
        waitForTouch(false);
    }
    console.log("[ImageTest] done, " + PAGES.length + " pages");
    System.fillScreen(0);
})();
