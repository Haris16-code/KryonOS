
    // =========================================================================
    // 42. AUTOMAP
    // =========================================================================
    var MAP_CELL_PX = 4;
    var mapMarkTick = 0;

    function Automap_init() {
        World.seen = new Uint8Array(MAP_CELLS);
    }

    // Cheap visibility marking - 24 rays swept from the marine.
    function Automap_markSeen() {
        var a, s, ax, ay, cx, cy, i;
        var seen = World.seen;
        var ox = Player.x, oy = Player.y;
        seen[(oy | 0) * MAP_W + (ox | 0)] = 1;
        for (a = 0; a < 24; a++) {
            var ang = (a / 24) * TWO_PI;
            ax = FM.cos(ang); ay = FM.sin(ang);
            for (s = 0.4; s < 14; s += 0.4) {
                cx = (ox + ax * s) | 0;
                cy = (oy + ay * s) | 0;
                if (cx < 0 || cy < 0 || cx >= MAP_W || cy >= MAP_H) break;
                i = cy * MAP_W + cx;
                seen[i] = 1;
                if (solidAt(cx, cy)) break;
            }
        }
    }

    function Automap_draw() {
        var mw = MAP_W * MAP_CELL_PX, mh = MAP_H * MAP_CELL_PX;
        var ox = (SCREEN_W - mw) >> 1, oy = (SCREEN_H - mh) >> 1;
        if (ox < 0) ox = 0;
        if (oy < 0) oy = 0;

        System.fillRect(0, 0, SCREEN_W, SCREEN_H, PAL[C_BLACK]);
        System.fillRect(ox - 2, oy - 2, mw + 4, mh + 4, PAL[C_INK]);
        System.drawRect(ox - 2, oy - 2, mw + 4, mh + 4, PAL[C_GRAY]);

        var x, y, i, c, col;
        for (y = 0; y < MAP_H; y++) {
            for (x = 0; x < MAP_W; x++) {
                i = y * MAP_W + x;
                if (!World.seen[i]) continue;
                c = World.map[i];
                if (c === CELL_SOLID) col = PAL[C_DKGRAY];
                else if (c === CELL_DOOR) {
                    var d = World.doors[World.doorAt[i]];
                    if (d.kind === DOOR_BLUE) col = PAL[C_BLUE];
                    else if (d.kind === DOOR_RED) col = PAL[C_RED];
                    else if (d.kind === DOOR_YELLOW) col = PAL[C_LTGOLD];
                    else if (d.kind === DOOR_SECRET) col = PAL[C_PURPLE];
                    else col = PAL[C_BROWN];
                } else col = PAL[C_DKGREEN];
                System.fillRect(ox + x * MAP_CELL_PX, oy + y * MAP_CELL_PX,
                    MAP_CELL_PX - 1, MAP_CELL_PX - 1, col);
            }
        }

        // items and monsters still alive
        var k;
        for (k = 0; k < MAX_ENT; k++) {
            if (E_TY[k] === ET_NONE) continue;
            x = (E_X[k] | 0); y = (E_Y[k] | 0);
            if (x < 0 || y < 0 || x >= MAP_W || y >= MAP_H) continue;
            if (!World.seen[y * MAP_W + x]) continue;
            c = E_TY[k];
            if (c === ET_MONSTER) {
                if (E_ST[k] === MS_DEAD || E_ST[k] === MS_DYING) continue;
                col = PAL[C_BRIGHTRED];
            } else if (c === ET_ITEM) {
                col = (E_MON[k] === IT_EXIT) ? PAL[C_LTGREEN] : PAL[C_LTGOLD];
            } else continue;
            System.fillRect(ox + x * MAP_CELL_PX, oy + y * MAP_CELL_PX,
                MAP_CELL_PX - 1, MAP_CELL_PX - 1, col);
        }

        // the marine
        var px = ox + Player.x * MAP_CELL_PX;
        var py = oy + Player.y * MAP_CELL_PX;
        System.fillCircle(px, py, 3, PAL[C_WHITE]);
        System.drawLine(px, py,
            px + FM.cos(Player.angle) * 9, py + FM.sin(Player.angle) * 9, PAL[C_LTGREEN]);

        // header + footer
        System.fillRect(0, 0, SCREEN_W, 15, PAL[C_BLACK]);
        drawTextC("AUTOMAP - " + World.name, SCREEN_W >> 1, 3, PAL[C_LTGOLD], 1);
        System.fillRect(0, SCREEN_H - 15, SCREEN_W, 15, PAL[C_BLACK]);
        drawTextC("KILLS " + Player.kills + "/" + World.totalMonsters +
            "  ITEMS " + Player.items + "/" + World.totalItems +
            "  SECRETS " + Player.secrets + "/" + World.totalSecrets,
            SCREEN_W >> 1, SCREEN_H - 12, PAL[C_LTGRAY], 1);
        drawTextC("TAP TO RESUME", SCREEN_W >> 1, 18, PAL[C_GRAY], 1);
    }
