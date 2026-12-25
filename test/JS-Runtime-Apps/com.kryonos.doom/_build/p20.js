
    // =========================================================================
    // 19. WORLD STATE / LEVEL LOADER
    // =========================================================================
    var World = {
        loaded: false,
        def: null,
        levelIndex: 0,
        skill: 2,

        map: null,          // CELL_SOLID / CELL_FLOOR / CELL_DOOR per cell
        wallTex: null,      // texture id used when this cell is solid
        floorPal: null,     // palette index of the floor of this cell
        ceilPal: null,      // palette index of the ceiling of this cell
        doorAt: null,       // Int16Array : cell -> door index (-1 when none)
        secretId: null,     // Uint8Array : cell -> secret area id + 1 (0 = none)

        doors: [],
        monsterSpawns: [],
        itemSpawns: [],
        secretFound: null,  // one flag per secret area

        startX: 0, startY: 0, startAngle: 0,
        name: "",
        par: 0,
        totalMonsters: 0, totalItems: 0, totalSecrets: 0
    };

    var DIR8X = [0, 0, -1, 1, -1, 1, -1, 1];
    var DIR8Y = [-1, 1, 0, 0, -1, -1, 1, 1];

    function cellAt(cx, cy) {
        if (cx < 0 || cy < 0 || cx >= MAP_W || cy >= MAP_H) return CELL_SOLID;
        return World.map[cy * MAP_W + cx];
    }

    // Solid test used by collision, raycasting and monster pathing.
    function solidAt(cx, cy) {
        if (cx < 0 || cy < 0 || cx >= MAP_W || cy >= MAP_H) return true;
        var i = cy * MAP_W + cx;
        var c = World.map[i];
        if (c === CELL_SOLID) return true;
        if (c === CELL_DOOR) {
            var d = World.doors[World.doorAt[i]];
            return d.openness < 0.72;
        }
        return false;
    }

    // Solid test that ignores doors (used for line of sight checks).
    function blocksSight(cx, cy) {
        if (cx < 0 || cy < 0 || cx >= MAP_W || cy >= MAP_H) return true;
        var c = World.map[cy * MAP_W + cx];
        if (c === CELL_SOLID) return true;
        if (c === CELL_DOOR) return World.doors[World.doorAt[cy * MAP_W + cx]].openness < 0.6;
        return false;
    }

    function doorTexture(kind) {
        if (kind === DOOR_BLUE) return T_DOOR_B;
        if (kind === DOOR_RED) return T_DOOR_R;
        if (kind === DOOR_YELLOW) return T_DOOR_Y;
        if (kind === DOOR_SECRET) return T_SECRET;
        return T_DOOR;
    }

    function doorNeedsKey(kind) {
        return (kind === DOOR_BLUE || kind === DOOR_RED || kind === DOOR_YELLOW);
    }
