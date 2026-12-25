
    // =========================================================================
    // 48. SERVICE RECORD SCREEN
    // =========================================================================
    function Screen_scores(dt) {
        var i, y;
        System.fillRect(0, 0, SCREEN_W, SCREEN_H, PAL[C_BLACK]);
        var panW = Math.min(300, SCREEN_W - 16);
        var panX = (SCREEN_W - panW) >> 1;

        if (IS_LANDSCAPE) {
            uiPanel(panX, 4, panW, 22, "SERVICE RECORD");
            for (i = 0; i < NUM_LEVELS; i++) {
                y = 28 + i * 42;
                uiPanel(panX, y, panW, 38, null);
                drawText("E1M" + (i + 1) + " " + LEVELS[i].name, panX + 6, y + 4, PAL[C_CREAM], 1);
                drawText("KILLS " + Save.data.maxKills[i] + "/" + LEVELS[i].monsters.length +
                    "  ITEMS " + Save.data.maxItems[i] + "/" + LEVELS[i].items.length,
                    panX + 6, y + 16, PAL[C_LTGRAY], 1);
                drawText("BEST TIME " + ((Save.data.bestTime[i] > 0) ?
                    (Save.data.bestTime[i] + "s") : "--"), panX + 6, y + 27, PAL[C_LTGOLD], 1);
            }
            drawText("TOTAL KILLS " + Save.data.totalKills + "  DEATHS " + Save.data.totalDeaths + "  SECRETS " + Save.data.secretsFound, panX + 4, 160, PAL[C_GREEN], 1);
            uiButton(panX, 198, 100, 26, "< BACK", true, 1);
            if (uiClicked(panX, 198, 100, 26)) { Play_sound(SND_MENU); return "TITLE"; }
        } else {
            uiPanel(panX, 8, panW, 30, "SERVICE RECORD");
            for (i = 0; i < NUM_LEVELS; i++) {
                y = 46 + i * 58;
                uiPanel(panX, y, panW, 50, null);
                drawText("E1M" + (i + 1) + " " + LEVELS[i].name, panX + 6, y + 8, PAL[C_CREAM], 1);
                drawText("KILLS " + Save.data.maxKills[i] + "/" + LEVELS[i].monsters.length +
                    "  ITEMS " + Save.data.maxItems[i] + "/" + LEVELS[i].items.length,
                    panX + 6, y + 21, PAL[C_LTGRAY], 1);
                drawText("BEST TIME " + ((Save.data.bestTime[i] > 0) ?
                    (Save.data.bestTime[i] + "s") : "--"), panX + 6, y + 33, PAL[C_LTGOLD], 1);
            }
            drawText("TOTAL KILLS " + Save.data.totalKills + "   DEATHS " + Save.data.totalDeaths +
                "   RUNS " + Save.data.gamesPlayed, panX + 4, 230, PAL[C_GREEN], 1);
            drawText("SECRETS DISCOVERED " + Save.data.secretsFound, panX + 4, 246, PAL[C_PURPLE], 1);

            uiButton(panX, 276, 120, 30, "< BACK", true, 1);
            if (uiClicked(panX, 276, 120, 30)) { Play_sound(SND_MENU); return "TITLE"; }
        }

        if (typeof Keyboard !== "undefined" && Keyboard.getKey) {
            var scKey = Keyboard.getKey();
            if (scKey === "\x1b" || scKey === "\b" || scKey === "b" || scKey === "B") { Play_sound(SND_MENU); return "TITLE"; }
        }
        return null;
    }
