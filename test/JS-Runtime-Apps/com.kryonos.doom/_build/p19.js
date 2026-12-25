
    // =========================================================================
    //  LEVEL 3 - HELL'S CORE
    // =========================================================================
    var LEVEL_3 = {
        name: "HELL'S CORE",
        par: 180,
        start: { x: 6.5, y: 28.5, a: -2.3561945 },
        areas: [
            A(2, 25, 7, 6, T_GORE, C_MAROON, C_BLACK),         // INFERNO ENTRANCE
            A(2, 14, 36, 7, T_BLOOD, C_MAROON, C_DKRED),       // BLOOD HALL
            A(12, 2, 16, 8, T_SKULL, C_MAROON, C_DKRED),       // CATHEDRAL
            A(30, 2, 8, 8, T_FLESH, C_DKRED, C_BLACK),         // GORE NEST
            A(2, 2, 8, 8, T_BONE, C_LTGRAY, C_DKRED),          // CRIMSON VAULT
            A(10, 23, 12, 8, T_MOSS, C_DKGREEN, C_BLACK),      // FIRE PIT
            A(24, 24, 8, 7, T_EXIT, C_DKGREEN, C_BLACK),       // THE CORE
            A(33, 25, 5, 5, T_SECRET, C_GOLD, C_BLACK),        // SECRET VAULT
            // corridors
            A(5, 21, 1, 4, T_GORE, C_MAROON, C_BLACK),
            A(19, 21, 1, 2, T_MOSS, C_DKGREEN, C_BLACK),
            A(27, 21, 1, 3, T_EXIT, C_DKGREEN, C_BLACK),
            A(4, 10, 1, 4, T_BONE, C_LTGRAY, C_DKRED),
            A(19, 10, 1, 4, T_SKULL, C_MAROON, C_DKRED),
            A(33, 10, 1, 4, T_FLESH, C_DKRED, C_BLACK),
            A(22, 27, 2, 1, T_MOSS, C_DKGREEN, C_BLACK),
            A(32, 27, 1, 1, T_SECRET, C_GOLD, C_BLACK)
        ],
        doors: [
            [5, 22, DOOR_NORMAL],
            [19, 21, DOOR_NORMAL],
            [27, 22, DOOR_YELLOW],
            [4, 11, DOOR_NORMAL],
            [19, 11, DOOR_BLUE],
            [33, 11, DOOR_RED],
            [32, 27, DOOR_SECRET]
        ],
        monsters: [
            [3.5, 3.5, MON_IMP], [7.5, 4.5, MON_DEMON], [5.5, 8.5, MON_CACO],
            [14.5, 4.5, MON_DEMON], [20.5, 3.5, MON_CACO],
            [25.5, 5.5, MON_BARON], [17.5, 8.5, MON_IMP],
            [23.5, 8.5, MON_IMP], [21.5, 6.5, MON_SHOTGUN],
            [32.5, 3.5, MON_BARON], [36.5, 6.5, MON_CACO],
            [30.5, 8.5, MON_DEMON],
            [6.5, 16.5, MON_IMP], [13.5, 18.5, MON_DEMON],
            [22.5, 15.5, MON_CACO], [30.5, 18.5, MON_IMP],
            [35.5, 15.5, MON_BARON], [10.5, 19.5, MON_SHOTGUN],
            [26.5, 16.5, MON_ZOMBIE], [36.5, 19.5, MON_SHOTGUN],
            [4.5, 28.5, MON_ZOMBIE], [7.5, 26.5, MON_IMP],
            [12.5, 25.5, MON_DEMON], [19.5, 28.5, MON_DEMON],
            [15.5, 29.5, MON_CACO], [11.5, 29.5, MON_IMP],
            [20.5, 24.5, MON_BARON],
            [26.5, 26.5, MON_BARON], [29.5, 29.5, MON_CACO],
            [25.5, 29.5, MON_DEMON],
            [35.5, 27.5, MON_BARON], [36.5, 29.5, MON_CACO]
        ],
        items: [
            [3.5, 8.5, IT_ARMOR], [8.5, 2.5, IT_HEALTH_MED], [6.5, 5.5, IT_SHELLS],
            [13.5, 2.5, IT_HEALTH_MED], [19.5, 2.5, IT_W_ROCKET],
            [26.5, 2.5, IT_ARMOR], [16.5, 6.5, IT_BERSERK],
            [24.5, 6.5, IT_BELT], [21.5, 8.5, IT_KEY_RED],
            [31.5, 2.5, IT_KEY_YELLOW], [36.5, 2.5, IT_W_PLASMA],
            [34.5, 8.5, IT_CELL], [31.5, 6.5, IT_SOULSPHERE],
            [4.5, 15.5, IT_KEY_BLUE], [9.5, 17.5, IT_HEALTH_SMALL],
            [15.5, 15.5, IT_SHELLS], [27.5, 17.5, IT_AMMOBOX],
            [33.5, 16.5, IT_HEALTH_MED], [20.5, 20.5, IT_ARMOR_BONUS],
            [36.5, 20.5, IT_ROCKET_AMMO], [3.5, 20.5, IT_CELL],
            [3.5, 26.5, IT_HEALTH_SMALL], [6.5, 30.5, IT_CLIP],
            [11.5, 24.5, IT_ROCKET_AMMO], [17.5, 24.5, IT_HEALTH_MED],
            [21.5, 29.5, IT_CELL], [13.5, 30.5, IT_BERSERK],
            [25.5, 24.5, IT_HEALTH_MED], [30.5, 24.5, IT_SHELLS],
            [27.5, 26.5, IT_EXIT],
            [34.5, 25.5, IT_SOULSPHERE], [36.5, 25.5, IT_ARMOR]
        ]
    };

    var LEVELS = [LEVEL_1, LEVEL_2, LEVEL_3];
    var NUM_LEVELS = 3;
