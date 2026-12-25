
    // =========================================================================
    // 27. HARDWARE LEVEL 3D GEOMETRY PIPELINE  (Kryon3D Native C++ Engine)
    // -------------------------------------------------------------------------
    //  Pre-computes exposed 3D wall cubes and exposed face bitmasks during
    //  level load. Submits the entire scene (walls, doors, billboards) in a
    //  single Kryon3D.drawScene() C++ call per frame for 60+ FPS performance.
    // =========================================================================

    var TEX_PRIMARY_COL = [
        C_GRAY,      // 0: unused
        C_GRAY,      // 1: T_STONE
        C_DKGRAY,    // 2: T_STONE_D
        C_OFFWH,     // 3: T_MARBLE
        C_SILVER,    // 4: T_METAL
        C_NAVY,      // 5: T_TECH
        C_LEATHER,   // 6: T_RUST
        C_BROWN,     // 7: T_WOOD
        C_DKGRAY,    // 8: T_SUPPORT
        C_BLUE,      // 9: T_COMP
        C_GOLD,      // 10: T_LAMP
        C_MAROON,    // 11: T_BLOOD
        C_TAN,       // 12: T_SKULL
        C_ORANGE,    // 13: T_HAZARD
        C_DKGRAY,    // 14: T_GRATE
        C_RED,       // 15: T_BRICK
        C_DKGREEN,   // 16: T_MOSS
        C_GREEN,     // 17: T_SLIME
        C_MAROON,    // 18: T_GORE
        C_BRIGHTRED, // 19: T_EXIT
        C_DKGRAY,    // 20: T_SECRET
        C_CREAM,     // 21: T_BONE
        C_PINK,      // 22: T_FLESH
        C_SILVER,    // 23: T_DOOR
        C_BLUE,      // 24: T_DOOR_B
        C_RED,       // 25: T_DOOR_R
        C_GOLD       // 26: T_DOOR_Y
    ];

    // Bitmask of exposed cube faces in Kryon3D world space (wz = -(my + 0.5)):
    // 0x01 = Front (-Z, South my+1)
    // 0x02 = Back  (+Z, North my-1)
    // 0x04 = Left  (-X, West  mx-1)
    // 0x08 = Right (+X, East  mx+1)
    function wallFaceMask(mx, my) {
        var m = World.map;
        var mask = 0;
        if (my < MAP_H - 1 && m[(my + 1) * MAP_W + mx] !== CELL_SOLID) mask |= 0x01;
        if (my > 0         && m[(my - 1) * MAP_W + mx] !== CELL_SOLID) mask |= 0x02;
        if (mx > 0         && m[my * MAP_W + (mx - 1)] !== CELL_SOLID) mask |= 0x04;
        if (mx < MAP_W - 1 && m[my * MAP_W + (mx + 1)] !== CELL_SOLID) mask |= 0x08;
        return mask;
    }

    var STATIC_DOORS_RAW = new Float32Array(32 * 4); // Max 32 doors * 4 floats

    var LevelMesh = {
        cubes: [],          // array of [x, y, z, color, faceMask] for static walls
        flatWalls: null,    // Float32Array stride-5 [x, y, z, color, faceMask, ...] for G3D.drawScene
        count: 0,
        doors: [],          // array of [mapIdx, mx, my, doorIdx]
        doorCount: 0,

        build: function () {
            this.cubes = [];
            this.doors = [];
            if (!World.map) return;

            var mx, my, idx, cell, tex, cCol, mask, wx, wz;
            var tempWalls = [];
            for (my = 0; my < MAP_H; my++) {
                for (mx = 0; mx < MAP_W; mx++) {
                    idx = my * MAP_W + mx;
                    cell = World.map[idx];
                    if (cell === CELL_SOLID) {
                        mask = wallFaceMask(mx, my);
                        if (mask !== 0) {
                            tex = World.wallTex[idx];
                            cCol = PAL[TEX_PRIMARY_COL[tex] || C_GRAY];
                            wx = mx + 0.5;
                            wz = -(my + 0.5);
                            this.cubes.push([wx, 0.5, wz, cCol, mask]);
                            tempWalls.push(wx, 0.5, wz, cCol, mask);
                        }
                    } else if (cell === CELL_DOOR) {
                        this.doors.push([idx, mx, my, World.doorAt[idx]]);
                    }
                }
            }
            this.count = this.cubes.length;
            this.doorCount = this.doors.length;
            this.flatWalls = new Float32Array(tempWalls);
        },

        render: function (cx, cz) {
            if (!G3D) return;

            var i, dr, d, doorY, dKind, dCol;
            var maxDistSq = 144; // 12 tiles visibility radius

            // Fast native batch path: submit all walls, active doors, and billboards in 1 C++ call
            if (G3D.drawScene) {
                var dCount = 0;
                for (i = 0; i < this.doorCount; i++) {
                    dr = this.doors[i];
                    d = World.doors[dr[3]];
                    if (d && d.openness < 0.98) {
                        var ddx = dr[1] + 0.5 - cx;
                        var ddz = -(dr[2] + 0.5) - cz;
                        if (ddx * ddx + ddz * ddz > maxDistSq) continue;
                        doorY = 0.5 + d.openness * 1.0;
                        dKind = (d.kind !== undefined) ? d.kind : d.type;
                        dCol = (dKind === DOOR_BLUE) ? PAL[C_BLUE] :
                               (dKind === DOOR_RED) ? PAL[C_RED] :
                               (dKind === DOOR_YELLOW) ? PAL[C_GOLD] : PAL[C_SILVER];
                        var dBase = dCount * 4;
                        STATIC_DOORS_RAW[dBase]     = dr[1] + 0.5;
                        STATIC_DOORS_RAW[dBase + 1] = doorY;
                        STATIC_DOORS_RAW[dBase + 2] = -(dr[2] + 0.5);
                        STATIC_DOORS_RAW[dBase + 3] = dCol;
                        dCount++;
                    }
                }

                var activeDoors = STATIC_DOORS_RAW.subarray(0, dCount * 4);
                var activeBillboards = Renderer_collectBillboards(cx, cz, maxDistSq);
                G3D.drawScene(this.flatWalls, activeDoors, activeBillboards, maxDistSq);
                return;
            }

            if (!G3D.drawCube) return;

            // Fallback per-cube path for environments without G3D.drawScene
            var c, dx, dz;
            var cdx = camDirX, cdz = camDirZ;

            for (i = 0; i < this.count; i++) {
                c = this.cubes[i];
                dx = c[0] - cx;
                dz = c[2] - cz;
                if (dx * dx + dz * dz > maxDistSq) continue;
                if ((dx * cdx + dz * cdz) < -0.8) continue;

                G3D.drawCube(c[0], c[1], c[2], 1.0, 1.0, 1.0, 0, 0, 0, c[3], true, c[4]);
            }

            for (i = 0; i < this.doorCount; i++) {
                dr = this.doors[i];
                d = World.doors[dr[3]];
                if (d && d.openness < 0.98) {
                    dx = dr[1] + 0.5 - cx;
                    dz = -(dr[2] + 0.5) - cz;
                    if (dx * dx + dz * dz > maxDistSq) continue;
                    if ((dx * cdx + dz * cdz) < -0.8) continue;

                    doorY = 0.5 + d.openness * 1.0;
                    dKind = (d.kind !== undefined) ? d.kind : d.type;
                    dCol = (dKind === DOOR_BLUE) ? PAL[C_BLUE] :
                           (dKind === DOOR_RED) ? PAL[C_RED] :
                           (dKind === DOOR_YELLOW) ? PAL[C_GOLD] : PAL[C_SILVER];
                    G3D.drawCube(dr[1] + 0.5, doorY, -(dr[2] + 0.5), 1.0, 1.0, 1.0, 0, 0, 0, dCol, true, 0x2F);
                }
            }
        }
    };
