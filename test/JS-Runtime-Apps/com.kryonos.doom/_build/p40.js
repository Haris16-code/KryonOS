
// =========================================================================
// 43. USER INTERFACE HELPERS
// =========================================================================
var tapNow = false, tapX = 0, tapY = 0;
var lastUiClickMs = 0;

function UI_update() {
    tapNow = Touch.consumeTap();
    tapX = Touch.px;
    tapY = Touch.py;
}

function uiButton(x, y, w, h, label, enabled, font) {
    var f = font || 2;
    var pressed = Touch.down && pointInRect(Touch.px, Touch.py, x, y, w, h);
    var body = pressed ? PAL[C_GOLD] : (enabled ? PAL[C_GRAY] : PAL[C_INK]);
    var light = pressed ? PAL[C_CREAM] : (enabled ? PAL[C_LTGRAY] : PAL[C_DKGRAY]);
    var dark = pressed ? PAL[C_BROWN] : PAL[C_DKGRAY];
    bevelPanel(x, y, w, h, body, light, dark);
    var th = (f === 4) ? 24 : (f === 2) ? 14 : 8;
    drawTextC(label, x + (w >> 1), y + ((h - th) >> 1),
        enabled ? (pressed ? PAL[C_BLACK] : PAL[C_WHITE]) : PAL[C_DKGRAY], f);
}

// Single-click trigger with 200ms hardware debounce and instant tap consumption.
// Prevents double-presses and contact bounce on physical touch screens and keyboards.
function uiClicked(x, y, w, h) {
    if (!tapNow) return false;
    var t = nowMs();
    if (t - lastUiClickMs < 200) return false;
    if (pointInRect(tapX, tapY, x, y, w, h)) {
        tapNow = false;             // Consume tap so no other button or frame re-entry triggers
        lastUiClickMs = t;
        if (Touch.clearLatches) Touch.clearLatches();
        return true;
    }
    return false;
}

function uiPanel(x, y, w, h, title) {
    bevelPanel(x, y, w, h, PAL[C_DKGRAY], PAL[C_GRAY], PAL[C_BLACK]);
    System.fillRect(x + 2, y + 2, w - 4, 15, PAL[C_MAROON]);
    System.fillRect(x + 2, y + 2, w - 4, 1, PAL[C_RED]);
    if (title) drawTextC(title, x + (w >> 1), y + 5, PAL[C_CREAM], 1);
}

// Big blocky "DOOM" title made from filled rectangles.
function UI_drawDoomLogo(cx, cy, sc) {
    var m = PAL[C_RED], h = PAL[C_BRIGHTRED], s = PAL[C_DKGRAY];
    // D
    System.fillRect(cx - 60 * sc, cy - 20 * sc, 14 * sc, 40 * sc, m);
    System.fillRect(cx - 60 * sc, cy - 20 * sc, 30 * sc, 6 * sc, m);
    System.fillRect(cx - 60 * sc, cy + 14 * sc, 30 * sc, 6 * sc, m);
    System.fillRect(cx - 36 * sc, cy - 14 * sc, 6 * sc, 28 * sc, m);
    System.fillRect(cx - 44 * sc, cy - 12 * sc, 8 * sc, 6 * sc, h);
    // two O's
    System.fillRect(cx - 24 * sc, cy - 20 * sc, 22 * sc, 6 * sc, m);
    System.fillRect(cx - 24 * sc, cy + 14 * sc, 22 * sc, 6 * sc, m);
    System.fillRect(cx - 24 * sc, cy - 20 * sc, 6 * sc, 40 * sc, m);
    System.fillRect(cx - 8 * sc, cy - 20 * sc, 6 * sc, 40 * sc, m);
    System.fillRect(cx - 16 * sc, cy - 10 * sc, 10 * sc, 10 * sc, s);
    System.fillRect(cx + 4 * sc, cy - 20 * sc, 22 * sc, 6 * sc, m);
    System.fillRect(cx + 4 * sc, cy + 14 * sc, 22 * sc, 6 * sc, m);
    System.fillRect(cx + 4 * sc, cy - 20 * sc, 6 * sc, 40 * sc, m);
    System.fillRect(cx + 20 * sc, cy - 20 * sc, 6 * sc, 40 * sc, m);
    System.fillRect(cx + 12 * sc, cy - 10 * sc, 10 * sc, 10 * sc, s);
    // M
    System.fillRect(cx + 30 * sc, cy - 20 * sc, 6 * sc, 40 * sc, m);
    System.fillRect(cx + 52 * sc, cy - 20 * sc, 6 * sc, 40 * sc, m);
    System.fillRect(cx + 30 * sc, cy - 20 * sc, 28 * sc, 5 * sc, m);
    System.fillRect(cx + 38 * sc, cy - 16 * sc, 6 * sc, 14 * sc, m);
    System.fillRect(cx + 44 * sc, cy - 16 * sc, 6 * sc, 14 * sc, m);
}

// =========================================================================
// 44. TITLE SCREEN
// =========================================================================
function Screen_title(dt) {
    System.fillRect(0, 0, SCREEN_W, SCREEN_H, PAL[C_INK]);
    var y, cx = SCREEN_W >> 1;
    for (y = 0; y < SCREEN_H; y += 8) {
        System.fillRect(0, y, SCREEN_W, 4, (y & 16) ? PAL[C_MAROON] : PAL[C_DKRED]);
    }

    var btnW = Math.min(220, SCREEN_W - 30);
    var btnX = (SCREEN_W - btnW) >> 1;

    if (IS_LANDSCAPE) {
        // LilyGO T-Deck Plus (320x240 landscape)
        System.fillRect(0, 30, SCREEN_W, 190, PAL[C_BLACK]);
        System.fillRect(0, 30, SCREEN_W, 2, PAL[C_MAROON]);
        UI_drawDoomLogo(cx, 44, 1);
        drawTextC("K R Y O N O S   E D I T I O N", cx, 74, PAL[C_LTGOLD], 1);
        System.fillRect(cx - 70, 84, 140, 1, PAL[C_MAROON]);

        uiButton(btnX, 94, btnW, 28, "NEW GAME", true, 2);
        uiButton(btnX, 126, btnW, 26, "SKILL: " + SKILL_NAME[Save.data.skill], true, 1);

        var halfW = (btnW - 6) >> 1;
        uiButton(btnX, 156, halfW, 26, "OPTIONS", true, 1);
        uiButton(btnX + halfW + 6, 156, halfW, 26, "HI-SCORES", true, 1);
        uiButton(btnX, 186, btnW, 26, "EXIT TO KRYONOS", true, 1);

        if (uiClicked(btnX, 94, btnW, 28)) { Play_sound(SND_MENU); return "LEVELS"; }
        if (uiClicked(btnX, 126, btnW, 26)) { Play_sound(SND_MENU); return "SKILL"; }
        if (uiClicked(btnX, 156, halfW, 26)) { Play_sound(SND_MENU); return "OPTIONS"; }
        if (uiClicked(btnX + halfW + 6, 156, halfW, 26)) { Play_sound(SND_MENU); return "SCORES"; }
        if (uiClicked(btnX, 186, btnW, 26)) { Play_sound(SND_MENU); return "EXIT"; }
    } else {
        // Portrait Board (240x320)
        System.fillRect(0, 60, SCREEN_W, 200, PAL[C_BLACK]);
        System.fillRect(0, 60, SCREEN_W, 2, PAL[C_MAROON]);
        UI_drawDoomLogo(cx, 92, 1);
        drawTextC("K R Y O N O S   E D I T I O N", cx, 126, PAL[C_LTGOLD], 1);
        System.fillRect(cx - 60, 140, 120, 1, PAL[C_MAROON]);

        uiButton(btnX, 156, btnW, 34, "NEW GAME", true, 2);
        uiButton(btnX, 196, btnW, 34, "SKILL: " + SKILL_NAME[Save.data.skill], true, 1);
        var hW = (btnW - 8) >> 1;
        uiButton(btnX, 234, hW, 30, "OPTIONS", true, 1);
        uiButton(btnX + hW + 8, 234, hW, 30, "HI-SCORES", true, 1);
        uiButton(btnX, 274, btnW, 34, "EXIT TO KRYONOS", true, 1);

        if (uiClicked(btnX, 156, btnW, 34)) { Play_sound(SND_MENU); return "LEVELS"; }
        if (uiClicked(btnX, 196, btnW, 34)) { Play_sound(SND_MENU); return "SKILL"; }
        if (uiClicked(btnX, 234, hW, 30)) { Play_sound(SND_MENU); return "OPTIONS"; }
        if (uiClicked(btnX + hW + 8, 234, hW, 30)) { Play_sound(SND_MENU); return "SCORES"; }
        if (uiClicked(btnX, 274, btnW, 34)) { Play_sound(SND_MENU); return "EXIT"; }
    }

    // Keyboard & Trackball menu navigation
    if (typeof Keyboard !== "undefined" && Keyboard.getKey) {
        var mk = Keyboard.getKey();
        if (mk === " " || mk === "\r" || mk === "\n") { Play_sound(SND_MENU); return "LEVELS"; }
        if (mk === "o" || mk === "O") { Play_sound(SND_MENU); return "OPTIONS"; }
        if (mk === "s" || mk === "S") { Play_sound(SND_MENU); return "SKILL"; }
        if (mk === "\x1b" || mk === "q" || mk === "Q") { Play_sound(SND_MENU); return "EXIT"; }
    }
    if (typeof Trackball !== "undefined" && Trackball.isClicked && Trackball.isClicked()) {
        Play_sound(SND_MENU); return "LEVELS";
    }
    return null;
}

// =========================================================================
// 45. SKILL SELECT
// =========================================================================
function Screen_skill(dt) {
    System.fillRect(0, 0, SCREEN_W, SCREEN_H, PAL[C_BLACK]);
    var panW = Math.min(290, SCREEN_W - 12);
    var panX = (SCREEN_W - panW) >> 1;
    var btnW = Math.min(260, SCREEN_W - 24);
    var btnX = (SCREEN_W - btnW) >> 1;

    if (IS_LANDSCAPE) {
        uiPanel(panX, 4, panW, 26, "CHOOSE YOUR SKILL");
        var i, y, bH = 26;
        for (i = 0; i < 5; i++) {
            y = 36 + i * 32;
            uiButton(btnX, y, btnW, bH, SKILL_NAME[i], true, 1);
            if (Save.data.skill === i) {
                System.drawRect(btnX - 2, y - 2, btnW + 4, bH + 4, PAL[C_LTGOLD]);
            }
            if (uiClicked(btnX, y, btnW, bH)) {
                Save.data.skill = i;
                Save.save();
                Play_sound(SND_MENU);
                return "TITLE";
            }
        }
        uiButton(btnX, 202, 100, 26, "< BACK", true, 1);
        if (uiClicked(btnX, 202, 100, 26)) { Play_sound(SND_MENU); return "TITLE"; }
    } else {
        uiPanel(panX, 8, panW, 56, "CHOOSE YOUR SKILL");
        var i, y;
        for (i = 0; i < 5; i++) {
            y = 74 + i * 38;
            uiButton(btnX, y, btnW, 32, SKILL_NAME[i], true, 1);
            if (Save.data.skill === i) {
                System.drawRect(btnX - 2, y - 2, btnW + 4, 36, PAL[C_LTGOLD]);
            }
            if (uiClicked(btnX, y, btnW, 32)) {
                Save.data.skill = i;
                Save.save();
                Play_sound(SND_MENU);
                return "TITLE";
            }
        }
        uiButton(btnX, 276, 100, 30, "< BACK", true, 1);
        if (uiClicked(btnX, 276, 100, 30)) { Play_sound(SND_MENU); return "TITLE"; }
    }

    if (typeof Keyboard !== "undefined" && Keyboard.getKey) {
        var sk = Keyboard.getKey();
        if (sk === "\x1b" || sk === "\b" || sk === "b" || sk === "B") { Play_sound(SND_MENU); return "TITLE"; }
        if (sk >= "1" && sk <= "5") {
            Save.data.skill = (sk.charCodeAt(0) - 49);
            Save.save();
            Play_sound(SND_MENU);
            return "TITLE";
        }
    }
    return null;
}
