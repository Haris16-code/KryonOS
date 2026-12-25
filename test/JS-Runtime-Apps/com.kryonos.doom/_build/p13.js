
    function itemAmmoBox(kind) {
        var s = sprNew(IT_SZ, IT_SZ);
        var body, hi, lo, bullet, i;
        if (kind === 1) { body = C_LEATHER; hi = C_TAN; lo = C_DKBROWN; bullet = C_GOLD; }
        else if (kind === 2) { body = C_MAROON; hi = C_RED; lo = C_DKRED; bullet = C_GOLD; }
        else if (kind === 3) { body = C_DKGREEN; hi = C_GREEN; lo = C_BLACK; bullet = C_LTGREEN; }
        else { body = C_GRAY; hi = C_LTGRAY; lo = C_DKGRAY; bullet = C_GOLD; }
        sRect(s, 2, 6, 11, 12, body);
        sRect(s, 2, 6, 11, 6, hi);
        sRect(s, 2, 12, 11, 12, lo);
        sRect(s, 11, 6, 11, 12, lo);
        for (i = 3; i <= 9; i += 3) {
            sRect(s, i, 3, i + 1, 6, bullet);
            sSet(s, i, 2, bullet);
            sSet(s, i + 1, 2, bullet);
        }
        sOutline(s, C_BLACK);
        return s;
    }

    function itemRocket() {
        var s = sprNew(IT_SZ, IT_SZ);
        sRect(s, 6, 4, 8, 12, C_LTGRAY);
        sRect(s, 6, 4, 6, 12, C_SILVER);
        sRect(s, 8, 4, 8, 12, C_GRAY);
        sRect(s, 5, 2, 9, 4, C_RED);
        sSet(s, 7, 1, C_MAROON);
        sRect(s, 4, 10, 5, 11, C_DKGRAY);
        sRect(s, 9, 10, 10, 11, C_DKGRAY);
        sRect(s, 6, 12, 8, 12, C_ORANGE);
        sOutline(s, C_BLACK);
        return s;
    }

    function itemKey(colA, colB) {
        var s = sprNew(IT_SZ, IT_SZ);
        sRect(s, 2, 4, 11, 10, C_OFFWH);
        sRect(s, 2, 4, 11, 5, C_WHITE);
        sRect(s, 2, 9, 11, 10, C_LTGRAY);
        sRect(s, 3, 6, 10, 8, colA);
        sRect(s, 4, 7, 9, 7, colB);
        sRect(s, 9, 3, 11, 4, C_SILVER);
        sRect(s, 6, 3, 7, 4, colB);
        sOutline(s, C_BLACK);
        return s;
    }

    function itemWeapon(kind) {
        var s = sprNew(IT_SZ, IT_SZ);
        if (kind === WEAPON_SHOTGUN) {
            sRect(s, 4, 1, 6, 11, C_DKGRAY);
            sRect(s, 4, 1, 4, 11, C_GRAY);
            sRect(s, 6, 1, 6, 11, C_INK);
            sRect(s, 7, 6, 12, 9, C_BROWN);
            sRect(s, 7, 6, 12, 6, C_LEATHER);
            sRect(s, 4, 12, 9, 13, C_DKBROWN);
        } else if (kind === WEAPON_CHAINGUN) {
            sRect(s, 3, 2, 10, 9, C_GRAY);
            sRect(s, 3, 2, 10, 3, C_LTGRAY);
            sRect(s, 3, 9, 10, 9, C_DKGRAY);
            sRect(s, 5, 1, 8, 2, C_SILVER);
            sRect(s, 4, 10, 9, 13, C_INK);
            sRect(s, 2, 5, 3, 7, C_LTGRAY);
        } else if (kind === WEAPON_ROCKET) {
            sRect(s, 2, 3, 11, 9, C_DKGREEN);
            sRect(s, 2, 3, 11, 4, C_GREEN);
            sRect(s, 2, 9, 11, 9, C_BLACK);
            sEllipse(s, 9, 6, 2.4, 2.6, C_BLACK);
            sRect(s, 4, 10, 8, 13, C_DKGRAY);
        } else {
            sRect(s, 1, 3, 12, 8, C_NAVY);
            sRect(s, 1, 3, 12, 4, C_BLUE);
            sRect(s, 2, 9, 11, 10, C_LTBLUE);
            sRect(s, 5, 2, 8, 3, C_LTBLUE);
            sRect(s, 9, 5, 13, 6, C_CREAM);
            sRect(s, 3, 11, 8, 13, C_INK);
        }
        sOutline(s, C_BLACK);
        return s;
    }

    function itemExitSwitch() {
        var s = sprNew(IT_SZ, IT_SZ);
        sRect(s, 1, 1, 12, 12, C_DKGRAY);
        sRect(s, 2, 2, 11, 11, C_GRAY);
        sRect(s, 3, 3, 10, 10, C_RED);
        sRect(s, 3, 3, 10, 4, C_BRIGHTRED);
        sRect(s, 5, 5, 8, 8, C_LTGOLD);
        sRect(s, 6, 6, 7, 7, C_WHITE);
        sOutline(s, C_BLACK);
        return s;
    }
