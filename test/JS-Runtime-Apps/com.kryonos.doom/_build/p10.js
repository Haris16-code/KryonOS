
    // =========================================================================
    // 10. MONSTER SPRITE ART - parametric Doom style humanoid painter
    //     view  : 0 = facing the camera, 1 = profile, 2 = facing away
    //     frame : 0 = ready, 1 = stride, 2 = attack
    // =========================================================================
    var MON_W = 16, MON_H = 24;

    function paintHumanoid(cfg, view, frame) {
        var s = sprNew(MON_W, MON_H);
        var cx = 8;
        var skin = cfg.skin, skinD = cfg.skinD, skinL = cfg.skinL;
        var cloth = cfg.cloth, clothD = cfg.clothD;
        var pants = cfg.pants, pantsD = cfg.pantsD;
        var gunCol = (cfg.gun === undefined) ? C_INK : cfg.gun;
        var bulk = cfg.bulk | 0;
        var tw = 3 + bulk;                    // torso half width in pixels
        var stride = (frame === 1) ? 1 : 0;
        var attacking = (frame === 2);
        var back = (view === 2);
        var side = (view === 1);
        var x, y;

        // ---------------- legs ------------------------------------------------
        var legTop = 17;
        if (side) {
            sRect(s, cx - 1, legTop, cx + 1, 23, pants);
            sRect(s, cx - 3 - stride, legTop + 1, cx - 2 - stride, 23, pantsD);
            sRect(s, cx + 2 + stride, legTop, cx + 3 + stride, 22, pantsD);
            sRect(s, cx - 4 - stride, 23, cx + 1, 23, C_INK);
            sRect(s, cx + 2 + stride, 22, cx + 4 + stride, 23, C_INK);
        } else {
            sRect(s, cx - tw + 1, legTop, cx - 1, 23, pants);
            sRect(s, cx, legTop, cx + tw - 2, 23, pants);
            sRect(s, cx - tw, 23, cx - 1 - stride, 23, C_INK);
            sRect(s, cx, 23, cx + tw - 1 + stride, 23, C_INK);
            sRect(s, cx - 1, legTop, cx - 1, 22, pantsD);
        }

        // ---------------- torso -----------------------------------------------
        var torsoTop = 9 + (bulk > 1 ? 1 : 0), torsoBot = 16;
        sRect(s, cx - tw, torsoTop, cx + tw - 1, torsoBot, cloth);
        sRect(s, cx - tw, torsoTop, cx - tw, torsoBot, clothD);
        sRect(s, cx + tw - 1, torsoTop, cx + tw - 1, torsoBot, clothD);
        if (!side) {
            sRect(s, cx - tw + 1, torsoTop + 2, cx - tw + 1, torsoBot - 1, clothD);
            if (cfg.ribs) {
                for (y = torsoTop + 1; y < torsoBot; y += 2) {
                    sRect(s, cx - tw + 2, y, cx + tw - 3, y, skinD);
                }
            }
        }

        // ---------------- arms -------------------------------------------------
        var armTop = torsoTop + 1, armBot = torsoBot + 2;
        if (attacking) {
            if (side) {
                sRect(s, cx + tw - 1, torsoTop, cx + tw + 3, torsoTop + 1, skin);
                sRect(s, cx + tw + 1, torsoTop, cx + tw + 3, torsoTop + 1, gunCol);
            } else {
                sRect(s, cx - tw - 1, torsoTop + 1, cx - tw - 1, torsoTop + 3, skin);
                sRect(s, cx + tw, torsoTop + 1, cx + tw, torsoTop + 3, skin);
                sRect(s, cx + tw, torsoTop + 4, cx + tw + 2, torsoTop + 5, gunCol);
                sRect(s, cx - tw - 3, torsoTop + 4, cx - tw - 1, torsoTop + 5, gunCol);
            }
            if (cfg.shooter) {
                sEllipse(s, cx + tw + 3, torsoTop + 4, 2.2, 2.0, C_LTGOLD);
                sEllipse(s, cx + tw + 3, torsoTop + 4, 1.2, 1.1, C_WHITE);
            } else if (cfg.thrower) {
                sEllipse(s, cx + tw + 3, torsoTop + 4, 2.3, 2.1, cfg.eye);
                sEllipse(s, cx + tw + 3, torsoTop + 4, 1.2, 1.1, C_LTGOLD);
            }
        } else {
            sRect(s, cx - tw - 2, armTop, cx - tw - 1, armBot, skinD);
            sRect(s, cx + tw, armTop, cx + tw + 1, armBot, skinD);
            sRect(s, cx - tw - 2, armBot - 1, cx - tw - 1, armBot, skin);
            sRect(s, cx + tw, armBot - 1, cx + tw + 1, armBot, skin);
            // claws / knuckles
            sSet(s, cx - tw - 2, armBot + 1, C_CREAM);
            sSet(s, cx + tw + 1, armBot + 1, C_CREAM);
        }

        // ---------------- head -------------------------------------------------
        var hy = 5 + (bulk > 1 ? 1 : 0);
        var hr = 3.2 + (cfg.bigHead ? 0.9 : 0);
        sEllipse(s, cx - 0.5, hy, hr, hr + 0.4, skin);
        sEllipse(s, cx - 0.5, hy + 2.2, hr - 1.0, 1.6, skinD);
        if (!back) {
            sEllipse(s, cx - 0.5, hy - 1.2, hr - 1.1, hr - 1.2, skinL);
            if (side) {
                sSet(s, cx + 1, hy - 1, cfg.eye);
                sSet(s, cx + 2, hy - 1, C_BLACK);
            } else {
                sSet(s, cx - 3, hy - 1, C_WHITE);
                sSet(s, cx + 2, hy - 1, C_WHITE);
                sSet(s, cx - 3, hy, cfg.eye);
                sSet(s, cx + 2, hy, cfg.eye);
            }
            sSet(s, cx - 2, hy + 2, C_WHITE);
            sSet(s, cx + 1, hy + 2, C_WHITE);
        }
        if (cfg.horns) {
            sRect(s, cx - 4, hy - 4, cx - 4, hy - 2, C_CREAM);
            sRect(s, cx + 3, hy - 4, cx + 3, hy - 2, C_CREAM);
            sSet(s, cx - 5, hy - 5, C_CREAM);
            sSet(s, cx + 4, hy - 5, C_CREAM);
        }
        if (back) {
            sEllipse(s, cx - 0.5, hy - 0.4, hr - 0.3, hr, cfg.hair !== undefined ? cfg.hair : skinD);
        } else if (cfg.hair !== undefined) {
            sEllipse(s, cx - 0.5, hy - 1.7, hr + 0.2, 2.1, cfg.hair);
        }

        sOutline(s, C_BLACK);
        return s;
    }
