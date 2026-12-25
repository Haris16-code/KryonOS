
    // =========================================================================
    // 13. PROJECTILE / EFFECT SPRITES
    // =========================================================================
    function ballSprite(r, colOuter, colMid, colCore) {
        var n = r * 2 + 2;
        var s = sprNew(n, n);
        var c = (n >> 1) - 0.5;
        sEllipse(s, c, c, r, r, colOuter);
        sEllipse(s, c, c, r - 1, r - 1, colMid);
        sEllipse(s, c - 0.5, c - 0.5, r - 2, r - 2, colCore);
        return s;
    }

    var SPR_FIREBALL = null, SPR_PLASMA = null, SPR_ROCKET = null;
    var SPR_PUFF = null, SPR_BLOOD = null, SPR_SPARK = null;

    function buildEffectSprites() {
        SPR_FIREBALL = ballSprite(4, C_DKRED, C_ORANGE, C_LTGOLD);
        SPR_PLASMA = ballSprite(4, C_NAVY, C_BLUE, C_LTBLUE);

        var s = sprNew(10, 10);
        SPR_ROCKET = s;
        sRect(s, 4, 1, 5, 8, C_LTGRAY);
        sRect(s, 4, 1, 4, 8, C_SILVER);
        sSet(s, 4, 0, C_DKGRAY);
        sSet(s, 5, 0, C_DKGRAY);
        sRect(s, 2, 7, 7, 9, C_RED);
        sRect(s, 3, 8, 6, 9, C_ORANGE);
        sSet(s, 1, 8, C_DKGRAY);
        sSet(s, 8, 8, C_DKGRAY);
        sOutline(s, C_BLACK);

        s = sprNew(12, 12);
        SPR_PUFF = s;
        sEllipse(s, 5.5, 6, 5.2, 4.6, C_LTGRAY);
        sEllipse(s, 5.5, 6, 3.6, 3.2, C_OFFWH);
        sEllipse(s, 5.5, 5.4, 2.0, 1.8, C_WHITE);
        sSet(s, 2, 3, C_GRAY);
        sSet(s, 9, 8, C_GRAY);

        s = sprNew(8, 8);
        SPR_BLOOD = s;
        sEllipse(s, 3.5, 3.5, 3.2, 3.0, C_MAROON);
        sEllipse(s, 3.5, 3.5, 2.2, 2.1, C_RED);
        sEllipse(s, 3.5, 3.2, 1.0, 1.0, C_BRIGHTRED);

        s = sprNew(8, 8);
        SPR_SPARK = s;
        sRect(s, 3, 0, 4, 7, C_LTGOLD);
        sRect(s, 0, 3, 7, 4, C_LTGOLD);
        sRect(s, 3, 3, 4, 4, C_WHITE);
        sSet(s, 2, 2, C_CREAM); sSet(s, 5, 5, C_CREAM);
        sSet(s, 5, 2, C_CREAM); sSet(s, 2, 5, C_CREAM);
    }

    // =========================================================================
    // 14. PICKUP ID TABLE  (mapped to loaded sprites once weapons are defined)
    // =========================================================================
    var IT_HEALTH_SMALL = 0, IT_HEALTH_MED = 1, IT_ARMOR_BONUS = 2, IT_ARMOR = 3;
    var IT_SOULSPHERE = 4, IT_BERSERK = 5;
    var IT_CLIP = 6, IT_AMMOBOX = 7, IT_SHELLS = 8, IT_BELT = 9;
    var IT_ROCKET_AMMO = 10, IT_CELL = 11;
    var IT_KEY_BLUE = 12, IT_KEY_RED = 13, IT_KEY_YELLOW = 14;
    var IT_W_SHOTGUN = 15, IT_W_CHAINGUN = 16, IT_W_ROCKET = 17, IT_W_PLASMA = 18;
    var IT_EXIT = 19;
    var NUM_ITEMS = 20;

    var ITEM_SPR = new Array(NUM_ITEMS);
    var ITEM_RADIUS = new Array(NUM_ITEMS);   // pickup radius, world units

    function buildItemSprites() {
        ITEM_SPR[IT_HEALTH_SMALL] = itemHealth(false);
        ITEM_SPR[IT_HEALTH_MED] = itemHealth(true);
        ITEM_SPR[IT_ARMOR_BONUS] = itemArmor(true);
        ITEM_SPR[IT_ARMOR] = itemArmor(false);
        ITEM_SPR[IT_SOULSPHERE] = itemSoulsphere();
        ITEM_SPR[IT_BERSERK] = itemBerserk();
        ITEM_SPR[IT_CLIP] = itemAmmoBox(0);
        ITEM_SPR[IT_AMMOBOX] = itemAmmoBox(1);
        ITEM_SPR[IT_SHELLS] = itemAmmoBox(2);
        ITEM_SPR[IT_BELT] = itemAmmoBox(3);
        ITEM_SPR[IT_ROCKET_AMMO] = itemRocket();
        ITEM_SPR[IT_CELL] = itemAmmoBox(3);
        ITEM_SPR[IT_KEY_BLUE] = itemKey(C_BLUE, C_LTBLUE);
        ITEM_SPR[IT_KEY_RED] = itemKey(C_RED, C_BRIGHTRED);
        ITEM_SPR[IT_KEY_YELLOW] = itemKey(C_GOLD, C_LTGOLD);
        ITEM_SPR[IT_W_SHOTGUN] = itemWeapon(WEAPON_SHOTGUN);
        ITEM_SPR[IT_W_CHAINGUN] = itemWeapon(WEAPON_CHAINGUN);
        ITEM_SPR[IT_W_ROCKET] = itemWeapon(WEAPON_ROCKET);
        ITEM_SPR[IT_W_PLASMA] = itemWeapon(WEAPON_PLASMA);
        ITEM_SPR[IT_EXIT] = itemExitSwitch();

        var i;
        for (i = 0; i < NUM_ITEMS; i++) ITEM_RADIUS[i] = 0.44;
        ITEM_RADIUS[IT_SOULSPHERE] = 0.5;
        ITEM_RADIUS[IT_EXIT] = 0.55;
    }
