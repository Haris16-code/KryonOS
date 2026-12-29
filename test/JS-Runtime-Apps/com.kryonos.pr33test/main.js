// PR #33 Hardware Verification App (JS / Duktape ES5)

var C_BG      = 0x0821;
var C_PANEL   = 0x10C3;
var C_CARD    = 0x18E4;
var C_BORDER  = 0x3186;
var C_TEXT    = 0xFFFF;
var C_MUTED   = 0x94B2;
var C_CYAN    = 0x07FF;
var C_GREEN   = 0x07E0;
var C_DKGREEN = 0x0320;
var C_AMBER   = 0xFD20;
var C_BLUE    = 0x1B3F;

var sw = System.screenWidth();
var sh = System.screenHeight();
var hasSprite = System.createSprite(sw, sh);
if (hasSprite) System.bindSprite(true);

var osVer = System.getOSVersion();
var status = "Tap a button or press 1-4";
var randMs = 0;
var micLvl = 0;
var rgbOn = false;
var prevTouch = false;

var m = 8;
var btnW = Math.floor((sw - m * 2 - 6) / 2);
var btnH = 34;
var row1Y = sh - btnH * 2 - 12;
var row2Y = sh - btnH - 6;

function hit(tx, ty, x, y, w, h) {
    return tx >= x && tx <= x + w && ty >= y && ty <= y + h;
}

while (true) {
    var action = 0;
    var t = System.getTouch();
    if (t && t.pressed) {
        if (!prevTouch) {
            if (hit(t.x, t.y, m, row1Y, btnW, btnH)) action = 1;
            else if (hit(t.x, t.y, m + btnW + 6, row1Y, btnW, btnH)) action = 2;
            else if (hit(t.x, t.y, m, row2Y, btnW, btnH)) action = 3;
            else if (hit(t.x, t.y, m + btnW + 6, row2Y, btnW, btnH)) action = 4;
        }
        prevTouch = true;
    } else {
        prevTouch = false;
    }

    if (Keyboard.hasKey()) {
        var k = Keyboard.getKey();
        if (k === "1" || k === 49) action = 1;
        else if (k === "2" || k === 50) action = 2;
        else if (k === "3" || k === 51) action = 3;
        else if (k === "4" || k === 52) action = 4;
    }

    if (action === 1) {
        Speaker.playBeep("click");
        System.delay(120);
        Speaker.playTone(880, 400, 100);
        status = "Played click + 880Hz tone";
    } else if (action === 2) {
        System.notify("PR #33 JS", "Notification sound check", "", 2000, true);
        status = "Sent notification with sound";
    } else if (action === 3) {
        var t0 = System.millis();
        var acc = 0;
        for (var i = 0; i < 5000; i++) {
            acc += FastMath.randomRange(0, 100);
        }
        randMs = System.millis() - t0;
        status = "5k randomRange: " + randMs + " ms";
    } else if (action === 4) {
        micLvl = Microphone.getLevel();
        rgbOn = !rgbOn;
        if (Device.hasRGB()) {
            Device.setRGB(0, rgbOn ? 200 : 0, rgbOn ? 255 : 0);
        }
        status = "Mic=" + micLvl + "% RGB=" + (rgbOn ? "ON" : "OFF");
    }

    System.fillScreen(C_BG);
    System.fillRect(0, 0, sw, 26, C_PANEL);
    System.drawFastHLine(0, 26, sw, C_CYAN);
    System.setTextColor(C_CYAN, C_PANEL);
    System.drawString("PR #33 Verify (JS)", m, 5, 2);
    System.setTextColor(C_MUTED, C_PANEL);
    System.drawString("v" + osVer, sw - 46, 9, 1);

    var sdMounted = FS.isSDMounted();
    var sdText = "SD: Not mounted";
    if (sdMounted) {
        var sdFreeGb = (FS.getFreeSpace("/sd") / (1024 * 1024 * 1024)).toFixed(2);
        var sdTotGb = (FS.getTotalSpace("/sd") / (1024 * 1024 * 1024)).toFixed(2);
        sdText = "SD: " + sdFreeGb + " / " + sdTotGb + " GB";
    }

    System.fillRoundRect(m, 32, sw - m * 2, row1Y - 38, 6, C_PANEL);
    System.drawRoundRect(m, 32, sw - m * 2, row1Y - 38, 6, C_BORDER);
    System.setTextColor(C_TEXT, C_PANEL);
    System.drawString(sdText, m + 10, 42, 1);
    System.setTextColor(C_AMBER, C_PANEL);
    System.drawString("Mic: " + micLvl + "%  |  RGB: " + (rgbOn ? "ON" : "OFF") + "  |  Rand: " + randMs + "ms", m + 10, 58, 1);
    System.setTextColor(C_GREEN, C_PANEL);
    System.drawString(status, m + 10, 76, 1);

    System.fillRoundRect(m, row1Y, btnW, btnH, 6, C_BLUE);
    System.setTextColor(C_TEXT, C_BLUE);
    System.drawString("1: 880Hz Tone", m + 12, row1Y + 11, 1);

    System.fillRoundRect(m + btnW + 6, row1Y, btnW, btnH, 6, C_CARD);
    System.drawRoundRect(m + btnW + 6, row1Y, btnW, btnH, 6, C_CYAN);
    System.setTextColor(C_CYAN, C_CARD);
    System.drawString("2: Notify Sound", m + btnW + 18, row1Y + 11, 1);

    System.fillRoundRect(m, row2Y, btnW, btnH, 6, C_CARD);
    System.drawRoundRect(m, row2Y, btnW, btnH, 6, C_AMBER);
    System.setTextColor(C_AMBER, C_CARD);
    System.drawString("3: FastRandom", m + 12, row2Y + 11, 1);

    System.fillRoundRect(m + btnW + 6, row2Y, btnW, btnH, 6, C_DKGREEN);
    System.drawRoundRect(m + btnW + 6, row2Y, btnW, btnH, 6, C_GREEN);
    System.setTextColor(C_TEXT, C_DKGREEN);
    System.drawString("4: Mic + RGB", m + btnW + 18, row2Y + 11, 1);

    if (hasSprite) System.pushSprite(0, 0);
    System.delay(30);
}

if (hasSprite) System.deleteSprite();
