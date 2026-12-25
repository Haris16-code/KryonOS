
    // =========================================================================
    //  5. HARDWARE 3D DISPLAY & PSRAM DOUBLE BUFFER PIPELINE
    // -------------------------------------------------------------------------
    //  KryonOS API 3 Native 3D Engine:
    //     MODE_FULL   Kryon3D full buffer (16-bit RGB565 in 8MB PSRAM)
    //     MODE_VIEW   Kryon3D viewport only buffer
    //  NOTE: Kryon3D hardware support is mandatory for this high-performance build.
    // =========================================================================
    var MODE_DIRECT = 0, MODE_VIEW = 1, MODE_FULL = 2;

    var DISPLAY_MODE = MODE_DIRECT;
    var directToGlass = false;
    var G3D = (typeof Kryon3D !== "undefined") ? Kryon3D :
              ((typeof System !== "undefined" && System.graphics3d) ? System.graphics3d : null);

    function Display_init() {
        var ok = false;

        // Verify native hardware 3D engine presence
        if (!G3D || !G3D.begin) {
            if (typeof System !== "undefined" && System.fillScreen) {
                System.fillScreen(PAL[C_BLACK]);
                System.setTextColor(PAL[C_BRIGHTRED], PAL[C_BLACK]);
                System.drawString("FATAL: Kryon3D Required", 10, 80, 2);
                System.setTextColor(PAL[C_WHITE], PAL[C_BLACK]);
                System.drawString("This game requires native Kryon3D", 10, 110, 1);
                System.drawString("engine support in KryonOS firmware.", 10, 125, 1);
                while (true) { System.delay(200); }
            }
            throw new Error("Kryon3D Hardware Engine Required");
        }

        // Allocate 16-bit RGB565 full frame buffer in 8MB PSRAM (~153.6 KB)
        try { ok = (G3D.begin(SCREEN_W, SCREEN_H, 16) === true); } catch (e) { ok = false; }
        if (ok) {
            DISPLAY_MODE = MODE_FULL;
        } else {
            // Viewport fallback if contiguous allocation is constrained
            try { ok = (G3D.begin(SCREEN_W, VIEW_H, 16) === true); } catch (e2) { ok = false; }
            if (ok) DISPLAY_MODE = MODE_VIEW;
        }

        if (!ok) {
            if (typeof System !== "undefined" && System.fillScreen) {
                System.fillScreen(PAL[C_BLACK]);
                System.setTextColor(PAL[C_BRIGHTRED], PAL[C_BLACK]);
                System.drawString("PSRAM ALLOC FAILED", 10, 80, 2);
                System.setTextColor(PAL[C_WHITE], PAL[C_BLACK]);
                System.drawString("Could not allocate 3D double buffer.", 10, 110, 1);
                while (true) { System.delay(200); }
            }
            throw new Error("Failed to allocate Kryon3D PSRAM double buffer");
        }

        try {
            if (G3D.setViewport) G3D.setViewport(0, 0, SCREEN_W, VIEW_H);
            if (G3D.setLight) G3D.setLight(0.5, 1.0, -0.7, 0.35, 0.65);
            if (G3D.setFog) G3D.setFog(true, PAL[C_INK], 6.0, 18.0);
            if (G3D.directDraw) G3D.directDraw(false);
        } catch (e4) { }
        directToGlass = false;
    }

    // Flush the viewport buffer, then paint the HUD straight onto the glass.
    function Display_beginHud() {
        if (DISPLAY_MODE === MODE_VIEW) {
            try { G3D.render(0, 0); } catch (e) { }
            try { G3D.directDraw(true); } catch (e2) { }
            directToGlass = true;
        }
    }

    // Move back into the off screen buffer for the next frame.
    var hudPushedThisFrame = true;

    function Display_beginFrame() {
        hudPushedThisFrame = false;
        if (DISPLAY_MODE === MODE_VIEW) {
            try { G3D.directDraw(false); } catch (e) { }
            directToGlass = false;
        }
    }

    // Push a completed frame to the panel in a single DMA burst (zero tear, zero flicker).
    function Display_present() {
        if (DISPLAY_MODE === MODE_FULL) {
            var inPlay = (World.loaded && Game_state === ST_PLAY);
            try {
                if (inPlay && !hudPushedThisFrame) {
                    G3D.render(0, 0, VIEW_H);
                } else {
                    G3D.render(0, 0);
                }
            } catch (e) { }
        }
    }

    function Display_close() {
        if ((DISPLAY_MODE === MODE_FULL || DISPLAY_MODE === MODE_VIEW) && G3D && G3D.end) {
            try { G3D.end(); } catch (e) { }
        }
        DISPLAY_MODE = MODE_DIRECT;
        directToGlass = false;
    }
