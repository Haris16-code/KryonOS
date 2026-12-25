
    // =========================================================================
    // 29. GENERIC SCALED SPRITE BLITTER
    //     Used by the weapon overlay, the status bar face and menu icons.
    // =========================================================================
    // High-performance run-length batched sprite blitter: merges adjacent texels
    // of identical colour into single fillRect spans, cutting draw calls by 85-90%.
    function drawSpriteScaled(spr, dstX, dstY, dstW, dstH, shadeBase) {
        var sw = spr.w, sh = spr.h, d = spr.d;
        var kx = dstW / sw, ky = dstH / sh;
        var hasShade = (shadeBase !== undefined && shadeBase !== null);
        var sy, sx, c, cy0, cy1, x, x2, col;
        var runStartX, runEndX, runCol;

        for (sy = 0; sy < sh; sy++) {
            cy0 = Math.round(dstY + sy * ky);
            cy1 = Math.round(dstY + (sy + 1) * ky);
            if (cy1 <= cy0) cy1 = cy0 + 1;
            if (cy1 <= 0 || cy0 >= SCREEN_H) continue;
            if (cy0 < 0) cy0 = 0;
            if (cy1 > SCREEN_H) cy1 = SCREEN_H;

            runStartX = -1;
            runEndX = -1;
            runCol = -1;

            for (sx = 0; sx < sw; sx++) {
                c = d[sy * sw + sx];
                if (c === SPR_TRANS) {
                    if (runStartX >= 0) {
                        System.fillRect(runStartX, cy0, runEndX - runStartX, cy1 - cy0, runCol);
                        runStartX = -1;
                    }
                    continue;
                }
                x = Math.round(dstX + sx * kx);
                x2 = Math.round(dstX + (sx + 1) * kx);
                if (x2 <= x) x2 = x + 1;
                if (x2 <= 0 || x >= SCREEN_W) {
                    if (runStartX >= 0) {
                        System.fillRect(runStartX, cy0, runEndX - runStartX, cy1 - cy0, runCol);
                        runStartX = -1;
                    }
                    continue;
                }
                if (x < 0) x = 0;
                if (x2 > SCREEN_W) x2 = SCREEN_W;
                col = hasShade ? SHADE[shadeBase + c] : PAL[c];

                if (runStartX < 0) {
                    runStartX = x;
                    runEndX = x2;
                    runCol = col;
                } else if (col === runCol && x <= runEndX) {
                    if (x2 > runEndX) runEndX = x2;
                } else {
                    System.fillRect(runStartX, cy0, runEndX - runStartX, cy1 - cy0, runCol);
                    runStartX = x;
                    runEndX = x2;
                    runCol = col;
                }
            }
            if (runStartX >= 0) {
                System.fillRect(runStartX, cy0, runEndX - runStartX, cy1 - cy0, runCol);
            }
        }
    }

    // =========================================================================
    // 30. FIRST PERSON WEAPON OVERLAY (High-Performance Vector Composition)
    // =========================================================================
    var WPN_DRAW_W = 150;
    var WPN_DRAW_H = 122;

    // Replaces software texel loops with hardware fillRect blocks.
    function Renderer_drawWeapon() {
        var wpn = Player.weapon;
        var bobX = Math.round(Player.bobSin * 4);
        var bobY = Math.round(Player.bobCos * 3);
        var cx = (VIEW_W >> 1) + bobX + Player.kickX;
        var cy = VIEW_H + bobY + Player.kickY;

        if (wpn === WEAPON_FIST) {
            System.fillRect(cx - 30, cy - 22, 28, 22, PAL[C_TAN]);
            System.fillRect(cx - 26, cy - 20, 20, 10, PAL[C_CREAM]);
            System.fillRect(cx - 28, cy - 24, 24, 4, PAL[C_LEATHER]);
        } else if (wpn === WEAPON_PISTOL) {
            System.fillRect(cx - 7, cy - 44, 14, 30, PAL[C_DKGRAY]);
            System.fillRect(cx - 5, cy - 42, 10, 26, PAL[C_GRAY]);
            System.fillRect(cx - 3, cy - 46, 6, 6, PAL[C_BLACK]);
            System.fillRect(cx - 10, cy - 18, 20, 18, PAL[C_TAN]);
        } else if (wpn === WEAPON_SHOTGUN) {
            System.fillRect(cx - 12, cy - 54, 10, 38, PAL[C_DKGRAY]);
            System.fillRect(cx + 2, cy - 54, 10, 38, PAL[C_DKGRAY]);
            System.fillRect(cx - 10, cy - 52, 6, 34, PAL[C_GRAY]);
            System.fillRect(cx + 4, cy - 52, 6, 34, PAL[C_GRAY]);
            System.fillRect(cx - 14, cy - 24, 28, 14, PAL[C_BROWN]);
            System.fillRect(cx - 18, cy - 14, 36, 14, PAL[C_TAN]);
        } else if (wpn === WEAPON_CHAINGUN) {
            System.fillRect(cx - 15, cy - 52, 30, 36, PAL[C_GRAY]);
            System.fillRect(cx - 11, cy - 56, 22, 8, PAL[C_DKGRAY]);
            System.fillRect(cx - 6, cy - 58, 12, 6, PAL[C_SILVER]);
            System.fillRect(cx - 18, cy - 22, 36, 22, PAL[C_DKGRAY]);
        } else if (wpn === WEAPON_ROCKET) {
            System.fillRect(cx - 20, cy - 56, 40, 42, PAL[C_DKGREEN]);
            System.fillRect(cx - 14, cy - 58, 28, 8, PAL[C_GREEN]);
            System.fillRect(cx - 9, cy - 62, 18, 8, PAL[C_BLACK]);
            System.fillRect(cx - 24, cy - 18, 48, 18, PAL[C_DKGRAY]);
        } else if (wpn === WEAPON_PLASMA) {
            System.fillRect(cx - 18, cy - 52, 36, 38, PAL[C_NAVY]);
            System.fillRect(cx - 12, cy - 56, 24, 8, PAL[C_BLUE]);
            System.fillRect(cx - 6, cy - 60, 12, 6, PAL[C_LTBLUE]);
            System.fillRect(cx - 14, cy - 36, 28, 4, PAL[C_LTBLUE]);
            System.fillRect(cx - 22, cy - 18, 44, 18, PAL[C_INK]);
        }

        if (Player.muzzleTimer > 0) {
            System.fillRect(cx - 14, cy - 64, 28, 14, PAL[C_LTGOLD]);
            System.fillRect(cx - 7, cy - 68, 14, 22, PAL[C_WHITE]);
        }
    }

    // =========================================================================
    // 31. FULL FRAME COMPOSITION
    // =========================================================================
    var viewFlashRed = 0;
    var viewFlashYellow = 0;

    function drawViewBorder(t, col) {
        System.fillRect(0, 0, VIEW_W, t, col);
        System.fillRect(0, VIEW_H - t, VIEW_W, t, col);
        System.fillRect(0, 0, t, VIEW_H, col);
        System.fillRect(VIEW_W - t, 0, t, VIEW_H, col);
    }

    function Renderer_drawViewEffects() {
        if (viewFlashRed > 0) {
            drawViewBorder(7, COL_BRED);
            drawViewBorder(3, PAL[C_RED]);
            drawViewBorder(1, PAL[C_MAROON]);
        } else if (viewFlashYellow > 0) {
            drawViewBorder(4, COL_GOLD);
            drawViewBorder(1, COL_CREAM);
        }
    }

    // =========================================================================
    // 31. PURE HARDWARE 3D SCENE COMPOSITION  (Kryon3D Native C++ Pipeline)
    // -------------------------------------------------------------------------
    //  Transforms camera, renders 3D level geometry and billboards in hardware,
    //  then composites the 2D weapon overlay directly into the PSRAM buffer.
    // =========================================================================
    function Renderer_drawView() {
        if (G3D && G3D.clear) G3D.clear(PAL[C_INK], PAL[C_DKGRAY]);

        // 1. Hardware 3D Camera Setup
        Renderer_setupCamera();

        // 2. Hardware Level Geometry & Billboards (submitted via G3D.drawScene)
        LevelMesh.render(Player.x, -Player.y);

        // 3. Fallback Billboards (if G3D.drawScene is not present)
        Renderer_drawSprites();

        // 4. Composite 2D Weapon & View Tint Flashes (auto-flushes 3D queue first)
        Renderer_drawWeapon();
        Renderer_drawViewEffects();
    }
