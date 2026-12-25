
    // -------------------------------------------------------------------------
    //  Build the grids for a level. Called once per level start.
    // -------------------------------------------------------------------------
    function World_init(levelIndex, skill) {
        var def = LEVELS[levelIndex];
        World.def = def;
        World.levelIndex = levelIndex;
        World.skill = skill;
        World.name = def.name;
        World.par = def.par;

        var i, x, y, a, ar;
        World.map = new Uint8Array(MAP_CELLS);
        World.wallTex = new Uint8Array(MAP_CELLS);
        World.floorPal = new Uint8Array(MAP_CELLS);
        World.ceilPal = new Uint8Array(MAP_CELLS);
        World.secretId = new Uint8Array(MAP_CELLS);
        World.doorAt = new Int16Array(MAP_CELLS);
        var regionTex = new Uint8Array(MAP_CELLS);

        for (i = 0; i < MAP_CELLS; i++) {
            World.map[i] = CELL_SOLID;
            World.wallTex[i] = T_STONE_D;
            World.floorPal[i] = C_DKGRAY;
            World.ceilPal[i] = C_INK;
            World.doorAt[i] = -1;
            regionTex[i] = T_STONE_D;
        }

        // ---- carve every room and corridor out of the solid rock -----------
        var secretAreas = 0;
        for (a = 0; a < def.areas.length; a++) {
            ar = def.areas[a];
            var isSecret = (ar[4] === T_SECRET);
            if (isSecret) secretAreas++;
            var secretTag = isSecret ? secretAreas : 0;
            for (y = ar[1]; y < ar[1] + ar[3]; y++) {
                if (y < 0 || y >= MAP_H) continue;
                for (x = ar[0]; x < ar[0] + ar[2]; x++) {
                    if (x < 0 || x >= MAP_W) continue;
                    i = y * MAP_W + x;
                    World.map[i] = CELL_FLOOR;
                    World.floorPal[i] = ar[5];
                    World.ceilPal[i] = ar[6];
                    regionTex[i] = ar[4];
                    World.secretId[i] = secretTag;
                }
            }
        }
        World.totalSecrets = secretAreas;
        World.secretFound = new Uint8Array(secretAreas > 0 ? secretAreas : 1);

        // ---- give every solid cell the texture of the area it borders ------
        for (i = 0; i < MAP_CELLS; i++) {
            if (World.map[i] !== CELL_SOLID) continue;
            x = i % MAP_W;
            y = (i / MAP_W) | 0;
            var tex = -1;
            for (var k = 0; k < 8 && tex < 0; k++) {
                var nx = x + DIR8X[k], ny = y + DIR8Y[k];
                if (nx < 0 || ny < 0 || nx >= MAP_W || ny >= MAP_H) continue;
                var ni = ny * MAP_W + nx;
                if (World.map[ni] === CELL_FLOOR) tex = regionTex[ni];
            }
            if (tex > 0) World.wallTex[i] = tex;
        }

        // ---- doors -----------------------------------------------------------
        World.doors = [];
        for (a = 0; a < def.doors.length; a++) {
            var dd = def.doors[a];
            x = dd[0]; y = dd[1];
            i = y * MAP_W + x;
            World.map[i] = CELL_DOOR;
            World.wallTex[i] = doorTexture(dd[2]);
            World.doorAt[i] = World.doors.length;
            World.doors.push({
                x: x, y: y,
                cx: x + 0.5, cy: y + 0.5,
                kind: dd[2],
                state: 0,           // 0 closed, 1 opening, 2 open, 3 closing
                openness: 0,
                timer: 0,
                locked: doorNeedsKey(dd[2]),
                tried: 0
            });
        }

        // ---- entity spawn tables --------------------------------------------
        var skip = SKILL_MONSTER_SKIP[skill];
        World.monsterSpawns = [];
        for (a = 0; a < def.monsters.length; a++) {
            if (skip > 1 && (a % skip) === (skip - 1)) continue;
            World.monsterSpawns.push(def.monsters[a]);
        }
        World.itemSpawns = [];
        for (a = 0; a < def.items.length; a++) World.itemSpawns.push(def.items[a]);

        World.totalMonsters = World.monsterSpawns.length;
        World.totalItems = World.itemSpawns.length;

        World.startX = def.start.x;
        World.startY = def.start.y;
        World.startAngle = def.start.a;
        World.loaded = true;
    }

    // Frees the grids so the next level starts from a clean heap.
    function World_free() {
        World.map = null;
        World.wallTex = null;
        World.floorPal = null;
        World.ceilPal = null;
        World.doorAt = null;
        World.secretId = null;
        World.secretFound = null;
        World.doors = [];
        World.monsterSpawns = [];
        World.itemSpawns = [];
        World.loaded = false;
        try { if (typeof System !== "undefined" && System.collectGarbage) System.collectGarbage(); } catch (e) { }
    }
