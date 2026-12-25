
    // =========================================================================
    // 51. PER FRAME LOGIC
    // =========================================================================
    function Game_updateWorld(dt) {
        Player_update(dt);
        updateMonsters(dt);
        updateProjectiles(dt);
        updateParticles(dt);
        updateDoors(dt);
        updateShake(dt);
        Automap_markTick(dt);
    }

    function Automap_markTick(dt) {
        mapMarkTick += dt;
        if (mapMarkTick >= 0.2) {
            mapMarkTick = 0;
            Automap_markSeen();
        }
    }

    // Intro banner shown for the first couple of seconds of a level.
    function drawIntroBanner() {
        var w = Math.min(260, SCREEN_W - 20), x = (SCREEN_W - w) >> 1, y = IS_LANDSCAPE ? 16 : 40;
        System.fillRect(x, y, w, 56, PAL[C_BLACK]);
        System.drawRect(x, y, w, 56, PAL[C_MAROON]);
        System.drawRect(x + 1, y + 1, w - 2, 54, PAL[C_DKRED]);
        drawTextC("E1M" + (World.levelIndex + 1) + "  " + World.name, SCREEN_W >> 1,
            y + 10, PAL[C_RED], 2);
        drawTextC(SKILL_NAME[World.skill], SCREEN_W >> 1, y + 30, PAL[C_LTGOLD], 1);
        drawTextC("KILLS 0/" + World.totalMonsters + "   ITEMS 0/" + World.totalItems +
            "   SECRETS 0/" + World.totalSecrets, SCREEN_W >> 1, y + 42, PAL[C_LTGRAY], 1);
    }

    function Main_iterate(dt) {
        var ms = dt * 1000;
        Touch.update(ms);
        UI_update();
        HUD_tickTimers(dt);

        // in-game buttons are handled once per frame, before anything is drawn
        if (World.loaded) {
            HUD_updateInput();
            Game_handleMenuButtons();
        }

        if (Game_state === ST_DYING) {
            Game_dyingTimer -= dt;
            if (Game_dyingTimer <= 0) Game_state = ST_DEAD;
        }

        // drawFrame performs a single unified rendering pass inside the double buffer
        // and returns any triggered action without duplicate screen evaluations.
        var act = drawFrame(dt);
        handleAction(act);
    }

    function handleAction(act) {
        var i;
        if (!act) return;

        if (act === "TITLE") { Game_state = ST_TITLE; return; }
        if (act === "SKILL") { Game_state = ST_SKILL; return; }
        if (act === "LEVELS") { Game_state = ST_LEVELS; return; }
        if (act === "SCORES") { Game_state = ST_SCORES; return; }
        if (act === "OPTIONS") { Game_returnState = ST_TITLE; Game_state = ST_OPTIONS; return; }
        if (act === "BACK") {
            Game_state = (Game_returnState === ST_PAUSE) ? ST_PAUSE : ST_TITLE;
            return;
        }
        if (act === "EXIT") { running = false; return; }
        if (act === "QUIT") {
            if (World.loaded) World_free();
            Entities_clear();
            Game_runActive = false;
            Game_score = 0;
            Game_state = ST_TITLE;
            return;
        }
        if (act === "RESUME") { sbDirty = true; ctrlDirty = true; Game_state = ST_PLAY; return; }
        if (act === "RESTART" || act === "RETRY") {
            Game_score = 0;
            Game_runActive = true;
            Save.data.gamesPlayed++;
            Play_sound(SND_MENU);
            Game_startLevel(World.loaded ? World.levelIndex : 0, true);
            return;
        }
        if (act === "NEXT") {
            Game_startLevel(World.levelIndex + 1, false);
            return;
        }
        if (act.indexOf("START:") === 0) {
            i = parseInt(act.substring(6), 10);
            if (isNaN(i)) i = 0;
            Game_score = 0;
            Game_runActive = true;
            Save.data.gamesPlayed++;
            Game_startLevel(i, true);
            return;
        }
    }
