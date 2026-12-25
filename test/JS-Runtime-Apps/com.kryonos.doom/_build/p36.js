
    // =========================================================================
    // 38. STATUS BAR / HUD
    // =========================================================================
    var SB_Y = VIEW_H;                  // top of the status bar
    var PANEL_Y = SB_Y + 2;
    var PANEL_H = 40;
    var PANEL_BODY, PANEL_LIGHT, PANEL_DARK;
    var PAN_FACE, PAN_HEALTH, PAN_ARMOR, PAN_WEAPON, PAN_AMMO, PAN_KEYS;

    var Hud = {
        message: "",
        messageTimer: 0,
        rampageTimer: 0,
        rampageKills: 0,
        lastFace: -1
    };

    function Game_setMessage(s) {
        Hud.message = s;
        Hud.messageTimer = 2.6;
    }

    function HUD_layout() {
        SB_Y = VIEW_H;
        PANEL_Y = SB_Y + 1;
        PANEL_BODY = PAL[C_DKGRAY];
        PANEL_LIGHT = PAL[C_GRAY];
        PANEL_DARK = PAL[C_INK];

        if (IS_LANDSCAPE) {
            // LilyGO T-Deck Plus (320x240 widescreen layout)
            PANEL_H = Math.max(30, STATUS_H - 2);
            PAN_HEALTH = [2, PANEL_Y, 60, PANEL_H];
            PAN_ARMOR  = [64, PANEL_Y, 60, PANEL_H];
            PAN_FACE   = [126, PANEL_Y, 34, PANEL_H];
            PAN_WEAPON = [162, PANEL_Y, 44, PANEL_H];
            PAN_AMMO   = [208, PANEL_Y, 66, PANEL_H];
            PAN_KEYS   = [276, PANEL_Y, 42, PANEL_H];
            WPN_DRAW_W = 120;
            WPN_DRAW_H = 98;
        } else {
            // Portrait board (240x320 layout)
            PANEL_H = (STATUS_H >= 140) ? 62 : 40;
            PAN_FACE   = [2, PANEL_Y, 36, PANEL_H];
            PAN_HEALTH = [40, PANEL_Y, 52, PANEL_H];
            PAN_ARMOR  = [94, PANEL_Y, 52, PANEL_H];
            PAN_WEAPON = [148, PANEL_Y, 38, PANEL_H];
            PAN_AMMO   = [188, PANEL_Y, 50, PANEL_H];
            PAN_KEYS   = null;
            if (VIEW_H < 200) { WPN_DRAW_W = 118; WPN_DRAW_H = 96; }
            else { WPN_DRAW_W = 150; WPN_DRAW_H = 122; }
        }

        HUD_layoutButtons();
    }

    function statPanel(p, label, value, valueCol, valueFont) {
        bevelPanel(p[0], p[1], p[2], p[3], PANEL_BODY, PANEL_LIGHT, PANEL_DARK);
        drawTextC(label, p[0] + (p[2] >> 1), p[1] + 2, PAL[C_LTGRAY], 1);
        var fSize = valueFont || (p[3] <= 34 ? 2 : 4);
        var yOff = (p[3] <= 34) ? 14 : ((PANEL_H >= 56) ? 22 : 13);
        drawTextC(value, p[0] + (p[2] >> 1), p[1] + yOff, valueCol, fSize);
    }

    var lastSbHealth = -999, lastSbArmor = -999, lastSbWeapon = -999, lastSbAmmo = -999;
    var lastSbKeys = -1, sbDirty = true;

    function HUD_markDirty() {
        sbDirty = true;
    }

    function HUD_drawStatusBar() {
        // Check if values changed before re-blitting static panels
        var curAmmo = Player.ammo[WEAPON_AMMO_TYPE[Player.weapon]] || 0;
        var curKeys = (Player.keys ? (Player.keys[0] ? 1 : 0) | (Player.keys[1] ? 2 : 0) | (Player.keys[2] ? 4 : 0) : 0);

        if (!sbDirty && Player.health === lastSbHealth && Player.armour === lastSbArmor &&
            Player.weapon === lastSbWeapon && curAmmo === lastSbAmmo && curKeys === lastSbKeys) {
            return;
        }

        sbDirty = false;
        hudPushedThisFrame = true;
        lastSbHealth = Player.health;
        lastSbArmor = Player.armour;
        lastSbWeapon = Player.weapon;
        lastSbAmmo = curAmmo;
        lastSbKeys = curKeys;

        // ---- background plate ---------------------------------------------
        System.fillRect(0, SB_Y, SCREEN_W, STATUS_H, PAL[C_INK]);
        System.fillRect(0, SB_Y, SCREEN_W, 1, PAL[C_GRAY]);

        // ---- face -----------------------------------------------------------
        var f = PAN_FACE;
        var fs = faceForPlayer(Player.health, Hud.rampageTimer > 0 ? 1 : 0);
        if (fs !== Hud.lastFace) {
            bevelPanel(f[0], f[1], f[2], f[3], PANEL_BODY, PANEL_LIGHT, PANEL_DARK);
            var fsz = (PANEL_H <= 34) ? 28 : ((PANEL_H >= 56) ? 40 : 32);
            drawSpriteScaled(FACE_SPR[fs], f[0] + ((f[2] - fsz) >> 1), f[1] + ((f[3] - fsz) >> 1), fsz, fsz);
            Hud.lastFace = fs;
        }

        // ---- health ----------------------------------------------------------
        var hCol = COL_LTGREEN;
        if (Player.health <= 20) hCol = COL_BRED;
        else if (Player.health <= 40) hCol = COL_RED;
        else if (Player.health <= 60) hCol = COL_YELLOW;
        else if (Player.health > 100) hCol = COL_LTBLUE;
        statPanel(PAN_HEALTH, "HEALTH", pad(Player.health, 3), hCol, PANEL_H <= 34 ? 2 : 4);

        // ---- armour ----------------------------------------------------------
        var aCol = COL_LTGREEN;
        if (Player.armour <= 0) aCol = COL_DKGRAY;
        else if (Player.armour <= 40) aCol = COL_RED;
        else if (Player.armour <= 80) aCol = COL_YELLOW;
        statPanel(PAN_ARMOR, "ARMOUR", pad(Player.armour, 3), aCol, PANEL_H <= 34 ? 2 : 4);

        // ---- weapon ----------------------------------------------------------
        var w = Player.weapon;
        var wp = PAN_WEAPON;
        bevelPanel(wp[0], wp[1], wp[2], wp[3], PANEL_BODY, PANEL_LIGHT, PANEL_DARK);
        drawTextC("WEAPON", wp[0] + (wp[2] >> 1), wp[1] + 2, PAL[C_LTGRAY], 1);
        drawTextC("" + (w + 1), wp[0] + (wp[2] >> 1),
            wp[1] + (PANEL_H <= 34 ? 14 : ((PANEL_H >= 56) ? 22 : 13)), COL_WHITE, PANEL_H <= 34 ? 2 : 4);

        // ---- ammo -------------------------------------------------------------
        var at = WEAPON_AMMO_TYPE[w];
        var aVal, aLab, aAmCol = COL_GOLD;
        if (at < 0) { aVal = "--"; aLab = "FIST"; }
        else {
            aVal = "" + Player.ammo[at];
            aLab = AMMO_NAME[at];
            if (Player.ammo[at] <= 0) aAmCol = COL_RED;
            else if (Player.ammo[at] < 10) aAmCol = COL_ORANGE;
        }
        var ap = PAN_AMMO;
        bevelPanel(ap[0], ap[1], ap[2], ap[3], PANEL_BODY, PANEL_LIGHT, PANEL_DARK);
        drawTextC(aLab, ap[0] + (ap[2] >> 1), ap[1] + 2, PAL[C_LTGRAY], 1);
        drawTextC(aVal, ap[0] + (ap[2] >> 1),
            ap[1] + (PANEL_H <= 34 ? 14 : ((PANEL_H >= 56) ? 30 : 17)), aAmCol, 2);

        // ---- landscape keys panel --------------------------------------------
        if (IS_LANDSCAPE && PAN_KEYS) {
            var kp = PAN_KEYS;
            bevelPanel(kp[0], kp[1], kp[2], kp[3], PANEL_BODY, PANEL_LIGHT, PANEL_DARK);
            drawTextC("KEYS", kp[0] + (kp[2] >> 1), kp[1] + 2, PAL[C_LTGRAY], 1);
            var kx = kp[0] + 8;
            if (Player.keys && Player.keys[0]) System.fillRect(kx, kp[1] + 15, 6, 10, PAL[C_BLUE]);
            if (Player.keys && Player.keys[1]) System.fillRect(kx + 9, kp[1] + 15, 6, 10, PAL[C_GOLD]);
            if (Player.keys && Player.keys[2]) System.fillRect(kx + 18, kp[1] + 15, 6, 10, PAL[C_RED]);
        }
    }
