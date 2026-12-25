
    // =========================================================================
    // 12. MONSTER SPRITE ART - the Cacodemon, a floating one eyed sphere
    // =========================================================================
    function paintCacodemon(view, frame) {
        var s = sprNew(MON_W, MON_H);
        var cx = 7.5;
        var rw = (view === 1) ? 5.0 : 6.6;
        var rh = 7.0;
        var cy = 11.5;
        var skin = C_RED, skinD = C_MAROON, skinL = C_BRIGHTRED;
        var attacking = (frame === 2);
        var openWide = attacking || (frame === 1);
        var x, my, mw, mh, ey, er;

        // body
        sEllipse(s, cx, cy, rw, rh, skin);
        sEllipse(s, cx, cy + 4.6, rw - 0.6, 3.2, skinD);
        sEllipse(s, cx - 1.6, cy - 3.4, rw - 2.6, 2.8, skinL);
        sSet(s, 3, 8, skinL); sSet(s, 12, 7, skinL);
        sSet(s, 2, 13, skinD); sSet(s, 13, 12, skinD);
        sSet(s, 5, 16, skinD); sSet(s, 10, 17, skinD);

        // mouth
        my = attacking ? 15 : 16;
        mw = openWide ? 4.8 : 3.4;
        mh = attacking ? 3.2 : (openWide ? 2.4 : 1.5);
        sEllipse(s, cx, my, mw, mh, C_BLACK);

        if (view !== 2) {
            ey = attacking ? 9 : 10;
            er = attacking ? 3.6 : 3.1;
            sEllipse(s, cx, ey, er, er - 0.3, C_WHITE);
            sEllipse(s, cx, ey, er - 1.5, er - 1.7, C_GREEN);
            sEllipse(s, cx, ey, 0.9, 1.0, C_BLACK);
            if (attacking) sEllipse(s, cx, ey, er + 0.8, er + 0.5, skinL);
        } else {
            for (x = 3; x < 13; x += 3) {
                sRect(s, x, 5, x, 7, skinD);
                sSet(s, x, 4, C_DKRED);
            }
        }

        // teeth
        for (x = -3; x <= 3; x += 2) sSet(s, (cx + x) | 0, (my - mh + 1) | 0, C_WHITE);
        if (attacking) {
            for (x = -3; x <= 3; x += 3) sSet(s, (cx + x) | 0, (my + mh - 1) | 0, C_WHITE);
        }

        // horns
        sRect(s, 2, 5, 2, 7, C_CREAM);
        sRect(s, 13, 5, 13, 7, C_CREAM);
        sSet(s, 1, 4, C_CREAM);
        sSet(s, 14, 4, C_CREAM);

        if (attacking) {
            sEllipse(s, cx, my + 3, 2.6, 2.4, C_BLUE);
            sEllipse(s, cx, my + 3, 1.4, 1.3, C_LTBLUE);
        }

        sOutline(s, C_BLACK);
        return s;
    }
