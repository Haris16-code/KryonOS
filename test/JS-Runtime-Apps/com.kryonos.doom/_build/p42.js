
    // =========================================================================
    // 54. APPLICATION ENTRY POINT
    // =========================================================================
    function App_init() {
        // 1. display first - it decides the viewport height everything else
        //    is laid out against
        Display_init();

        // 2. core systems
        Entities_init();
        Renderer_initSpriteList();
        HUD_layout();
        Sound.init();

        // 3. persistent settings
        Save.load();
        CFG.renderScale = FM.clamp(CFG.renderScale | 0, 1, 3);
        if (CFG.renderScale < 2) CFG.renderScale = 2; // Optimal 2x fast scaling default on MCU
        Renderer_setup();

        System.fillRect(0, 0, SCREEN_W, SCREEN_H, PAL[C_BLACK]);

        // splash so the user sees something while the level art is built
        drawTextC("KRYONOS DOOM", SCREEN_W >> 1, 130, PAL[C_RED], 4);
        drawTextC("PREPARING RENDERER...", SCREEN_W >> 1, 166, PAL[C_LTGRAY], 1);
        System.delay(60);

        Game_state = ST_TITLE;
        Play_sound(SND_MENU);
    }

    function App_shutdown() {
        World_free();
        Entities_clear();
        Display_close();
        Sound.stop();
        Save.save();
        if (typeof System !== "undefined") {
            if (System.fillScreen) System.fillScreen(PAL[C_BLACK]);
            if (System.exit) { System.exit(); }
        }
    }

    App_init();
    Main_run();
    App_shutdown();

})();
