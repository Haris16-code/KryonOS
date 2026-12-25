
    // =========================================================================
    // 17. STATUS BAR FACE  (20 x 20) - reacts to health and to killing streaks
    // =========================================================================
    var FACE_W = 20, FACE_H = 20;
    var NUM_FACES = 7;
    var FACE_SPR = new Array(NUM_FACES);

    function paintFace(state) {
        var s = sprNew(FACE_W, FACE_H);
        var skin = (state >= 3) ? C_LEATHER : C_TAN;
        var skinD = (state >= 3) ? C_BROWN : C_LEATHER;
        var i;

        // skull / face block
        sEllipse(s, 9.5, 11.5, 6.4, 7.6, skin);
        sRect(s, 4, 11, 15, 16, skin);
        sEllipse(s, 9.5, 16.5, 4.6, 2.6, skinD);

        // hair
        sEllipse(s, 9.5, 6.4, 7.0, 5.0, C_DKBROWN);
        sRect(s, 3, 4, 16, 7, C_DKBROWN);
        sSet(s, 2, 7, C_DKBROWN); sSet(s, 17, 7, C_DKBROWN);
        sEllipse(s, 9.5, 5.2, 5.6, 3.0, C_BROWN);

        // eyes
        if (state === 5) {
            // dead - crossed out eyes
            sRect(s, 4, 9, 7, 12, C_WHITE);
            sRect(s, 12, 9, 15, 12, C_WHITE);
            for (i = 0; i < 3; i++) {
                sSet(s, 4 + i, 9 + i, C_BLACK); sSet(s, 6 - i, 9 + i, C_BLACK);
            }
            for (i = 0; i < 3; i++) {
                sSet(s, 12 + i, 9 + i, C_BLACK); sSet(s, 14 - i, 9 + i, C_BLACK);
            }
        } else {
            sRect(s, 4, 9, 7, 11, C_WHITE);
            sRect(s, 12, 9, 15, 11, C_WHITE);
            var py = (state >= 3) ? 10 : 10;
            sRect(s, 5, py, 6, py, (state === 6) ? C_RED : C_BLUE);
            sRect(s, 13, py, 14, py, (state === 6) ? C_RED : C_BLUE);
            sSet(s, 5, py - 1, C_BLACK); sSet(s, 13, py - 1, C_BLACK);
        }

        // brow - lowers as the marine gets angrier / more hurt
        var browY = (state >= 2) ? 7 : 8;
        if (state === 6) browY = 6;
        sRect(s, 4, browY, 7, browY, C_DKBROWN);
        sRect(s, 12, browY, 15, browY, C_DKBROWN);
        if (state === 6) {
            sSet(s, 4, browY + 1, C_DKBROWN);
            sSet(s, 15, browY + 1, C_DKBROWN);
        }

        // nose
        sRect(s, 9, 11, 10, 14, skinD);
        sSet(s, 9, 12, C_BROWN);

        // mouth
        if (state === 5) {
            sEllipse(s, 9.5, 16.5, 2.6, 1.8, C_BLACK);
        } else if (state === 6) {
            sRect(s, 6, 15, 13, 17, C_BLACK);
            sRect(s, 7, 15, 12, 15, C_WHITE);
            sRect(s, 7, 17, 12, 17, C_WHITE);
        } else if (state >= 2) {
            sRect(s, 6, 16, 13, 16, C_MAROON);
            sSet(s, 7, 16, C_BLACK); sSet(s, 10, 16, C_BLACK);
        } else {
            sRect(s, 7, 16, 12, 16, C_MAROON);
            sSet(s, 8, 15, C_MAROON); sSet(s, 11, 15, C_MAROON);
        }

        // blood overlay scaled by damage
        var blood = [0, 1, 2, 4, 6, 5, 0][state];
        for (i = 0; i < blood; i++) {
            var bx = 3 + FM.noise(14);
            sRect(s, bx, 3, bx, 3 + FM.noise(3), C_MAROON);
            if (i % 3 === 0) sSet(s, bx, 6, C_RED);
        }
        if (state === 3) {
            sRect(s, 7, 16, 12, 18, C_MAROON);
            sSet(s, 9, 18, C_RED);
        }

        return s;
    }

    function buildFaceSprites() {
        for (var i = 0; i < NUM_FACES; i++) FACE_SPR[i] = paintFace(i);
    }
    buildFaceSprites();

    // Face state is chosen from health, then overridden by a kill streak.
    function faceForPlayer(health, rampage) {
        if (health <= 0) return 5;
        if (rampage > 0) return 6;
        if (health >= 80) return 0;
        if (health >= 60) return 1;
        if (health >= 40) return 2;
        if (health >= 20) return 3;
        return 4;
    }
