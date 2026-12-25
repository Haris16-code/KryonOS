
    // =========================================================================
    // 18. LEVEL / MAP SYSTEM
    // -------------------------------------------------------------------------
    //  Levels are described as lists of rectangular areas plus explicit doors,
    //  monster and item placements. This guarantees connectivity by
    //  construction and keeps each level a compact piece of data.
    //
    //  Area tuple : [x, y, w, h, wallTexture, floorPalette, ceilingPalette]
    // =========================================================================
    var MAP_W = 40, MAP_H = 32;
    var MAP_CELLS = MAP_W * MAP_H;

    var CELL_SOLID = 0, CELL_FLOOR = 1, CELL_DOOR = 2;

    var DOOR_NORMAL = 0, DOOR_BLUE = 1, DOOR_RED = 2, DOOR_YELLOW = 3, DOOR_SECRET = 4;

    function A(x, y, w, h, wall, flr, ceil) {
        return [x, y, w, h, wall, flr, ceil];
    }

    // -------------------------------------------------------------------------
    //  SKILL LEVELS (Doom style)
    // -------------------------------------------------------------------------
    var SKILL_NAME = [
        "I'M TOO YOUNG TO DIE",
        "HEY, NOT TOO ROUGH",
        "HURT ME PLENTY",
        "ULTRA-VIOLENCE",
        "NIGHTMARE!"
    ];
    //                              easy  norm  hard
    var SKILL_MONSTER_SKIP = [2, 1, 0, 0, 0];   // skip every Nth monster
    var SKILL_MONSTER_HP   = [0.7, 0.85, 1.0, 1.15, 1.6];
    var SKILL_MONSTER_SPD  = [0.8, 0.9, 1.0, 1.15, 1.45];
    var SKILL_DAMAGE       = [0.6, 0.8, 1.0, 1.3, 1.8];
    var SKILL_AMMO_SCALE   = [1.6, 1.3, 1.0, 0.85, 0.6];
    var SKILL_RESPAWN      = [0, 0, 0, 0, 1];

    // =========================================================================
    //  LEVEL 1 - TECH BASE
    // =========================================================================
    var LEVEL_1 = {
        name: "TECH BASE",
        par: 90,
        start: { x: 5.5, y: 5.5, a: 0 },
        areas: [
            //     x   y   w   h   wall        floor        ceiling
            A(2, 2, 8, 6, T_STONE, C_GRAY, C_DKGRAY),        // HANGAR
            A(14, 2, 8, 6, T_WOOD, C_BROWN, C_DKGRAY),        // STORAGE
            A(26, 2, 7, 6, T_METAL, C_DKGRAY, C_INK),         // ARMORY
            A(34, 2, 5, 7, T_COMP, C_NAVY, C_BLACK),          // CONTROL
            A(2, 11, 37, 7, T_MARBLE, C_LTGRAY, C_GRAY),      // CENTRAL HALL
            A(3, 21, 9, 8, T_TECH, C_DKGRAY, C_NAVY),         // COMPUTER LAB
            A(16, 21, 8, 8, T_BLOOD, C_MAROON, C_DKRED),      // BLOOD PIT
            A(28, 21, 10, 8, T_METAL, C_DKGREEN, C_BLACK),    // EXIT VAULT
            A(13, 28, 5, 3, T_SECRET, C_GOLD, C_BLACK),       // SECRET VAULT
            // corridors
            A(10, 4, 4, 1, T_STONE, C_GRAY, C_DKGRAY),
            A(22, 4, 4, 1, T_WOOD, C_BROWN, C_DKGRAY),
            A(33, 4, 1, 1, T_METAL, C_DKGRAY, C_INK),
            A(4, 8, 1, 3, T_STONE, C_GRAY, C_DKGRAY),
            A(37, 9, 1, 2, T_COMP, C_NAVY, C_BLACK),
            A(6, 18, 1, 3, T_TECH, C_DKGRAY, C_NAVY),
            A(19, 18, 1, 3, T_BLOOD, C_MAROON, C_DKRED),
            A(32, 18, 1, 3, T_METAL, C_DKGREEN, C_BLACK),
            A(12, 24, 4, 1, T_TECH, C_DKGRAY, C_NAVY),
            A(12, 29, 1, 1, T_TECH, C_DKGRAY, C_NAVY)
        ],
        doors: [
            [11, 4, DOOR_NORMAL],
            [23, 4, DOOR_BLUE],       // blue keycard guards the ARMORY
            [4, 9, DOOR_NORMAL],
            [37, 9, DOOR_NORMAL],
            [6, 19, DOOR_NORMAL],
            [19, 19, DOOR_RED],       // red keycard guards the BLOOD PIT
            [32, 19, DOOR_YELLOW],    // yellow keycard guards the EXIT VAULT
            [13, 24, DOOR_NORMAL],
            [12, 29, DOOR_SECRET]     // hidden route into the SECRET VAULT
        ],
        monsters: [
            [7.5, 3.5, MON_ZOMBIE], [5.5, 6.5, MON_ZOMBIE],
            [16.5, 3.5, MON_ZOMBIE], [20.5, 6.5, MON_SHOTGUN],
            [28.5, 3.5, MON_SHOTGUN], [30.5, 6.5, MON_IMP],
            [36.5, 4.5, MON_SHOTGUN], [37.5, 7.5, MON_ZOMBIE],
            [10.5, 14.5, MON_IMP], [28.5, 16.5, MON_IMP],
            [20.5, 12.5, MON_ZOMBIE], [6.5, 16.5, MON_ZOMBIE],
            [5.5, 23.5, MON_IMP], [10.5, 26.5, MON_IMP],
            [18.5, 24.5, MON_DEMON], [21.5, 26.5, MON_CACO],
            [30.5, 24.5, MON_DEMON], [35.5, 26.5, MON_IMP],
            [14.5, 30.5, MON_ZOMBIE]
        ],
        items: [
            [4.5, 3.5, IT_HEALTH_SMALL], [6.5, 6.5, IT_CLIP],
            [18.5, 5.5, IT_KEY_BLUE], [16.5, 6.5, IT_SHELLS],
            [20.5, 3.5, IT_HEALTH_MED],
            [28.5, 2.5, IT_W_SHOTGUN], [30.5, 2.5, IT_SHELLS],
            [29.5, 6.5, IT_AMMOBOX],
            [35.5, 7.5, IT_ARMOR],
            [2.5, 14.5, IT_HEALTH_MED], [34.5, 13.5, IT_SHELLS],
            [20.5, 17.5, IT_ARMOR_BONUS],
            [4.5, 27.5, IT_W_CHAINGUN], [5.5, 22.5, IT_KEY_RED],
            [9.5, 22.5, IT_CELL], [8.5, 27.5, IT_HEALTH_MED],
            [20.5, 22.5, IT_KEY_YELLOW], [17.5, 27.5, IT_BERSERK],
            [22.5, 27.5, IT_W_ROCKET],
            [30.5, 21.5, IT_ARMOR], [33.5, 22.5, IT_EXIT],
            [36.5, 27.5, IT_SHELLS],
            [14.5, 29.5, IT_ROCKET_AMMO], [16.5, 29.5, IT_SOULSPHERE]
        ]
    };
