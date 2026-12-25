
    // =========================================================================
    //  LEVEL 2 - SLIME REFINERY
    // =========================================================================
    var LEVEL_2 = {
        name: "SLIME REFINERY",
        par: 140,
        start: { x: 5.5, y: 26.5, a: -1.5707963 },
        areas: [
            A(2, 22, 9, 8, T_BRICK, C_BROWN, C_DKGRAY),        // RECEIVING
            A(2, 2, 10, 8, T_RUST, C_DKGRAY, C_INK),           // REFINERY
            A(15, 2, 9, 7, T_GRATE, C_DKGRAY, C_BLACK),        // PUMP ROOM
            A(27, 2, 11, 7, T_HAZARD, C_GOLD, C_DKGRAY),       // STORAGE
            A(2, 12, 36, 6, T_SUPPORT, C_GRAY, C_DKGRAY),      // CATWALK
            A(14, 21, 10, 9, T_SLIME, C_DKGREEN, C_DKGREEN),   // SLIME PIT
            A(26, 20, 12, 10, T_METAL, C_DKGRAY, C_NAVY),      // REACTOR
            // corridors
            A(3, 10, 1, 2, T_RUST, C_DKGRAY, C_INK),
            A(19, 9, 1, 3, T_GRATE, C_DKGRAY, C_BLACK),
            A(32, 9, 1, 3, T_HAZARD, C_GOLD, C_DKGRAY),
            A(5, 18, 1, 4, T_BRICK, C_BROWN, C_DKGRAY),
            A(18, 18, 1, 3, T_SLIME, C_DKGREEN, C_DKGREEN),
            A(31, 18, 1, 2, T_METAL, C_DKGRAY, C_NAVY),
            A(11, 25, 4, 2, T_SLIME, C_DKGREEN, C_DKGREEN),
            A(24, 25, 3, 2, T_METAL, C_DKGRAY, C_NAVY)
        ],
        doors: [
            [3, 10, DOOR_NORMAL],
            [19, 10, DOOR_BLUE],
            [32, 10, DOOR_NORMAL],
            [5, 19, DOOR_NORMAL],
            [18, 19, DOOR_RED],
            [31, 18, DOOR_YELLOW]
        ],
        monsters: [
            [5.5, 4.5, MON_IMP], [9.5, 3.5, MON_IMP],
            [4.5, 8.5, MON_SHOTGUN], [10.5, 7.5, MON_ZOMBIE],
            [17.5, 3.5, MON_SHOTGUN], [21.5, 5.5, MON_IMP],
            [19.5, 7.5, MON_DEMON],
            [29.5, 3.5, MON_ZOMBIE], [34.5, 4.5, MON_IMP],
            [36.5, 7.5, MON_DEMON], [30.5, 7.5, MON_SHOTGUN],
            [8.5, 13.5, MON_IMP], [16.5, 16.5, MON_IMP],
            [25.5, 13.5, MON_CACO], [34.5, 16.5, MON_IMP],
            [29.5, 14.5, MON_ZOMBIE],
            [4.5, 24.5, MON_ZOMBIE], [8.5, 28.5, MON_SHOTGUN],
            [16.5, 23.5, MON_DEMON], [21.5, 27.5, MON_DEMON],
            [19.5, 24.5, MON_CACO], [15.5, 28.5, MON_IMP],
            [28.5, 22.5, MON_BARON], [35.5, 27.5, MON_IMP],
            [33.5, 22.5, MON_CACO], [37.5, 24.5, MON_SHOTGUN]
        ],
        items: [
            [3.5, 3.5, IT_HEALTH_SMALL], [7.5, 7.5, IT_CLIP],
            [2.5, 8.5, IT_KEY_BLUE], [10.5, 2.5, IT_SHELLS],
            [16.5, 7.5, IT_HEALTH_MED], [22.5, 3.5, IT_SHELLS],
            [20.5, 2.5, IT_KEY_RED], [23.5, 7.5, IT_AMMOBOX],
            [28.5, 7.5, IT_ARMOR], [36.5, 2.5, IT_W_CHAINGUN],
            [33.5, 7.5, IT_BELT], [27.5, 2.5, IT_HEALTH_MED],
            [4.5, 15.5, IT_HEALTH_SMALL], [22.5, 12.5, IT_ARMOR_BONUS],
            [36.5, 17.5, IT_SHELLS], [12.5, 17.5, IT_AMMOBOX],
            [3.5, 22.5, IT_HEALTH_SMALL], [10.5, 29.5, IT_ARMOR],
            [17.5, 22.5, IT_KEY_YELLOW], [21.5, 22.5, IT_BERSERK],
            [15.5, 22.5, IT_W_ROCKET], [22.5, 28.5, IT_ROCKET_AMMO],
            [18.5, 28.5, IT_SOULSPHERE],
            [27.5, 21.5, IT_CELL], [36.5, 20.5, IT_W_PLASMA],
            [37.5, 29.5, IT_CELL], [34.5, 29.5, IT_HEALTH_MED],
            [31.5, 24.5, IT_EXIT]
        ]
    };
