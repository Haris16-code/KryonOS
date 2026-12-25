
    // =========================================================================
    // 12. PICKUP / PROP SPRITES  (14 x 14)
    // =========================================================================
    var IT_SZ = 14;

    function itemHealth(big) {
        var s = sprNew(IT_SZ, IT_SZ);
        var x0 = big ? 1 : 3, x1 = big ? 12 : 10;
        var y0 = big ? 3 : 6, y1 = 12;
        sRect(s, x0, y0, x1, y1, C_WHITE);
        sRect(s, x0, y0, x1, y0, C_OFFWH);
        sRect(s, x0, y1, x1, y1, C_LTGRAY);
        sRect(s, x1, y0, x1, y1, C_LTGRAY);
        var mx = (x0 + x1) >> 1, my = (y0 + y1) >> 1;
        sRect(s, mx - 1, my - 2, mx, my + 1, C_RED);
        sRect(s, mx - 2, my - 1, mx + 1, my, C_RED);
        if (big) sRect(s, 3, y1 - 1, 4, y1 - 1, C_GRAY);
        sOutline(s, C_BLACK);
        return s;
    }

    function itemArmor(bonus) {
        var s = sprNew(IT_SZ, IT_SZ);
        var body = bonus ? C_GREEN : C_LTGREEN;
        var dark = bonus ? C_DKGREEN : C_GREEN;
        sEllipse(s, 6.5, 5.5, 4.2, 3.6, body);
        sRect(s, 2, 5, 11, 11, body);
        sRect(s, 3, 11, 10, 12, dark);
        sRect(s, 5, 4, 8, 7, C_DKGREEN);
        sRect(s, 6, 5, 7, 7, C_BLACK);
        sRect(s, 2, 5, 3, 11, C_LTGREEN);
        if (!bonus) {
            sRect(s, 1, 3, 12, 12, C_PURPLE);
            sRect(s, 3, 5, 10, 10, C_LTGREEN);
            sRect(s, 4, 6, 9, 8, C_DKGREEN);
            sEllipse(s, 6.5, 3.5, 3.4, 2.4, C_VIOLET);
        }
        sOutline(s, C_BLACK);
        return s;
    }

    function itemSoulsphere() {
        var s = sprNew(IT_SZ, IT_SZ);
        sEllipse(s, 6.5, 7, 5.0, 5.6, C_BLUE);
        sEllipse(s, 6.5, 7, 4.0, 4.6, C_LTBLUE);
        sEllipse(s, 5.0, 5.2, 1.8, 2.0, C_WHITE);
        sSet(s, 9, 4, C_WHITE);
        sSet(s, 4, 10, C_NAVY);
        sSet(s, 10, 9, C_NAVY);
        sOutline(s, C_BLACK);
        return s;
    }

    function itemBerserk() {
        var s = sprNew(IT_SZ, IT_SZ);
        sRect(s, 2, 4, 11, 12, C_WHITE);
        sRect(s, 2, 4, 11, 5, C_OFFWH);
        sRect(s, 2, 12, 11, 12, C_LTGRAY);
        sRect(s, 5, 6, 8, 10, C_GREEN);
        sRect(s, 6, 7, 7, 8, C_DKGREEN);
        sRect(s, 9, 2, 11, 3, C_LTGRAY);
        sOutline(s, C_BLACK);
        return s;
    }
