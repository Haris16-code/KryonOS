/**
 * Geist Sans — Typography Showcase & Live Type Tester for KryonOS
 * Pure ES5.1 (Duktape compatible) | Responsive for 320x240 & 240x320 displays
 */

(function () {
    var SW = System.screenWidth();
    var SH = System.screenHeight();
    var IS_LANDSCAPE = (SW > SH);

    var HAS_KBD = (typeof Keyboard !== "undefined");
    var HAS_TB = (typeof Trackball !== "undefined");

    // Single full-screen double buffer (falls back to sliced/direct if needed)
    var USE_SPRITE = System.createSprite(SW, SH);

    // Themes: Vercel-inspired Dark & Paper Light
    var THEMES = [
        {
            name: "Dark",
            bg: System.color(10, 10, 12),
            surface: System.color(22, 22, 26),
            surfaceHi: System.color(36, 36, 42),
            border: System.color(48, 48, 56),
            fg: System.color(245, 245, 247),
            muted: System.color(142, 142, 154),
            accent: System.color(0, 112, 243),
            accentText: System.color(255, 255, 255),
            danger: System.color(229, 72, 77)
        },
        {
            name: "Light",
            bg: System.color(250, 250, 250),
            surface: System.color(238, 238, 242),
            surfaceHi: System.color(222, 222, 228),
            border: System.color(200, 200, 210),
            fg: System.color(17, 17, 20),
            muted: System.color(102, 102, 114),
            accent: System.color(0, 112, 243),
            accentText: System.color(255, 255, 255),
            danger: System.color(220, 56, 62)
        }
    ];
    var themeIdx = 0;

    // App Tabs
    var TAB_SPECIMEN = 0;
    var TAB_GLYPHS = 1;
    var TAB_TESTER = 2;
    var activeTab = TAB_SPECIMEN;

    // Type Tester & Inspector State
    var weights = ["Regular", "Medium", "Bold"];
    var weightIdx = 1;
    var sampleSize = 24;
    var customText = "KryonOS 4.0";
    var presetPhrases = [
        "KryonOS 4.0",
        "Geist Sans",
        "0123456789",
        "Hello World!",
        "T-Deck Plus"
    ];
    var presetIdx = 0;

    var GLYPH_CHARS = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789!?.,:;-+/()&#@";
    var selectedGlyphIdx = 6; // 'G'

    var running = true;
    var dirty = true;
    var hitRegions = [];

    // =========================================================================
    // GEIST SANS GEOMETRIC VECTOR FONT ENGINE
    // Coordinate grid per glyph: normalized width (0..w), height (0..10)
    // Cap height: y = 0..8, x-height: y = 2.6..8, descender: y = 8..10
    // Commands:
    //   ["L", x0, y0, x1, y1]           -> crisp stroke segment
    //   ["R", x, y, w, h]               -> filled rectangle
    //   ["O", cx, cy, rx, ry, segs]     -> closed geometric oval/loop
    //   ["A", cx, cy, rx, ry, a0, a1]   -> arc (degrees, 0=right, 90=down)
    // =========================================================================
    var GEIST = {
        " ": { w: 3.4, g: [] },
        "A": { w: 6.8, g: [["L", 0.5, 8, 3.4, 0.2], ["L", 3.4, 0.2, 6.3, 8], ["L", 1.5, 5.4, 5.3, 5.4]] },
        "B": { w: 6.4, g: [["L", 1.0, 0.2, 1.0, 8], ["L", 1.0, 0.2, 3.8, 0.2], ["A", 3.8, 2.0, 1.9, 1.8, -90, 90], ["L", 1.0, 3.8, 4.0, 3.8], ["A", 4.0, 5.9, 2.1, 2.1, -90, 90], ["L", 1.0, 8, 4.0, 8]] },
        "C": { w: 6.6, g: [["A", 3.6, 4.1, 2.7, 3.9, 35, 325]] },
        "D": { w: 6.6, g: [["L", 1.0, 0.2, 1.0, 8], ["L", 1.0, 0.2, 3.2, 0.2], ["A", 3.2, 4.1, 2.8, 3.9, -90, 90], ["L", 1.0, 8, 3.2, 8]] },
        "E": { w: 5.8, g: [["L", 1.0, 0.2, 1.0, 8], ["L", 1.0, 0.2, 5.2, 0.2], ["L", 1.0, 4.0, 4.7, 4.0], ["L", 1.0, 8, 5.3, 8]] },
        "F": { w: 5.5, g: [["L", 1.0, 0.2, 1.0, 8], ["L", 1.0, 0.2, 5.0, 0.2], ["L", 1.0, 4.1, 4.5, 4.1]] },
        "G": { w: 6.8, g: [["A", 3.6, 4.1, 2.7, 3.9, 20, 325], ["L", 3.7, 4.4, 6.2, 4.4], ["L", 6.2, 4.4, 6.2, 8]] },
        "H": { w: 6.6, g: [["L", 1.0, 0.2, 1.0, 8], ["L", 5.6, 0.2, 5.6, 8], ["L", 1.0, 4.0, 5.6, 4.0]] },
        "I": { w: 2.6, g: [["L", 1.3, 0.2, 1.3, 8]] },
        "J": { w: 5.4, g: [["L", 4.3, 0.2, 4.3, 5.8], ["A", 2.5, 5.8, 1.8, 2.2, 0, 170]] },
        "K": { w: 6.2, g: [["L", 1.0, 0.2, 1.0, 8], ["L", 5.4, 0.2, 1.1, 4.5], ["L", 2.4, 3.3, 5.6, 8]] },
        "L": { w: 5.4, g: [["L", 1.0, 0.2, 1.0, 8], ["L", 1.0, 8, 5.0, 8]] },
        "M": { w: 7.8, g: [["L", 0.9, 8, 0.9, 0.2], ["L", 0.9, 0.2, 3.9, 6.5], ["L", 3.9, 6.5, 6.9, 0.2], ["L", 6.9, 0.2, 6.9, 8]] },
        "N": { w: 6.6, g: [["L", 1.0, 8, 1.0, 0.2], ["L", 1.0, 0.2, 5.6, 8], ["L", 5.6, 8, 5.6, 0.2]] },
        "O": { w: 7.0, g: [["O", 3.5, 4.1, 2.7, 3.9, 16]] },
        "P": { w: 6.2, g: [["L", 1.0, 0.2, 1.0, 8], ["L", 1.0, 0.2, 3.6, 0.2], ["A", 3.6, 2.2, 2.0, 2.0, -90, 90], ["L", 1.0, 4.2, 3.6, 4.2]] },
        "Q": { w: 7.0, g: [["O", 3.5, 4.1, 2.7, 3.9, 16], ["L", 4.1, 5.8, 6.2, 8.6]] },
        "R": { w: 6.3, g: [["L", 1.0, 0.2, 1.0, 8], ["L", 1.0, 0.2, 3.6, 0.2], ["A", 3.6, 2.1, 2.0, 1.9, -90, 90], ["L", 1.0, 4.0, 3.6, 4.0], ["L", 3.4, 4.0, 5.6, 8]] },
        "S": { w: 6.2, g: [["A", 3.2, 2.0, 2.1, 1.8, 130, 340], ["L", 1.5, 3.2, 4.7, 4.8], ["A", 3.1, 6.1, 2.2, 1.9, -40, 165]] },
        "T": { w: 6.0, g: [["L", 0.4, 0.2, 5.6, 0.2], ["L", 3.0, 0.2, 3.0, 8]] },
        "U": { w: 6.6, g: [["L", 1.0, 0.2, 1.0, 5.6], ["A", 3.3, 5.6, 2.3, 2.4, 0, 180], ["L", 5.6, 5.6, 5.6, 0.2]] },
        "V": { w: 6.6, g: [["L", 0.6, 0.2, 3.3, 8], ["L", 3.3, 8, 6.0, 0.2]] },
        "W": { w: 8.4, g: [["L", 0.6, 0.2, 2.3, 8], ["L", 2.3, 8, 4.2, 1.6], ["L", 4.2, 1.6, 6.1, 8], ["L", 6.1, 8, 7.8, 0.2]] },
        "X": { w: 6.2, g: [["L", 0.7, 0.2, 5.5, 8], ["L", 5.5, 0.2, 0.7, 8]] },
        "Y": { w: 6.2, g: [["L", 0.6, 0.2, 3.1, 4.4], ["L", 5.6, 0.2, 3.1, 4.4], ["L", 3.1, 4.4, 3.1, 8]] },
        "Z": { w: 6.0, g: [["L", 0.7, 0.2, 5.3, 0.2], ["L", 5.3, 0.2, 0.7, 8], ["L", 0.7, 8, 5.4, 8]] },

        "a": { w: 5.4, g: [["A", 2.7, 3.8, 1.8, 1.2, 200, 355], ["L", 4.5, 3.8, 4.5, 8], ["A", 2.6, 6.4, 1.9, 1.6, 70, 350]] },
        "b": { w: 5.6, g: [["L", 1.0, 0.2, 1.0, 8], ["A", 3.0, 5.3, 2.0, 2.7, -110, 110]] },
        "c": { w: 5.2, g: [["A", 2.9, 5.3, 2.0, 2.7, 40, 320]] },
        "d": { w: 5.6, g: [["L", 4.6, 0.2, 4.6, 8], ["A", 2.6, 5.3, 2.0, 2.7, 70, 290]] },
        "e": { w: 5.4, g: [["A", 2.8, 5.3, 2.1, 2.7, 30, 355], ["L", 0.8, 5.2, 4.9, 5.2]] },
        "f": { w: 3.8, g: [["L", 1.9, 1.6, 1.9, 8], ["A", 2.9, 1.6, 1.0, 1.4, 180, 320], ["L", 0.6, 2.8, 3.4, 2.8]] },
        "g": { w: 5.6, g: [["O", 2.7, 5.2, 1.9, 2.5, 14], ["L", 4.6, 2.7, 4.6, 8.2], ["A", 2.7, 8.2, 1.9, 1.6, 15, 165]] },
        "h": { w: 5.4, g: [["L", 1.0, 0.2, 1.0, 8], ["A", 2.8, 4.4, 1.8, 1.7, 180, 360], ["L", 4.6, 4.4, 4.6, 8]] },
        "i": { w: 2.4, g: [["R", 0.9, 0.4, 0.7, 0.9], ["L", 1.2, 2.7, 1.2, 8]] },
        "j": { w: 2.8, g: [["R", 1.3, 0.4, 0.7, 0.9], ["L", 1.6, 2.7, 1.6, 8.3], ["A", 0.7, 8.3, 0.9, 1.4, 0, 150]] },
        "k": { w: 5.0, g: [["L", 1.0, 0.2, 1.0, 8], ["L", 4.4, 2.7, 1.1, 5.5], ["L", 2.1, 4.7, 4.6, 8]] },
        "l": { w: 2.4, g: [["L", 1.2, 0.2, 1.2, 8]] },
        "m": { w: 8.2, g: [["L", 0.9, 2.7, 0.9, 8], ["A", 2.5, 4.3, 1.6, 1.6, 180, 360], ["L", 4.1, 4.3, 4.1, 8], ["A", 5.7, 4.3, 1.6, 1.6, 180, 360], ["L", 7.3, 4.3, 7.3, 8]] },
        "n": { w: 5.4, g: [["L", 1.0, 2.7, 1.0, 8], ["A", 2.8, 4.4, 1.8, 1.7, 180, 360], ["L", 4.6, 4.4, 4.6, 8]] },
        "o": { w: 5.6, g: [["O", 2.8, 5.3, 2.0, 2.7, 14]] },
        "p": { w: 5.6, g: [["L", 1.0, 2.7, 1.0, 9.8], ["A", 3.0, 5.3, 2.0, 2.7, -110, 110]] },
        "q": { w: 5.6, g: [["L", 4.6, 2.7, 4.6, 9.8], ["A", 2.6, 5.3, 2.0, 2.7, 70, 290]] },
        "r": { w: 3.8, g: [["L", 1.0, 2.7, 1.0, 8], ["A", 2.5, 4.2, 1.5, 1.5, 180, 325]] },
        "s": { w: 4.8, g: [["A", 2.5, 3.9, 1.5, 1.2, 130, 335], ["L", 1.2, 4.7, 3.6, 5.9], ["A", 2.4, 6.7, 1.6, 1.3, -40, 165]] },
        "t": { w: 3.8, g: [["L", 1.8, 0.9, 1.8, 6.7], ["A", 2.6, 6.7, 0.8, 1.3, 30, 180], ["L", 0.5, 2.7, 3.3, 2.7]] },
        "u": { w: 5.4, g: [["L", 1.0, 2.7, 1.0, 6.2], ["A", 2.8, 6.2, 1.8, 1.8, 0, 180], ["L", 4.6, 2.7, 4.6, 8]] },
        "v": { w: 5.2, g: [["L", 0.6, 2.7, 2.6, 8], ["L", 2.6, 8, 4.6, 2.7]] },
        "w": { w: 7.4, g: [["L", 0.6, 2.7, 2.0, 8], ["L", 2.0, 8, 3.7, 3.8], ["L", 3.7, 3.8, 5.4, 8], ["L", 5.4, 8, 6.8, 2.7]] },
        "x": { w: 5.0, g: [["L", 0.6, 2.7, 4.4, 8], ["L", 4.4, 2.7, 0.6, 8]] },
        "y": { w: 5.2, g: [["L", 0.6, 2.7, 2.6, 7.6], ["L", 4.6, 2.7, 1.7, 9.8]] },
        "z": { w: 4.8, g: [["L", 0.7, 2.7, 4.1, 2.7], ["L", 4.1, 2.7, 0.7, 8], ["L", 0.7, 8, 4.2, 8]] },

        "0": { w: 6.0, g: [["O", 3.0, 4.1, 2.2, 3.9, 14], ["L", 1.6, 6.6, 4.4, 1.6]] },
        "1": { w: 4.4, g: [["L", 2.5, 0.2, 2.5, 8], ["L", 1.0, 1.6, 2.5, 0.2], ["L", 1.0, 8, 4.0, 8]] },
        "2": { w: 5.8, g: [["A", 2.9, 2.2, 2.0, 2.0, 185, 390], ["L", 4.7, 3.2, 0.8, 8], ["L", 0.8, 8, 5.1, 8]] },
        "3": { w: 5.8, g: [["A", 2.8, 2.1, 2.0, 1.9, 200, 450], ["L", 2.2, 4.0, 3.2, 4.0], ["A", 2.9, 6.0, 2.1, 2.0, -90, 155]] },
        "4": { w: 6.0, g: [["L", 4.3, 0.2, 4.3, 8], ["L", 4.3, 0.2, 0.7, 5.6], ["L", 0.7, 5.6, 5.4, 5.6]] },
        "5": { w: 5.8, g: [["L", 4.8, 0.2, 1.3, 0.2], ["L", 1.3, 0.2, 1.1, 3.7], ["A", 2.9, 5.7, 2.1, 2.3, -110, 145]] },
        "6": { w: 5.8, g: [["A", 3.1, 4.1, 2.2, 3.9, 90, 325], ["O", 3.0, 5.7, 2.1, 2.3, 14]] },
        "7": { w: 5.6, g: [["L", 0.6, 0.2, 5.0, 0.2], ["L", 5.0, 0.2, 2.0, 8]] },
        "8": { w: 6.0, g: [["O", 3.0, 2.1, 1.9, 1.9, 12], ["O", 3.0, 6.0, 2.2, 2.0, 14]] },
        "9": { w: 5.8, g: [["O", 2.8, 2.5, 2.1, 2.3, 14], ["A", 2.8, 4.1, 2.2, 3.9, -90, 145]] },

        "!": { w: 2.6, g: [["L", 1.3, 0.2, 1.3, 5.6], ["R", 0.9, 7.0, 0.8, 1.0]] },
        "?": { w: 5.2, g: [["A", 2.6, 2.0, 1.8, 1.8, 185, 420], ["L", 2.6, 3.8, 2.6, 5.6], ["R", 2.2, 7.0, 0.8, 1.0]] },
        ".": { w: 2.4, g: [["R", 0.8, 7.0, 0.8, 1.0]] },
        ",": { w: 2.4, g: [["R", 0.8, 7.0, 0.8, 1.0], ["L", 1.4, 7.8, 0.7, 9.2]] },
        ":": { w: 2.4, g: [["R", 0.8, 3.0, 0.8, 1.0], ["R", 0.8, 7.0, 0.8, 1.0]] },
        ";": { w: 2.4, g: [["R", 0.8, 3.0, 0.8, 1.0], ["R", 0.8, 7.0, 0.8, 1.0], ["L", 1.4, 7.8, 0.7, 9.2]] },
        "-": { w: 4.2, g: [["L", 0.7, 4.6, 3.5, 4.6]] },
        "+": { w: 5.4, g: [["L", 0.7, 4.6, 4.7, 4.6], ["L", 2.7, 2.6, 2.7, 6.6]] },
        "/": { w: 4.4, g: [["L", 0.7, 8.2, 3.7, 0.2]] },
        "(": { w: 3.4, g: [["A", 3.4, 4.4, 2.0, 4.4, 110, 250]] },
        ")": { w: 3.4, g: [["A", 0.0, 4.4, 2.0, 4.4, -70, 70]] },
        "&": { w: 6.4, g: [["O", 2.5, 2.0, 1.4, 1.7, 12], ["A", 2.6, 5.9, 2.0, 2.1, 45, 315], ["L", 2.0, 3.5, 5.6, 8.0]] },
        "#": { w: 6.2, g: [["L", 2.2, 0.4, 1.4, 7.8], ["L", 4.8, 0.4, 4.0, 7.8], ["L", 0.6, 2.8, 5.6, 2.8], ["L", 0.4, 5.4, 5.4, 5.4]] },
        "@": { w: 7.4, g: [["A", 3.7, 4.3, 3.1, 3.7, 25, 355], ["O", 3.7, 4.4, 1.4, 1.7, 10], ["L", 5.1, 2.7, 5.1, 6.0]] }
    };

    function drawThickLine(x0, y0, x1, y1, thickness, col) {
        if (thickness <= 1.2) {
            System.drawLine(Math.round(x0), Math.round(y0), Math.round(x1), Math.round(y1), col);
            return;
        }
        var dx = x1 - x0, dy = y1 - y0;
        var len = Math.sqrt(dx * dx + dy * dy);
        if (len < 0.01) {
            System.fillCircle(Math.round(x0), Math.round(y0), Math.max(1, Math.floor(thickness * 0.5)), col);
            return;
        }
        var r = thickness * 0.5;
        var nx = (-dy / len) * r;
        var ny = (dx / len) * r;
        var ax = Math.round(x0 + nx), ay = Math.round(y0 + ny);
        var bx = Math.round(x0 - nx), by = Math.round(y0 - ny);
        var cx = Math.round(x1 - nx), cy = Math.round(y1 - ny);
        var dx2 = Math.round(x1 + nx), dy2 = Math.round(y1 + ny);
        System.fillTriangle(ax, ay, bx, by, cx, cy, col);
        System.fillTriangle(ax, ay, cx, cy, dx2, dy2, col);
        var capR = Math.floor(r);
        if (capR >= 1) {
            System.fillCircle(Math.round(x0), Math.round(y0), capR, col);
            System.fillCircle(Math.round(x1), Math.round(y1), capR, col);
        }
    }

    function drawGeistGlyph(ch, ox, oy, sizePx, weightMult, col) {
        var def = GEIST[ch] || GEIST[" "];
        var sc = sizePx / 10.0;
        var stroke = Math.max(1.0, sizePx * 0.095 * weightMult);
        var cmds = def.g;
        for (var i = 0; i < cmds.length; i++) {
            var c = cmds[i];
            var op = c[0];
            if (op === "L") {
                drawThickLine(ox + c[1] * sc, oy + c[2] * sc, ox + c[3] * sc, oy + c[4] * sc, stroke, col);
            } else if (op === "R") {
                var rw = Math.max(1, Math.round(c[3] * sc * (0.9 + 0.1 * weightMult)));
                var rh = Math.max(1, Math.round(c[4] * sc * (0.9 + 0.1 * weightMult)));
                System.fillRect(Math.round(ox + c[1] * sc), Math.round(oy + c[2] * sc), rw, rh, col);
            } else if (op === "O") {
                var segs = c[5] || 12;
                var px = ox + (c[1] + c[3]) * sc;
                var py = oy + c[2] * sc;
                for (var s = 1; s <= segs; s++) {
                    var a = (s / segs) * Math.PI * 2;
                    var nx = ox + (c[1] + Math.cos(a) * c[3]) * sc;
                    var ny = oy + (c[2] + Math.sin(a) * c[4]) * sc;
                    drawThickLine(px, py, nx, ny, stroke, col);
                    px = nx; py = ny;
                }
            } else if (op === "A") {
                var a0 = c[5] * Math.PI / 180;
                var a1 = c[6] * Math.PI / 180;
                var steps = Math.max(6, Math.round(Math.abs(c[6] - c[5]) / 24));
                var apx = ox + (c[1] + Math.cos(a0) * c[3]) * sc;
                var apy = oy + (c[2] + Math.sin(a0) * c[4]) * sc;
                for (var st = 1; st <= steps; st++) {
                    var ang = a0 + (a1 - a0) * (st / steps);
                    var anx = ox + (c[1] + Math.cos(ang) * c[3]) * sc;
                    var any = oy + (c[2] + Math.sin(ang) * c[4]) * sc;
                    drawThickLine(apx, apy, anx, any, stroke, col);
                    apx = anx; apy = any;
                }
            }
        }
        return def.w * sc;
    }

    function measureGeistText(text, sizePx) {
        var sc = sizePx / 10.0;
        var total = 0;
        for (var i = 0; i < text.length; i++) {
            var def = GEIST[text.charAt(i)] || GEIST[" "];
            total += def.w * sc;
        }
        return total;
    }

    function drawGeistText(text, x, y, sizePx, weightMult, col) {
        var cx = x;
        for (var i = 0; i < text.length; i++) {
            cx += drawGeistGlyph(text.charAt(i), cx, y, sizePx, weightMult, col);
        }
        return cx - x;
    }

    function getWeightMult(idx) {
        if (idx === 0) return 0.78; // Regular
        if (idx === 1) return 1.05; // Medium
        return 1.38;                // Bold
    }

    // =========================================================================
    // UI RENDERING
    // =========================================================================
    function addBtn(x, y, w, h, label, act, active, isDanger) {
        var th = THEMES[themeIdx];
        var bg = isDanger ? th.danger : (active ? th.accent : th.surfaceHi);
        var fg = (active || isDanger) ? th.accentText : th.fg;
        var bd = active ? th.accent : th.border;
        System.fillRoundRect(x, y, w, h, 4, bg);
        System.drawRoundRect(x, y, w, h, 4, bd);
        System.setTextColor(fg, bg);
        var tx = x + Math.max(2, Math.floor((w - label.length * 6) / 2));
        var ty = y + Math.floor((h - 8) / 2);
        System.drawString(label, tx, ty, 1);
        hitRegions.push({ x: x, y: y, w: w, h: h, act: act });
    }

    function renderUI() {
        var th = THEMES[themeIdx];
        hitRegions = [];

        if (USE_SPRITE) {
            System.bindSprite(true);
        }
        System.fillScreen(th.bg);

        // 1. Top Header Bar (26px)
        System.fillRect(0, 0, SW, 26, th.surface);
        System.drawFastHLine(0, 26, SW, th.border);
        drawGeistText("Geist Sans", 8, 5, 16, 1.25, th.fg);

        // Tabs + Theme + Close
        var tabW = IS_LANDSCAPE ? 52 : 42;
        var closeX = SW - 26;
        var thmX = closeX - 40;
        addBtn(thmX, 3, 36, 20, th.name, "THEME", false, false);
        addBtn(closeX, 3, 22, 20, "X", "EXIT", false, true);

        var tStart = IS_LANDSCAPE ? 102 : 90;
        addBtn(tStart, 3, tabW, 20, "Spec", "TAB_0", activeTab === TAB_SPECIMEN, false);
        addBtn(tStart + tabW + 3, 3, tabW, 20, "Glyph", "TAB_1", activeTab === TAB_GLYPHS, false);
        addBtn(tStart + (tabW + 3) * 2, 3, tabW, 20, "Type", "TAB_2", activeTab === TAB_TESTER, false);

        // 2. Content Area (y = 32 .. SH - 22)
        if (activeTab === TAB_SPECIMEN) {
            // Hero Card
            System.fillRoundRect(8, 32, SW - 16, 56, 6, th.surface);
            System.drawRoundRect(8, 32, SW - 16, 56, 6, th.border);
            drawGeistText("Geist Sans", 16, 38, 30, 1.32, th.fg);
            System.setTextColor(th.muted, th.surface);
            System.drawString("Geometric Neo-Grotesque  |  Vercel", 18, 72, 1);

            // Weight Showcase Cards
            var cardY = 94;
            var cardH = IS_LANDSCAPE ? 36 : 46;
            var specs = [
                { tag: "REG", mult: 0.78, sample: "AaBbCc  KryonOS 4.0", sz: 18 },
                { tag: "MED", mult: 1.05, sample: "The quick brown fox", sz: 18 },
                { tag: "BLD", mult: 1.38, sample: "0123456789  !@#&", sz: 18 }
            ];
            for (var si = 0; si < specs.length; si++) {
                var sp = specs[si];
                var cy = cardY + si * (cardH + 5);
                if (cy + cardH > SH - 24) break;
                System.fillRoundRect(8, cy, SW - 16, cardH, 5, th.surface);
                System.drawRoundRect(8, cy, SW - 16, cardH, 5, th.border);

                System.fillRoundRect(14, cy + 8, 28, 16, 3, th.accent);
                System.setTextColor(th.accentText, th.accent);
                System.drawString(sp.tag, 19, cy + 12, 1);

                drawGeistText(sp.sample, 50, cy + Math.floor((cardH - sp.sz) / 2), sp.sz, sp.mult, th.fg);
            }
        } else if (activeTab === TAB_GLYPHS) {
            // Left: Enlarged Inspector Card, Right/Bottom: Grid
            var inspW = IS_LANDSCAPE ? 104 : SW - 16;
            var inspH = IS_LANDSCAPE ? (SH - 58) : 76;
            System.fillRoundRect(8, 32, inspW, inspH, 6, th.surface);
            System.drawRoundRect(8, 32, inspW, inspH, 6, th.border);

            var selCh = GLYPH_CHARS.charAt(selectedGlyphIdx);
            var bigSz = IS_LANDSCAPE ? 62 : 48;
            var gw = measureGeistText(selCh, bigSz);
            var gx = 8 + Math.floor((inspW - gw) / 2);
            var gy = 32 + (IS_LANDSCAPE ? 26 : 8);
            drawGeistText(selCh, gx, gy, bigSz, getWeightMult(weightIdx), th.fg);

            var gDef = GEIST[selCh] || GEIST[" "];
            System.setTextColor(th.muted, th.surface);
            if (IS_LANDSCAPE) {
                System.drawString("Glyph: '" + selCh + "'", 16, 126, 1);
                System.drawString("Adv W: " + gDef.w.toFixed(1), 16, 140, 1);
                System.drawString("Weight: " + weights[weightIdx], 16, 154, 1);
                addBtn(16, 174, inspW - 16, 22, "Weight: " + weights[weightIdx], "WEIGHT", false, false);
            } else {
                System.drawString("Glyph '" + selCh + "'  |  Adv " + gDef.w.toFixed(1), 120, 48, 1);
                addBtn(120, 68, 96, 22, "Wt: " + weights[weightIdx], "WEIGHT", false, false);
            }

            // Glyph Grid
            var gridX = IS_LANDSCAPE ? (8 + inspW + 6) : 8;
            var gridY = IS_LANDSCAPE ? 32 : (32 + inspH + 6);
            var gridW = SW - gridX - 8;
            var gridH = SH - gridY - 24;
            var cols = IS_LANDSCAPE ? 8 : 9;
            var cellW = Math.floor(gridW / cols);
            var cellH = Math.floor(gridH / Math.ceil(GLYPH_CHARS.length / cols));
            if (cellH > 22) cellH = 22;

            for (var gi = 0; gi < GLYPH_CHARS.length; gi++) {
                var gr = Math.floor(gi / cols);
                var gc = gi % cols;
                var cx = gridX + gc * cellW;
                var cy2 = gridY + gr * cellH;
                if (cy2 + cellH > SH - 22) break;
                var isSel = (gi === selectedGlyphIdx);
                var cbg = isSel ? th.accent : th.surface;
                System.fillRoundRect(cx + 1, cy2 + 1, cellW - 2, cellH - 2, 3, cbg);
                var ch = GLYPH_CHARS.charAt(gi);
                var chw = measureGeistText(ch, 11);
                drawGeistText(ch, cx + Math.floor((cellW - chw) / 2), cy2 + Math.floor((cellH - 11) / 2), 11, 1.0, isSel ? th.accentText : th.fg);
                hitRegions.push({ x: cx, y: cy2, w: cellW, h: cellH, act: "GLYPH", idx: gi });
            }
        } else if (activeTab === TAB_TESTER) {
            // Controls Strip
            addBtn(8, 32, 76, 22, "Wt: " + weights[weightIdx], "WEIGHT", false, false);
            addBtn(88, 32, 26, 22, "-", "SZ_DN", false, false);
            addBtn(118, 32, 26, 22, "+", "SZ_UP", false, false);
            addBtn(148, 32, 62, 22, "Preset", "PRESET", false, false);
            addBtn(214, 32, 52, 22, "Clear", "CLEAR", false, false);

            // Live Render Canvas
            var boxY = 60;
            var boxH = SH - boxY - 26;
            System.fillRoundRect(8, boxY, SW - 16, boxH, 6, th.surface);
            System.drawRoundRect(8, boxY, SW - 16, boxH, 6, th.border);

            System.setTextColor(th.muted, th.surface);
            System.drawString(sampleSize + "px  |  " + weights[weightIdx] + "  |  Type on keyboard", 16, boxY + 6, 1);

            var txt = customText.length > 0 ? customText : "Type something...";
            var tCol = customText.length > 0 ? th.fg : th.muted;
            // Word-wrap / line-wrap cleanly inside canvas
            var maxW = SW - 36;
            var lineY = boxY + 24;
            var curLine = "";
            for (var ci = 0; ci < txt.length; ci++) {
                var ch2 = txt.charAt(ci);
                var testLine = curLine + ch2;
                if (measureGeistText(testLine, sampleSize) > maxW && curLine.length > 0) {
                    drawGeistText(curLine, 16, lineY, sampleSize, getWeightMult(weightIdx), tCol);
                    lineY += Math.round(sampleSize * 1.25);
                    curLine = ch2;
                    if (lineY + sampleSize > boxY + boxH - 4) break;
                } else {
                    curLine = testLine;
                }
            }
            if (curLine.length > 0 && lineY + sampleSize <= boxY + boxH) {
                drawGeistText(curLine, 16, lineY, sampleSize, getWeightMult(weightIdx), tCol);
            }
        }

        // 3. Footer Bar
        System.fillRect(0, SH - 20, SW, 20, th.surface);
        System.drawFastHLine(0, SH - 20, SW, th.border);
        System.setTextColor(th.muted, th.surface);
        System.drawString("[Tabs] Switch  [Theme] Dark/Light  [ESC/X] Exit", 8, SH - 14, 1);

        if (USE_SPRITE) {
            System.bindSprite(false);
            System.pushSprite(0, 0);
        }
    }

    // =========================================================================
    // INPUT HANDLING
    // =========================================================================
    function handleAction(rg) {
        if (rg.act === "EXIT") {
            running = false;
        } else if (rg.act === "THEME") {
            themeIdx = (themeIdx + 1) % THEMES.length;
            dirty = true;
        } else if (rg.act === "TAB_0") {
            activeTab = TAB_SPECIMEN;
            dirty = true;
        } else if (rg.act === "TAB_1") {
            activeTab = TAB_GLYPHS;
            dirty = true;
        } else if (rg.act === "TAB_2") {
            activeTab = TAB_TESTER;
            dirty = true;
        } else if (rg.act === "WEIGHT") {
            weightIdx = (weightIdx + 1) % weights.length;
            dirty = true;
        } else if (rg.act === "SZ_UP") {
            sampleSize = Math.min(44, sampleSize + 4);
            dirty = true;
        } else if (rg.act === "SZ_DN") {
            sampleSize = Math.max(12, sampleSize - 4);
            dirty = true;
        } else if (rg.act === "PRESET") {
            presetIdx = (presetIdx + 1) % presetPhrases.length;
            customText = presetPhrases[presetIdx];
            dirty = true;
        } else if (rg.act === "CLEAR") {
            customText = "";
            dirty = true;
        } else if (rg.act === "GLYPH") {
            selectedGlyphIdx = rg.idx;
            dirty = true;
        }
    }

    var touchWasDown = false;
    function pollInputs() {
        // 1. Touch
        if (System.getTouch) {
            var t = System.getTouch();
            if (t && t.touched) {
                if (!touchWasDown) {
                    touchWasDown = true;
                    for (var i = hitRegions.length - 1; i >= 0; i--) {
                        var rg = hitRegions[i];
                        if (t.x >= rg.x && t.x <= rg.x + rg.w && t.y >= rg.y && t.y <= rg.y + rg.h) {
                            handleAction(rg);
                            break;
                        }
                    }
                }
            } else {
                touchWasDown = false;
            }
        }

        // 2. Keyboard
        if (HAS_KBD) {
            while (true) {
                var ev = Keyboard.getEvent();
                if (!ev) break;
                var nm = ev.name || "";
                var ch = ev.char || "";
                if (nm === "ESC" || (activeTab !== TAB_TESTER && (ch === "q" || ch === "Q"))) {
                    running = false;
                    return;
                }
                if (activeTab === TAB_TESTER) {
                    if (nm === "BACKSPACE" || ch === "\b") {
                        if (customText.length > 0) {
                            customText = customText.substring(0, customText.length - 1);
                            dirty = true;
                        }
                    } else if (nm === "TAB") {
                        activeTab = TAB_SPECIMEN;
                        dirty = true;
                    } else if (ch && ch.length === 1 && GEIST[ch]) {
                        if (customText.length < 40) {
                            customText += ch;
                            dirty = true;
                        }
                    }
                } else {
                    if (nm === "LEFT") {
                        if (activeTab === TAB_GLYPHS) {
                            selectedGlyphIdx = (selectedGlyphIdx + GLYPH_CHARS.length - 1) % GLYPH_CHARS.length;
                        } else {
                            activeTab = (activeTab + 2) % 3;
                        }
                        dirty = true;
                    } else if (nm === "RIGHT") {
                        if (activeTab === TAB_GLYPHS) {
                            selectedGlyphIdx = (selectedGlyphIdx + 1) % GLYPH_CHARS.length;
                        } else {
                            activeTab = (activeTab + 1) % 3;
                        }
                        dirty = true;
                    } else if (nm === "TAB" || ch === " ") {
                        activeTab = (activeTab + 1) % 3;
                        dirty = true;
                    } else if (ch === "t" || ch === "T") {
                        themeIdx = (themeIdx + 1) % THEMES.length;
                        dirty = true;
                    } else if (ch === "w" || ch === "W") {
                        weightIdx = (weightIdx + 1) % weights.length;
                        dirty = true;
                    }
                }
            }
        }

        // 3. Trackball
        if (HAS_TB && typeof Trackball.getDelta === "function") {
            var d = Trackball.getDelta();
            if (d && (Math.abs(d.dx) >= 2 || Math.abs(d.dy) >= 2)) {
                if (activeTab === TAB_GLYPHS) {
                    var step = (Math.abs(d.dx) >= Math.abs(d.dy)) ? (d.dx > 0 ? 1 : -1) : (d.dy > 0 ? 8 : -8);
                    selectedGlyphIdx = (selectedGlyphIdx + step + GLYPH_CHARS.length) % GLYPH_CHARS.length;
                } else {
                    activeTab = (activeTab + (d.dx >= 0 ? 1 : 2)) % 3;
                }
                dirty = true;
            }
            if (typeof Trackball.isClicked === "function" && Trackball.isClicked()) {
                weightIdx = (weightIdx + 1) % weights.length;
                dirty = true;
            }
        }
    }

    // =========================================================================
    // MAIN LOOP
    // =========================================================================
    while (running) {
        pollInputs();
        if (!running) break;
        if (dirty) {
            dirty = false;
            renderUI();
        }
        System.delay(20);
    }

    if (USE_SPRITE) {
        System.deleteSprite();
    }
})();
