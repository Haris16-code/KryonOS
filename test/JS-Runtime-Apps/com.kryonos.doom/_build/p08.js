
    // -------------------------------------------------------------------------
    //  Individual texture builders (one small 1 KB allocation each)
    // -------------------------------------------------------------------------
    function texStone() {
        var t = texNew();
        tBrick(t, C_GRAY, C_LTGRAY, C_DKGRAY, C_INK, 16, 8);
        tSpeckle(t, C_SILVER, 60);
        return t;
    }

    function texStoneDark() {
        var t = texNew();
        tBrick(t, C_DKGRAY, C_GRAY, C_INK, C_BLACK, 16, 16);
        tSpeckle(t, C_GRAY, 120);
        tSpeckle(t, C_INK, 80);
        return t;
    }

    function texMarble() {
        var t = texNew();
        tMarbleVeins(t, C_OFFWH, C_LTGRAY, C_GRAY);
        tBevel(t, 0, 0, 31, 31, C_LTGRAY, C_WHITE, C_GRAY);
        tRect(t, 2, 2, 29, 29, C_OFFWH);
        tMarbleVeins(t, C_OFFWH, C_LTGRAY, C_SILVER);
        tBevel(t, 0, 0, 31, 31, tGet(t, 1, 1), C_WHITE, C_GRAY);
        return t;
    }

    function texMetal() {
        var t = texNew();
        tMetalPanel(t, C_GRAY, C_LTGRAY, C_DKGRAY, C_SILVER, C_INK);
        return t;
    }

    function texTech() {
        var t = texNew(), x, y;
        tMetalPanel(t, C_DKNAVY, C_NAVY, C_BLACK, C_SILVER, C_BLACK);
        for (y = 4; y < TEX_H; y += 12) {
            for (x = 4; x < TEX_W; x += 12) {
                tRect(t, x, y, x + 3, y + 3, C_BLUE);
                tRect(t, x + 1, y + 1, x + 2, y + 2, C_LTBLUE);
            }
        }
        tHL(t, 0, 31, 15, C_LTBLUE);
        tHL(t, 0, 31, 16, C_NAVY);
        return t;
    }

    function texRust() {
        var t = texNew();
        tMetalPanel(t, C_LEATHER, C_ORANGE, C_DKBROWN, C_TAN, C_DKBROWN);
        tSpeckle(t, C_ORANGE, 150);
        tSpeckle(t, C_DKBROWN, 120);
        tSpeckle(t, C_RED, 25);
        return t;
    }

    function texWood() {
        var t = texNew();
        tPlanks(t, C_BROWN, C_LEATHER, C_DKBROWN, 8, true);
        tHL(t, 0, 31, 0, C_DKBROWN);
        tHL(t, 0, 31, 31, C_DKBROWN);
        return t;
    }

    function texSupport() {
        var t = texNew(), x;
        tFill(t, C_DKGRAY);
        tSpeckle(t, C_GRAY, 70);
        tRect(t, 0, 0, 5, 31, C_GRAY);
        tRect(t, 26, 0, 31, 31, C_GRAY);
        tVL(t, 0, 0, 31, C_SILVER);
        tVL(t, 31, 0, 31, C_INK);
        for (x = 0; x < 32; x++) {
            tSet(t, x, 7 + (x >> 2), C_SILVER);
            tSet(t, x, 24 - (x >> 2), C_SILVER);
            tSet(t, x, 8 + (x >> 2), C_GRAY);
            tSet(t, x, 25 - (x >> 2), C_GRAY);
        }
        tRect(t, 3, 2, 30, 4, C_SILVER);
        tRect(t, 3, 27, 30, 29, C_SILVER);
        return t;
    }

    function texComp() {
        var t = texNew(), x, y;
        tFill(t, C_DKGRAY);
        for (y = 3; y < 29; y += 10) {
            tRect(t, 3, y, 14, y + 6, C_BLACK);
            tRect(t, 18, y, 29, y + 6, C_BLACK);
            for (x = 4; x < 14; x += 3) {
                tSet(t, x, y + 2, C_GREEN);
                tSet(t, x, y + 3, C_LTGREEN);
                tSet(t, x + 1, y + 5, C_DKGREEN);
            }
            tSet(t, 20, y + 2, C_RED);
            tSet(t, 21, y + 2, C_ORANGE);
            tSet(t, 24, y + 5, C_BLUE);
            tSet(t, 26, y + 5, C_LTBLUE);
        }
        tBevel(t, 0, 0, 31, 31, C_DKGRAY, C_SILVER, C_BLACK);
        return t;
    }

    function texLamp() {
        var t = texNew();
        tFill(t, C_DKGRAY);
        tSpeckle(t, C_GRAY, 50);
        tRect(t, 4, 4, 27, 27, C_DKBROWN);
        tRect(t, 6, 6, 25, 25, C_LTGOLD);
        tRect(t, 8, 8, 23, 23, C_CREAM);
        tRect(t, 11, 11, 20, 20, C_WHITE);
        tBevel(t, 0, 0, 31, 31, C_DKGRAY, C_SILVER, C_BLACK);
        return t;
    }

    function texBlood() {
        var t = texNew(), x, dl;
        tBrick(t, C_MAROON, C_RED, C_DKRED, C_BLACK, 16, 8);
        for (x = 0; x < 32; x++) {
            dl = 4 + FM.noise(20);
            tVL(t, x, 0, dl, C_DKRED);
            if (FM.noise(4) === 0) tVL(t, x, 0, dl + 3, C_RED);
        }
        tSpeckle(t, C_DKRED, 90);
        return t;
    }

    function texSkull() {
        var t = texNew(), sx, sy;
        tBrick(t, C_BONE, C_OFFWH, C_LTGRAY, C_GRAY, 16, 16);
        for (sy = 2; sy < 32; sy += 16) {
            for (sx = 1; sx < 32; sx += 12) {
                tRect(t, sx + 1, sy + 1, sx + 7, sy + 8, C_CREAM);
                tRect(t, sx + 2, sy + 3, sx + 3, sy + 4, C_BLACK);
                tRect(t, sx + 5, sy + 3, sx + 6, sy + 4, C_BLACK);
                tRect(t, sx + 3, sy + 6, sx + 5, sy + 6, C_BLACK);
                tRect(t, sx + 1, sy + 9, sx + 7, sy + 10, C_LTGRAY);
            }
        }
        return t;
    }

    function texHazard() {
        var t = texNew(), x, y, c;
        for (y = 0; y < 32; y++) {
            for (x = 0; x < 32; x++) {
                c = (((x + y) >> 2) & 1) ? C_LTGOLD : C_BLACK;
                tSet(t, x, y, c);
            }
        }
        tRect(t, 0, 0, 31, 1, C_CREAM);
        tRect(t, 0, 30, 31, 31, C_DKGRAY);
        tVL(t, 0, 0, 31, C_CREAM);
        tVL(t, 31, 0, 31, C_DKGRAY);
        return t;
    }

    function texGrate() {
        var t = texNew(), x, y;
        tFill(t, C_BLACK);
        for (y = 0; y < 32; y += 8) {
            tRect(t, 0, y, 31, y + 4, C_DKGRAY);
            tHL(t, 0, 31, y, C_GRAY);
            tHL(t, 0, 31, y + 4, C_INK);
        }
        for (x = 0; x < 32; x += 11) {
            tVL(t, x, 0, 31, C_GRAY);
            tVL(t, x + 1, 0, 31, C_DKGRAY);
        }
        tSpeckle(t, C_SILVER, 40);
        return t;
    }
