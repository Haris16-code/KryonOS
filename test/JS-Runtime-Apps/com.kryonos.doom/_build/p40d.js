
    // =========================================================================
    // 49. PAUSE / INTERMISSION / DEATH / VICTORY SCREENS
    // =========================================================================
    function Screen_pause() {
        var cx = SCREEN_W >> 1;
        var panW = Math.min(260, SCREEN_W - 20);
        var panX = (SCREEN_W - panW) >> 1;
        var btnW = panW - 24;
        var btnX = panX + 12;

        if (IS_LANDSCAPE) {
            uiPanel(panX, 8, panW, 194, "PAUSED");
            drawTextC(World.name + "  " + SKILL_NAME[World.skill], cx, 24, PAL[C_LTGRAY], 1);
            uiButton(btnX, 38, btnW, 26, "RESUME", true, 2);
            uiButton(btnX, 68, btnW, 26, "OPTIONS", true, 2);
            uiButton(btnX, 98, btnW, 26, "RESTART LEVEL", true, 1);
            uiButton(btnX, 128, btnW, 26, "QUIT TO TITLE", true, 1);
            drawTextC("KILLS " + Player.kills + "/" + World.totalMonsters +
                "  ITEMS " + Player.items + "/" + World.totalItems, cx, 160, PAL[C_GREEN], 1);
            drawTextC("SECRETS " + Player.secrets + "/" + World.totalSecrets, cx, 172, PAL[C_LTGOLD], 1);

            if (uiClicked(btnX, 38, btnW, 26)) { Play_sound(SND_MENU); return "RESUME"; }
            if (uiClicked(btnX, 68, btnW, 26)) { Play_sound(SND_MENU); return "OPTIONS"; }
            if (uiClicked(btnX, 98, btnW, 26)) { Play_sound(SND_MENU); return "RESTART"; }
            if (uiClicked(btnX, 128, btnW, 26)) { Play_sound(SND_MENU); return "QUIT"; }
        } else {
            uiPanel(panX, 50, panW, 210, "PAUSED");
            drawTextC(World.name + "  " + SKILL_NAME[World.skill], cx, 66, PAL[C_LTGRAY], 1);
            uiButton(btnX, 84, btnW, 32, "RESUME", true, 2);
            uiButton(btnX, 122, btnW, 32, "OPTIONS", true, 2);
            uiButton(btnX, 160, btnW, 32, "RESTART LEVEL", true, 1);
            uiButton(btnX, 198, btnW, 30, "QUIT TO TITLE", true, 1);

            drawTextC("KILLS " + Player.kills + "/" + World.totalMonsters +
                "   ITEMS " + Player.items + "/" + World.totalItems +
                "   SECRETS " + Player.secrets + "/" + World.totalSecrets,
                cx, 234, PAL[C_GREEN], 1);

            if (uiClicked(btnX, 84, btnW, 32)) { Play_sound(SND_MENU); return "RESUME"; }
            if (uiClicked(btnX, 122, btnW, 32)) { Play_sound(SND_MENU); return "OPTIONS"; }
            if (uiClicked(btnX, 160, btnW, 32)) { Play_sound(SND_MENU); return "RESTART"; }
            if (uiClicked(btnX, 198, btnW, 30)) { Play_sound(SND_MENU); return "QUIT"; }
        }

        if (typeof Keyboard !== "undefined" && Keyboard.getKey) {
            var pk = Keyboard.getKey();
            if (pk === " " || pk === "\r" || pk === "\n" || pk === "p" || pk === "P") { Play_sound(SND_MENU); return "RESUME"; }
            if (pk === "o" || pk === "O") { Play_sound(SND_MENU); return "OPTIONS"; }
            if (pk === "r" || pk === "R") { Play_sound(SND_MENU); return "RESTART"; }
            if (pk === "\x1b" || pk === "q" || pk === "Q") { Play_sound(SND_MENU); return "QUIT"; }
        }
        return null;
    }

    function statRow(label, value, y, col) {
        var cx = SCREEN_W >> 1;
        drawText(label, cx - 90, y, PAL[C_LTGRAY], 1);
        drawTextC(value, cx + 50, y, col, 2);
    }

    function Screen_intermission() {
        System.fillRect(0, 0, SCREEN_W, SCREEN_H, PAL[C_BLACK]);
        var cx = SCREEN_W >> 1;
        var panW = Math.min(280, SCREEN_W - 16);
        var panX = (SCREEN_W - panW) >> 1;
        var btnW = Math.min(220, panW);
        var btnX = (SCREEN_W - btnW) >> 1;

        uiPanel(panX, 6, panW, 36, null);
        drawTextC("MISSION COMPLETE", cx, 12, PAL[C_LTGOLD], 2);
        drawTextC("E1M" + (World.levelIndex + 1) + "  " + World.name, cx, 28, PAL[C_CREAM], 1);

        var kp = Math.round(Player.kills * 100 / Math.max(1, World.totalMonsters));
        var ip = Math.round(Player.items * 100 / Math.max(1, World.totalItems));
        var sp = Math.round(Player.secrets * 100 / Math.max(1, World.totalSecrets));
        var t = Math.round(Player.levelTime);

        var cardY = 46;
        var cardH = IS_LANDSCAPE ? 96 : 130;
        uiPanel(panX, cardY, panW, cardH, null);
        statRow("KILLS", Player.kills + "/" + World.totalMonsters + " (" + kp + "%)", cardY + 12, COL_LTGREEN);
        statRow("ITEMS", Player.items + "/" + World.totalItems + " (" + ip + "%)", cardY + 34, COL_GOLD);
        statRow("SECRETS", Player.secrets + "/" + World.totalSecrets + " (" + sp + "%)", cardY + 56, COL_PURPLE);
        statRow("TIME", t + "s  PAR " + World.par + "s", cardY + 76, (t <= World.par) ? COL_LTGREEN : COL_ORANGE);

        var bNextY = IS_LANDSCAPE ? 148 : 200;
        var bQuitY = IS_LANDSCAPE ? 178 : 240;
        var bH = IS_LANDSCAPE ? 26 : 32;

        uiButton(btnX, bNextY, btnW, bH, "NEXT MISSION", true, 2);
        uiButton(btnX, bQuitY, btnW, bH, "QUIT TO TITLE", true, 1);

        if (uiClicked(btnX, bNextY, btnW, bH)) { Play_sound(SND_MENU); return "NEXT"; }
        if (uiClicked(btnX, bQuitY, btnW, bH)) { Play_sound(SND_MENU); return "QUIT"; }

        if (typeof Keyboard !== "undefined" && Keyboard.getKey) {
            var ik = Keyboard.getKey();
            if (ik === " " || ik === "\r" || ik === "\n") { Play_sound(SND_MENU); return "NEXT"; }
            if (ik === "\x1b" || ik === "q" || ik === "Q") { Play_sound(SND_MENU); return "QUIT"; }
        }
        return null;
    }

    function Screen_death() {
        System.fillRect(0, 0, SCREEN_W, SCREEN_H, PAL[C_BLACK]);
        var cx = SCREEN_W >> 1;
        var y;
        for (y = 0; y < SCREEN_H; y += 8) {
            System.fillRect(0, y, SCREEN_W, 3, PAL[C_DKRED]);
        }

        var panW = Math.min(260, SCREEN_W - 20);
        var panX = (SCREEN_W - panW) >> 1;
        var btnW = panW - 20;
        var btnX = panX + 10;

        var boxY = IS_LANDSCAPE ? 30 : 60;
        var boxH = IS_LANDSCAPE ? 90 : 120;
        System.fillRect(0, boxY, SCREEN_W, boxH, PAL[C_BLACK]);
        drawTextC("YOU DIED", cx, boxY + 14, PAL[C_BRED], 4);
        drawTextC("THE DEMONS LAUGH AT YOUR CORPSE", cx, boxY + 46, PAL[C_MAROON], 1);
        drawTextC("E1M" + (World.levelIndex + 1) + " " + World.name + "  KILLS " + Player.kills + "/" + World.totalMonsters, cx, boxY + 62, PAL[C_LTGRAY], 1);

        var rBtnY = IS_LANDSCAPE ? 134 : 200;
        var qBtnY = IS_LANDSCAPE ? 168 : 240;
        var bH = IS_LANDSCAPE ? 28 : 34;

        uiButton(btnX, rBtnY, btnW, bH, "TRY AGAIN", true, 2);
        uiButton(btnX, qBtnY, btnW, bH, "QUIT TO TITLE", true, 1);

        if (uiClicked(btnX, rBtnY, btnW, bH)) { Play_sound(SND_MENU); return "RETRY"; }
        if (uiClicked(btnX, qBtnY, btnW, bH)) { Play_sound(SND_MENU); return "QUIT"; }

        if (typeof Keyboard !== "undefined" && Keyboard.getKey) {
            var dk = Keyboard.getKey();
            if (dk === " " || dk === "\r" || dk === "\n" || dk === "r" || dk === "R") { Play_sound(SND_MENU); return "RETRY"; }
            if (dk === "\x1b" || dk === "q" || dk === "Q") { Play_sound(SND_MENU); return "QUIT"; }
        }
        return null;
    }

    function Screen_victory() {
        System.fillRect(0, 0, SCREEN_W, SCREEN_H, PAL[C_BLACK]);
        var cx = SCREEN_W >> 1;
        var y;
        for (y = 0; y < SCREEN_H; y += 10) {
            System.fillRect(0, y, SCREEN_W, 5, PAL[C_DKGREEN]);
        }

        var panW = Math.min(270, SCREEN_W - 20);
        var panX = (SCREEN_W - panW) >> 1;
        var btnW = panW - 20;
        var btnX = panX + 10;

        var boxY = IS_LANDSCAPE ? 16 : 40;
        System.fillRect(0, boxY, SCREEN_W, IS_LANDSCAPE ? 46 : 60, PAL[C_BLACK]);
        drawTextC("HELL IS SILENT", cx, boxY + 8, PAL[C_LTGREEN], 4);
        drawTextC("ALL THREE SECTORS HAVE BEEN CLEANSED", cx, boxY + 36, PAL[C_GREEN], 1);

        var total = Save.data.bestTime[0] + Save.data.bestTime[1] + Save.data.bestTime[2];
        var statY = boxY + (IS_LANDSCAPE ? 52 : 68);
        uiPanel(panX, statY, panW, IS_LANDSCAPE ? 52 : 74, null);
        drawText("KILLS " + Player.kills + "   ITEMS " + Player.items, panX + 10, statY + 8, PAL[C_LTGRAY], 1);
        drawText("SCORE " + Game_score + "   RUN TIME " + total + "s", panX + 10, statY + 24, PAL[C_LTGOLD], 2);

        var pBtnY = statY + (IS_LANDSCAPE ? 60 : 86);
        var qBtnY = pBtnY + (IS_LANDSCAPE ? 30 : 40);
        var bH = IS_LANDSCAPE ? 26 : 32;

        uiButton(btnX, pBtnY, btnW, bH, "PLAY AGAIN", true, 2);
        uiButton(btnX, qBtnY, btnW, bH, "QUIT TO TITLE", true, 1);

        if (uiClicked(btnX, pBtnY, btnW, bH)) { Play_sound(SND_MENU); return "RETRY"; }
        if (uiClicked(btnX, qBtnY, btnW, bH)) { Play_sound(SND_MENU); return "QUIT"; }

        if (typeof Keyboard !== "undefined" && Keyboard.getKey) {
            var vk = Keyboard.getKey();
            if (vk === " " || vk === "\r" || vk === "\n") { Play_sound(SND_MENU); return "RETRY"; }
            if (vk === "\x1b" || vk === "q" || vk === "Q") { Play_sound(SND_MENU); return "QUIT"; }
        }
        return null;
    }

    // Small red overlay used while the marine bleeds out.
    function drawFadeOverlay(t) {
        var n = Math.round(t * 9);
        for (var i = 0; i < n; i++) {
            System.fillRect(0, i * 8, SCREEN_W, 4, PAL[C_DKRED]);
        }
    }
