
    // =========================================================================
    // 15. WEAPON SYSTEM DATA
    // =========================================================================
    var WEAPON_FIST = 0, WEAPON_PISTOL = 1, WEAPON_SHOTGUN = 2;
    var WEAPON_CHAINGUN = 3, WEAPON_ROCKET = 4, WEAPON_PLASMA = 5;
    var NUM_WEAPONS = 6;

    var AMMO_BULLETS = 0, AMMO_SHELLS = 1, AMMO_ROCKETS = 2, AMMO_CELLS = 3;
    var NUM_AMMO = 4;

    var AMMO_NAME = ["BULL", "SHEL", "RCKT", "CELL"];
    var AMMO_MAX = [200, 50, 50, 300];
    var AMMO_PICKUP_SMALL = [10, 4, 1, 20];
    var AMMO_PICKUP_LARGE = [50, 20, 5, 100];

    // name, ammo type, ammo per shot, damage per shot, spread (rad), pellets,
    // cooldown ms, sound id, is melee, is projectile
    var WEAPON_NAME = ["FIST", "PISTOL", "SHOTGUN", "CHAINGUN", "ROCKET", "PLASMA"];

    buildItemSprites();

    // =========================================================================
    // 16. FIRST PERSON WEAPON SPRITES  (32 x 26, anchored bottom-centre)
    // =========================================================================
    var W_SPR_W = 32, W_SPR_H = 26;
    var WEAPON_SPR = new Array(NUM_WEAPONS);
    var MUZZLE_FLASH = null;

    function paintWeaponFist() {
        var s = sprNew(W_SPR_W, W_SPR_H);
        sEllipse(s, 22, 15, 5.2, 4.6, C_TAN);
        sEllipse(s, 22, 14, 4.0, 3.2, C_CREAM);
        sRect(s, 19, 9, 21, 12, C_CREAM);
        sRect(s, 23, 9, 25, 12, C_CREAM);
        sRect(s, 19, 15, 25, 19, C_LEATHER);
        sEllipse(s, 10, 21, 5.0, 4.2, C_TAN);
        sEllipse(s, 10, 20, 3.8, 3.0, C_CREAM);
        sRect(s, 7, 16, 9, 19, C_CREAM);
        sRect(s, 11, 16, 13, 19, C_CREAM);
        sOutline(s, C_BLACK);
        return s;
    }

    function paintWeaponPistol() {
        var s = sprNew(W_SPR_W, W_SPR_H);
        sRect(s, 14, 4, 18, 17, C_DKGRAY);
        sRect(s, 14, 4, 14, 17, C_GRAY);
        sRect(s, 18, 4, 18, 17, C_INK);
        sRect(s, 13, 4, 19, 8, C_GRAY);
        sRect(s, 13, 4, 19, 5, C_SILVER);
        sRect(s, 15, 2, 17, 4, C_INK);
        sSet(s, 15, 1, C_BLACK); sSet(s, 17, 1, C_BLACK);
        sRect(s, 14, 17, 19, 22, C_DKBROWN);
        sEllipse(s, 16, 22, 5.4, 4.2, C_TAN);
        sRect(s, 12, 20, 21, 25, C_TAN);
        sRect(s, 12, 23, 21, 25, C_LEATHER);
        sRect(s, 15, 20, 17, 21, C_CREAM);
        sOutline(s, C_BLACK);
        return s;
    }

    function paintWeaponShotgun() {
        var s = sprNew(W_SPR_W, W_SPR_H);
        var i;
        for (i = 0; i < 2; i++) {
            sRect(s, 12 + i * 4, 2, 14 + i * 4, 19, C_DKGRAY);
            sRect(s, 12 + i * 4, 2, 12 + i * 4, 19, C_GRAY);
            sRect(s, 14 + i * 4, 2, 14 + i * 4, 19, C_INK);
            sRect(s, 12 + i * 4, 2, 14 + i * 4, 3, C_SILVER);
        }
        sRect(s, 10, 12, 20, 17, C_BROWN);
        sRect(s, 10, 12, 20, 13, C_LEATHER);
        sRect(s, 10, 16, 20, 17, C_DKBROWN);
        for (i = 10; i < 20; i += 3) sRect(s, i, 13, i, 16, C_DKBROWN);
        sRect(s, 13, 17, 22, 24, C_DKBROWN);
        sRect(s, 13, 17, 22, 18, C_LEATHER);
        sEllipse(s, 12, 21, 4.6, 4.0, C_TAN);
        sEllipse(s, 22, 22, 4.4, 3.6, C_TAN);
        sOutline(s, C_BLACK);
        return s;
    }

    function paintWeaponChaingun() {
        var s = sprNew(W_SPR_W, W_SPR_H);
        sRect(s, 13, 1, 19, 17, C_GRAY);
        sRect(s, 13, 1, 13, 17, C_LTGRAY);
        sRect(s, 19, 1, 19, 17, C_DKGRAY);
        var i;
        for (i = 0; i < 5; i++) {
            sRect(s, 13 + (i % 3) * 2, 2 + i * 3, 14 + (i % 3) * 2, 3 + i * 3, C_INK);
        }
        sRect(s, 11, 2, 12, 17, C_DKGRAY);
        sRect(s, 20, 2, 21, 17, C_DKGRAY);
        sRect(s, 10, 17, 22, 25, C_GRAY);
        sRect(s, 10, 17, 22, 18, C_LTGRAY);
        sRect(s, 10, 24, 22, 25, C_INK);
        sRect(s, 13, 19, 19, 23, C_INK);
        sEllipse(s, 12, 22, 4.2, 3.6, C_TAN);
        sEllipse(s, 21, 23, 4.0, 3.4, C_TAN);
        sOutline(s, C_BLACK);
        return s;
    }

    function paintWeaponRocket() {
        var s = sprNew(W_SPR_W, W_SPR_H);
        sRect(s, 10, 2, 22, 20, C_DKGREEN);
        sRect(s, 10, 2, 10, 20, C_GREEN);
        sRect(s, 22, 2, 22, 20, C_BLACK);
        sEllipse(s, 16, 3, 5.6, 2.8, C_BLACK);
        sEllipse(s, 16, 3, 4.0, 1.7, C_DKGRAY);
        sRect(s, 12, 8, 20, 9, C_BLACK);
        sRect(s, 12, 13, 20, 14, C_BLACK);
        sRect(s, 12, 17, 20, 19, C_DKGRAY);
        sRect(s, 13, 20, 19, 25, C_INK);
        sEllipse(s, 13, 23, 4.2, 3.4, C_TAN);
        sRect(s, 18, 21, 21, 25, C_LEATHER);
        sOutline(s, C_BLACK);
        return s;
    }

    function paintWeaponPlasma() {
        var s = sprNew(W_SPR_W, W_SPR_H);
        sRect(s, 11, 2, 21, 19, C_NAVY);
        sRect(s, 11, 2, 11, 19, C_BLUE);
        sRect(s, 21, 2, 21, 19, C_DKNAVY);
        sEllipse(s, 16, 3, 5.2, 2.6, C_BLUE);
        sEllipse(s, 16, 3, 3.2, 1.5, C_LTBLUE);
        sRect(s, 13, 7, 19, 8, C_LTBLUE);
        sRect(s, 13, 12, 19, 13, C_LTBLUE);
        sRect(s, 12, 15, 20, 19, C_BLACK);
        sRect(s, 14, 16, 18, 18, C_BLUE);
        sRect(s, 12, 19, 20, 25, C_INK);
        sEllipse(s, 12, 23, 4.0, 3.4, C_TAN);
        sEllipse(s, 21, 24, 3.8, 3.0, C_TAN);
        sOutline(s, C_BLACK);
        return s;
    }

    function buildWeaponSprites() {
        WEAPON_SPR[WEAPON_FIST] = paintWeaponFist();
        WEAPON_SPR[WEAPON_PISTOL] = paintWeaponPistol();
        WEAPON_SPR[WEAPON_SHOTGUN] = paintWeaponShotgun();
        WEAPON_SPR[WEAPON_CHAINGUN] = paintWeaponChaingun();
        WEAPON_SPR[WEAPON_ROCKET] = paintWeaponRocket();
        WEAPON_SPR[WEAPON_PLASMA] = paintWeaponPlasma();

        var s = sprNew(16, 16);
        MUZZLE_FLASH = s;
        sEllipse(s, 7.5, 7.5, 7.2, 6.4, C_LTGOLD);
        sEllipse(s, 7.5, 7.5, 4.6, 4.0, C_CREAM);
        sEllipse(s, 7.5, 7.5, 2.2, 2.0, C_WHITE);
        sRect(s, 7, 0, 8, 15, C_LTGOLD);
        sRect(s, 0, 7, 15, 8, C_LTGOLD);
    }
    buildWeaponSprites();
