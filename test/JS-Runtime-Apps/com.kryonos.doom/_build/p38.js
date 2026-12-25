
    // =========================================================================
    // 41. VIEWPORT OVERLAY  (keycards, messages, crosshair, stick, FPS)
    // =========================================================================
    var fpsValue = 0, fpsAccum = 0, fpsFrames = 0;

    function HUD_drawKeycards() {
        var k, col, x = 3, y = 3;
        for (k = 0; k < 3; k++) {
            col = (k === 0) ? PAL[C_LTBLUE] : (k === 1) ? PAL[C_BRIGHTRED] : PAL[C_LTGOLD];
            System.fillRect(x, y, 10, 14, Player.keys[k] ? col : PAL[C_DKGRAY]);
            System.drawRect(x, y, 10, 14, Player.keys[k] ? PAL[C_WHITE] : PAL[C_INK]);
            System.fillRect(x + 2, y + 4, 6, 6, Player.keys[k] ? PAL[C_BLACK] : PAL[C_INK]);
            x += 12;
        }
    }

    function HUD_drawCrosshair() {
        var cx = VIEW_W >> 1, cy = VIEW_H >> 1;
        var col = PAL[C_LTGRAY];
        System.drawFastHLine(cx - 5, cy, 3, col);
        System.drawFastHLine(cx + 3, cy, 3, col);
        System.drawFastVLine(cx, cy - 5, 3, col);
        System.drawFastVLine(cx, cy + 3, 3, col);
    }

    function HUD_drawStick() {
        if (Touch.zone !== 1 || !Touch.down) return;
        var cx = Touch.ox, cy = Touch.oy;
        System.drawCircle(cx, cy, TOUCH_STICK_MAX, PAL[C_DKGRAY]);
        var kx = cx + Math.round(Touch.moveSide * TOUCH_STICK_MAX);
        var ky = cy - Math.round(Touch.moveFwd * TOUCH_STICK_MAX);
        System.fillCircle(kx, ky, 9, PAL[C_LTGRAY]);
        System.fillCircle(kx, ky, 6, PAL[C_WHITE]);
    }

    function HUD_drawMessage() {
        if (Hud.messageTimer <= 0 || Hud.message.length === 0) return;
        var w = strWidth(Hud.message, 1) + 8;
        if (w > 190) w = 190;
        var x = 99 - (w >> 1);
        if (x < 2) x = 2;
        System.fillRect(x, VIEW_H - 30, w, 13, PAL[C_BLACK]);
        System.drawRect(x, VIEW_H - 30, w, 13, PAL[C_GRAY]);
        drawText(Hud.message, x + 4, VIEW_H - 27, PAL[C_CREAM], 1);
    }

    function HUD_drawViewOverlay() {
        HUD_drawKeycards();
        HUD_drawCrosshair();
        HUD_drawStick();
        HUD_drawMessage();
        if (CFG.showFps) {
            drawText(fpsValue + " FPS", 3, VIEW_H - 11, PAL[C_LTGREEN], 1);
        }
    }

    function HUD_tickTimers(dt) {
        if (Hud.messageTimer > 0) Hud.messageTimer -= dt;
        if (viewFlashRed > 0) {
            viewFlashRed -= dt;
            if (viewFlashRed < 0) viewFlashRed = 0;
        }
        if (viewFlashYellow > 0) {
            viewFlashYellow -= dt;
            if (viewFlashYellow < 0) viewFlashYellow = 0;
        }
        if (Hud.rampageTimer > 0) {
            Hud.rampageTimer -= dt;
            if (Hud.rampageTimer <= 0) Hud.rampageKills = 0;
        }
        if (Hud.bannerTimer > 0) Hud.bannerTimer -= dt;
    }
