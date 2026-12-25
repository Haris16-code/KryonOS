
    // =========================================================================
    // 52. FRAME PRESENTATION
    // =========================================================================
    function stateUsesWorld() {
        return (Game_state === ST_PLAY || Game_state === ST_PAUSE ||
            Game_state === ST_OPTS_PAUSE || Game_state === ST_MAP ||
            Game_state === ST_DYING || Game_state === ST_DEAD);
    }

    function Game_updateMenuState(dt) {
        GameInput.fireDown = false;
        GameInput.usePressed = false;
        GameInput.turnLeft = false;
        GameInput.turnRight = false;
        GameInput.weaponCycle = 0;
        GameInput.weaponSelect = -1;
        updateShake(dt);
    }

    function drawFrame(dt) {
        Display_beginFrame();

        var inWorld = (World.loaded && stateUsesWorld());
        var act = null;

        if (inWorld) {
            if (Game_state === ST_PLAY || Game_state === ST_DYING) {
                Game_updateWorld(dt);
            } else {
                Game_updateMenuState(dt);
            }

            if (Game_state === ST_MAP) {
                Automap_draw();
            } else {
                Renderer_drawView();
                HUD_drawViewOverlay();
                if (Game_introTimer > 0 && Game_state === ST_PLAY) drawIntroBanner();
                if (Game_state === ST_DYING) drawFadeOverlay(1.0 - Game_dyingTimer / 1.4);
            }
        } else {
            System.fillRect(0, 0, SCREEN_W, VIEW_H, PAL[C_BLACK]);
        }

        // ---------------- hand over to the HUD -------------------------------
        Display_beginHud();

        if (inWorld) {
            HUD_drawStatusBar();
            HUD_drawControls();
            if (Game_state === ST_PAUSE) act = Screen_pause();
            else if (Game_state === ST_OPTS_PAUSE) act = Screen_options(dt);
            else if (Game_state === ST_DEAD) {
                HUD_drawStatusBar();
                act = Screen_death();
            }
        } else {
            System.fillRect(0, 0, SCREEN_W, SCREEN_H, PAL[C_BLACK]);
            if (Game_state === ST_TITLE) act = Screen_title(dt);
            else if (Game_state === ST_SKILL) act = Screen_skill(dt);
            else if (Game_state === ST_LEVELS) act = Screen_levels(dt);
            else if (Game_state === ST_SCORES) act = Screen_scores(dt);
            else if (Game_state === ST_OPTIONS) act = Screen_options(dt);
            else if (Game_state === ST_INTERMISSION) act = Screen_intermission();
            else if (Game_state === ST_VICTORY) act = Screen_victory();
        }

        Display_present();
        return act;
    }

    // =========================================================================
    // 53. MAIN LOOP
    // =========================================================================
    var FRAME_MS = Math.round(1000 / DOOM_FPS);
    var gcTick = 0;

    function Main_run() {
        var last = nowMs();
        var fpsAccum2 = 0, fpsCount = 0;

        while (running) {
            var t0 = nowMs();
            var dt = (t0 - last) / 1000;
            last = t0;
            if (dt > 0.12) dt = 0.12;
            if (dt < 0.004) dt = 0.004;

            Main_iterate(dt);

            // fps readout
            fpsAccum2 += dt;
            fpsCount++;
            if (fpsAccum2 >= 0.5) {
                fpsValue = Math.round(fpsCount / fpsAccum2);
                fpsAccum2 = 0;
                fpsCount = 0;
            }
            if (Game_introTimer > 0) Game_introTimer -= dt;

            var used = nowMs() - t0;
            if (used < FRAME_MS) {
                System.delay(FRAME_MS - used);
            } else {
                // Yield to kernel GC periodically rather than every single overloaded frame
                gcTick++;
                if ((gcTick & 3) === 0) System.delay(1);
            }
        }
        App_shutdown();
    }
