
    function texBrick() {
        var t = texNew();
        tBrick(t, C_DKRED, C_RED, C_MAROON, C_DKGRAY, 16, 8);
        tSpeckle(t, C_BRIGHTRED, 40);
        tSpeckle(t, C_BLACK, 60);
        return t;
    }

    function texMoss() {
        var t = texNew(), x, y, m;
        tBrick(t, C_DKGRAY, C_GRAY, C_INK, C_BLACK, 16, 8);
        for (y = 0; y < 32; y++) {
            for (x = 0; x < 32; x++) {
                m = FM.noise(10);
                if (m < 3) tSet(t, x, y, C_DKGREEN);
                else if (m === 3) tSet(t, x, y, C_GREEN);
            }
        }
        return t;
    }

    function texSlime() {
        var t = texNew(), x, y, s;
        tFill(t, C_DKGREEN);
        for (y = 0; y < 32; y++) {
            for (x = 0; x < 32; x++) {
                s = FM.noise(12);
                if (s < 4) tSet(t, x, y, C_GREEN);
                else if (s === 4) tSet(t, x, y, C_LTGREEN);
                else if (s === 5) tSet(t, x, y, C_BLACK);
            }
        }
        for (x = 0; x < 32; x += 5) tVL(t, x, 0, 6 + FM.noise(8), C_LTGREEN);
        return t;
    }

    function texGore() {
        var t = texNew(), y;
        tFill(t, C_MAROON);
        tSpeckle(t, C_RED, 160);
        tSpeckle(t, C_DKRED, 120);
        tSpeckle(t, C_PINK, 40);
        for (y = 0; y < 32; y += 6) tHL(t, 0, 31, y, C_DKRED);
        return t;
    }

    function texExitWall() {
        var t = texNew();
        tMetalPanel(t, C_DKGREEN, C_GREEN, C_BLACK, C_LTGREEN, C_BLACK);
        tRect(t, 6, 8, 25, 23, C_BLACK);
        tRect(t, 8, 10, 23, 21, C_DKGREEN);
        tRect(t, 11, 13, 20, 18, C_GREEN);
        tRect(t, 13, 15, 18, 16, C_LTGREEN);
        return t;
    }

    // A secret door that is almost identical to the surrounding metal panel.
    function texSecret() {
        var t = texNew();
        tMetalPanel(t, C_GRAY, C_LTGRAY, C_DKGRAY, C_SILVER, C_INK);
        tRect(t, 2, 2, 29, 29, C_GRAY);
        tHL(t, 2, 29, 2, C_LTGRAY);
        tVL(t, 2, 2, 29, C_LTGRAY);
        tHL(t, 2, 29, 29, C_DKGRAY);
        tVL(t, 29, 2, 29, C_DKGRAY);
        tSpeckle(t, C_DKGRAY, 40);
        return t;
    }

    function texBone() {
        var t = texNew(), y;
        tBrick(t, C_BONE, C_CREAM, C_LTGRAY, C_GRAY, 8, 8);
        for (y = 3; y < 32; y += 9) {
            tRect(t, 2, y, 20, y + 2, C_CREAM);
            tSet(t, 21, y + 1, C_CREAM);
            tSet(t, 22, y + 1, C_CREAM);
            tRect(t, 12, y + 4, 29, y + 6, C_OFFWH);
        }
        tSpeckle(t, C_LTGRAY, 50);
        return t;
    }

    // A heavy blast door: two leaves with a coloured key reader in the middle.
    function texDoor(keyCol) {
        var t = texNew(), x, y;
        tMetalPanel(t, C_DKGRAY, C_GRAY, C_INK, C_SILVER, C_INK);
        tVL(t, 15, 0, 31, C_INK);
        tVL(t, 16, 0, 31, C_GRAY);
        for (x = 0; x < 32; x++) {
            if ((x & 2) === 0) { tSet(t, x, 2, keyCol); tSet(t, x, 3, keyCol); }
        }
        tHL(t, 0, 31, 1, C_INK);
        tHL(t, 0, 31, 4, C_INK);
        tBevel(t, 11, 13, 20, 22, C_INK, C_GRAY, C_INK);
        tRect(t, 13, 15, 18, 20, keyCol);
        tRect(t, 14, 16, 17, 19, C_BLACK);
        tSet(t, 15, 17, keyCol);
        tSet(t, 16, 18, keyCol);
        for (y = 8; y < 32; y += 9) {
            tSet(t, 2, y, C_SILVER);
            tSet(t, 29, y, C_SILVER);
        }
        tBevel(t, 0, 0, 31, 31, tGet(t, 1, 1), C_GRAY, C_INK);
        return t;
    }
