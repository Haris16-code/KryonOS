
    // =========================================================================
    // 46. LEVEL SELECT
    // =========================================================================
    function Screen_levels(dt) {
        System.fillRect(0, 0, SCREEN_W, SCREEN_H, PAL[C_BLACK]);
        var cx = SCREEN_W >> 1;
        var panW = Math.min(300, SCREEN_W - 16);
        var panX = (SCREEN_W - panW) >> 1;

        if (IS_LANDSCAPE) {
            uiPanel(panX, 4, panW, 26, "SELECT MISSION");
            drawTextC("SKILL: " + SKILL_NAME[Save.data.skill], cx, 18, PAL[C_GRAY], 1);

            var i, y, unlocked;
            for (i = 0; i < NUM_LEVELS; i++) {
                y = 34 + i * 52;
                unlocked = (i <= Save.data.unlockedLevel);
                uiPanel(panX, y, panW, 46, null);
                System.fillRect(panX + 2, y + 2, panW - 4, 13, unlocked ? PAL[C_MAROON] : PAL[C_INK]);
                drawText("E1M" + (i + 1) + "  " + LEVELS[i].name, panX + 6, y + 4,
                    unlocked ? PAL[C_CREAM] : PAL[C_DKGRAY], 1);
                if (unlocked) {
                    drawText("PAR " + LEVELS[i].par + "s   BEST " +
                        ((Save.data.bestTime[i] > 0) ? (Save.data.bestTime[i] + "s") : "--"),
                        panX + 6, y + 18, PAL[C_LTGRAY], 1);
                    drawText("KILLS " + Save.data.maxKills[i] + "/" + LEVELS[i].monsters.length +
                        "  ITEMS " + Save.data.maxItems[i] + "/" + LEVELS[i].items.length,
                        panX + 6, y + 30, PAL[C_GREEN], 1);
                } else {
                    drawText("LOCKED - CLEAR PREVIOUS MISSION", panX + 6, y + 22, PAL[C_DKRED], 1);
                }
                if (unlocked && uiClicked(panX, y, panW, 46)) {
                    Play_sound(SND_MENU);
                    return "START:" + i;
                }
            }

            uiButton(panX, 198, 100, 26, "< BACK", true, 1);
            if (uiClicked(panX, 198, 100, 26)) { Play_sound(SND_MENU); return "TITLE"; }
        } else {
            uiPanel(panX, 8, panW, 46, "SELECT MISSION");
            drawTextC("SKILL: " + SKILL_NAME[Save.data.skill], cx, 40, PAL[C_GRAY], 1);

            var i, y, unlocked;
            for (i = 0; i < NUM_LEVELS; i++) {
                y = 60 + i * 60;
                unlocked = (i <= Save.data.unlockedLevel);
                uiPanel(panX, y, panW, 52, null);
                System.fillRect(panX + 2, y + 2, panW - 4, 15, unlocked ? PAL[C_MAROON] : PAL[C_INK]);
                drawText("E1M" + (i + 1) + "  " + LEVELS[i].name, panX + 6, y + 6,
                    unlocked ? PAL[C_CREAM] : PAL[C_DKGRAY], 1);
                if (unlocked) {
                    drawText("PAR " + LEVELS[i].par + "s   BEST " +
                        ((Save.data.bestTime[i] > 0) ? (Save.data.bestTime[i] + "s") : "--"),
                        panX + 6, y + 20, PAL[C_LTGRAY], 1);
                    drawText("KILLS " + Save.data.maxKills[i] + "/" + LEVELS[i].monsters.length +
                        "  ITEMS " + Save.data.maxItems[i] + "/" + LEVELS[i].items.length,
                        panX + 6, y + 34, PAL[C_GREEN], 1);
                } else {
                    drawText("LOCKED - CLEAR THE PREVIOUS MISSION", panX + 6, y + 24, PAL[C_DKRED], 1);
                }
                if (unlocked && uiClicked(panX, y, panW, 52)) {
                    Play_sound(SND_MENU);
                    return "START:" + i;
                }
            }

            uiButton(panX, 262, 100, 30, "< BACK", true, 1);
            if (uiClicked(panX, 262, 100, 30)) { Play_sound(SND_MENU); return "TITLE"; }
        }

        if (typeof Keyboard !== "undefined" && Keyboard.getKey) {
            var lk = Keyboard.getKey();
            if (lk === "\x1b" || lk === "\b" || lk === "b" || lk === "B") { Play_sound(SND_MENU); return "TITLE"; }
            if (lk >= "1" && lk <= "3") {
                var lIdx = (lk.charCodeAt(0) - 49);
                if (lIdx <= Save.data.unlockedLevel) { Play_sound(SND_MENU); return "START:" + lIdx; }
            }
        }
        return null;
    }

    // =========================================================================
    // 47. OPTIONS
    // =========================================================================
    function Screen_options(dt) {
        System.fillRect(0, 0, SCREEN_W, SCREEN_H, PAL[C_BLACK]);
        var cx = SCREEN_W >> 1;
        var panW = Math.min(300, SCREEN_W - 16);
        var panX = (SCREEN_W - panW) >> 1;
        var btnRightX = panX + panW - 90;
        var btnMinusX = panX + panW - 90;
        var btnPlusX  = panX + panW - 44;
        var valX      = panX + panW - 105;

        var y = IS_LANDSCAPE ? 28 : 46;
        var yStep = IS_LANDSCAPE ? 25 : 30;

        uiPanel(panX, 4, panW, IS_LANDSCAPE ? 22 : 30, "OPTIONS");

        drawText("RENDER QUALITY", panX + 8, y + 5, PAL[C_LTGRAY], 1);
        drawTextC("" + CFG.renderScale, valX, y + 4, PAL[C_LTGOLD], 2);
        uiButton(btnMinusX, y, 40, 22, "-", CFG.renderScale > 1, 2);
        uiButton(btnPlusX, y, 40, 22, "+", CFG.renderScale < 3, 2);
        if (uiClicked(btnMinusX, y, 40, 22) && CFG.renderScale > 1) {
            CFG.renderScale--;
            Renderer_setup();
            Save.save();
            Play_sound(SND_MENU);
        }
        if (uiClicked(btnPlusX, y, 40, 22) && CFG.renderScale < 3) {
            CFG.renderScale++;
            Renderer_setup();
            Save.save();
            Play_sound(SND_MENU);
        }
        y += yStep;

        drawText("SOUND FX", panX + 8, y + 5, PAL[C_LTGRAY], 1);
        uiButton(btnRightX, y, 86, 22, CFG.sfx ? "ON" : "OFF", true, 2);
        if (uiClicked(btnRightX, y, 86, 22)) {
            CFG.sfx = !CFG.sfx;
            if (!CFG.sfx) Sound.stop();
            Save.save();
            Play_sound(SND_MENU);
        }
        y += yStep;

        drawText("LOOK SPEED", panX + 8, y + 5, PAL[C_LTGRAY], 1);
        drawTextC(CFG.sensitivity.toFixed(1), valX, y + 4, PAL[C_LTGOLD], 2);
        uiButton(btnMinusX, y, 40, 22, "-", CFG.sensitivity > 0.4, 2);
        uiButton(btnPlusX, y, 40, 22, "+", CFG.sensitivity < 2.4, 2);
        if (uiClicked(btnMinusX, y, 40, 22) && CFG.sensitivity > 0.4) {
            CFG.sensitivity = Math.round((CFG.sensitivity - 0.2) * 10) / 10;
            Save.save();
            Play_sound(SND_MENU);
        }
        if (uiClicked(btnPlusX, y, 40, 22) && CFG.sensitivity < 2.4) {
            CFG.sensitivity = Math.round((CFG.sensitivity + 0.2) * 10) / 10;
            Save.save();
            Play_sound(SND_MENU);
        }
        y += yStep;

        drawText("SCREEN SHAKE", panX + 8, y + 5, PAL[C_LTGRAY], 1);
        uiButton(btnRightX, y, 86, 22, CFG.screenShake ? "ON" : "OFF", true, 2);
        if (uiClicked(btnRightX, y, 86, 22)) {
            CFG.screenShake = !CFG.screenShake;
            if (!CFG.screenShake && typeof Player !== "undefined") {
                Player.shakeAngle = 0;
                Player.shakeY = 0;
            }
            Save.save();
            Play_sound(SND_MENU);
        }
        y += yStep;

        drawText("SHOW FPS", panX + 8, y + 5, PAL[C_LTGRAY], 1);
        uiButton(btnRightX, y, 86, 22, CFG.showFps ? "ON" : "OFF", true, 2);
        if (uiClicked(btnRightX, y, 86, 22)) {
            CFG.showFps = !CFG.showFps;
            Save.save();
            Play_sound(SND_MENU);
        }
        y += yStep + 2;

        // hardware readout
        var info = null;
        try { if (System.getInfo) info = System.getInfo(); } catch (e) { info = null; }
        if (info) {
            drawText("FREE RAM " + Math.round(info.freeRAM / 1024) + "K   CPU " + info.cpuFreqMHz + "MHz", panX + 8, y, PAL[C_GREEN], 1);
            y += 11;
            drawText("CHIP " + info.chipModel + "  MODE " + (DISPLAY_MODE === MODE_FULL ? "KRYON3D" : DISPLAY_MODE === MODE_SPRITE ? "SPRITE" : "DIRECT"), panX + 8, y, PAL[C_GREEN], 1);
        } else {
            drawText("BUFFER MODE: " + (DISPLAY_MODE === MODE_FULL ? "KRYON3D" : DISPLAY_MODE === MODE_SPRITE ? "SPRITE DMA" : "DIRECT"), panX + 8, y, PAL[C_ORANGE], 1);
        }

        var backY = IS_LANDSCAPE ? 204 : 276;
        var backH = IS_LANDSCAPE ? 26 : 30;
        uiButton(panX, backY, 180, backH, "< BACK", true, 1);
        if (uiClicked(panX, backY, 180, backH)) { Save.save(); Play_sound(SND_MENU); return "BACK"; }

        if (typeof Keyboard !== "undefined" && Keyboard.getKey) {
            var ok = Keyboard.getKey();
            if (ok === "\x1b" || ok === "\b" || ok === "b" || ok === "B") { Save.save(); Play_sound(SND_MENU); return "BACK"; }
        }
        return null;
    }
