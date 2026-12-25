
    // =========================================================================
    //  8. PROCEDURAL WALL TEXTURES  (32x32, one palette byte per texel)
    // -------------------------------------------------------------------------
    //  Textures are generated from deterministic noise so nothing has to be
    //  stored on disk. Each texture is a separate small allocation (1 KB) and
    //  only the textures a level actually uses stay resident, which keeps the
    //  ESP32 heap happy.
    // =========================================================================
    var TEX_W = 32;
    var TEX_H = 32;
    var TEX_BYTES = TEX_W * TEX_H;

    var T_STONE   = 1,  T_STONE_D = 2,  T_MARBLE  = 3,  T_METAL   = 4;
    var T_TECH    = 5,  T_RUST    = 6,  T_WOOD    = 7,  T_SUPPORT = 8;
    var T_COMP    = 9,  T_LAMP    = 10, T_BLOOD   = 11, T_SKULL   = 12;
    var T_HAZARD  = 13, T_GRATE   = 14, T_BRICK   = 15, T_MOSS    = 16;
    var T_SLIME   = 17, T_GORE    = 18, T_EXIT    = 19, T_SECRET  = 20;
    var T_BONE    = 21, T_FLESH   = 22;
    var T_DOOR    = 23, T_DOOR_B  = 24, T_DOOR_R  = 25, T_DOOR_Y  = 26;

    var NUM_TEXTURES = 27;
    var TEX = new Array(NUM_TEXTURES);           // TEX[id] = Uint8Array(1024)
    var TEX_GLOW = new Uint8Array(NUM_TEXTURES); // 1 = light emitting surface

    function texNew() { return new Uint8Array(TEX_BYTES); }

    function tSet(t, x, y, c) { t[((y & 31) << 5) + (x & 31)] = c; }
    function tGet(t, x, y) { return t[((y & 31) << 5) + (x & 31)]; }

    function tFill(t, c) { for (var i = 0; i < TEX_BYTES; i++) t[i] = c; }

    function tRect(t, x0, y0, x1, y1, c) {
        var x, y;
        for (y = y0; y <= y1; y++) for (x = x0; x <= x1; x++) tSet(t, x, y, c);
    }
    function tHL(t, x0, x1, y, c) { var x; for (x = x0; x <= x1; x++) tSet(t, x, y, c); }
    function tVL(t, x, y0, y1, c) { var y; for (y = y0; y <= y1; y++) tSet(t, x, y, c); }

    function tSpeckle(t, c, n) {
        for (var i = 0; i < n; i++) tSet(t, FM.noise(TEX_W), FM.noise(TEX_H), c);
    }

    // Light top/left plus dark bottom/right bevel - the classic Doom look.
    function tBevel(t, x0, y0, x1, y1, body, hi, lo) {
        tRect(t, x0, y0, x1, y1, body);
        tHL(t, x0, x1, y0, hi);
        tVL(t, x0, y0, y1, hi);
        tHL(t, x0, x1, y1, lo);
        tVL(t, x1, y0, y1, lo);
    }

    // Masonry blocks with mortar lines and per brick shading.
    function tBrick(t, base, hi, lo, mortar, bw, bh) {
        var x, y, row, lx, ly, off, c, n;
        for (y = 0; y < TEX_H; y++) {
            row = (y / bh) | 0;
            off = (row & 1) ? (bw >> 1) : 0;
            for (x = 0; x < TEX_W; x++) {
                lx = (x + off) % bw;
                ly = y % bh;
                if (ly === 0 || lx === 0) c = mortar;
                else {
                    n = FM.noise(6);
                    if (n === 0) c = hi;
                    else if (n === 1) c = lo;
                    else if (n === 2 && ly > bh - 3) c = lo;
                    else c = base;
                }
                tSet(t, x, y, c);
            }
        }
    }

    // Industrial metal panel with rivets.
    function tMetalPanel(t, base, hi, lo, rivet, dark) {
        tFill(t, base);
        tSpeckle(t, lo, 90);
        tSpeckle(t, hi, 40);
        var x, y;
        for (y = 0; y < TEX_H; y += 8) {
            tHL(t, 0, 31, y, dark);
            tHL(t, 0, 31, y + 1, hi);
        }
        for (x = 0; x < TEX_W; x += 16) {
            tVL(t, x, 0, 31, lo);
            tVL(t, x + 1, 0, 31, hi);
            for (y = 4; y < TEX_H; y += 8) {
                tSet(t, x + 4, y, rivet);
                tSet(t, x + 5, y, lo);
            }
        }
    }

    function tPlanks(t, base, hi, lo, gap, vertical) {
        var x, y, n;
        tFill(t, base);
        for (y = 0; y < TEX_H; y++) {
            for (x = 0; x < TEX_W; x++) {
                n = FM.noise(9);
                if (n === 0) tSet(t, x, y, hi);
                else if (n === 1) tSet(t, x, y, lo);
            }
        }
        for (x = 0; x < 32; x += gap) {
            if (vertical) { tVL(t, x, 0, 31, lo); tVL(t, x + 1, 0, 31, hi); }
            else { tHL(t, 0, 31, x, lo); tHL(t, 0, 31, x + 1, hi); }
        }
    }

    function tMarbleVeins(t, base, veinA, veinB) {
        var x, y, v, i, px;
        tFill(t, base);
        for (y = 0; y < TEX_H; y++) {
            for (x = 0; x < TEX_W; x++) {
                v = FM.noise(100);
                if (v < 14) tSet(t, x, y, veinA);
                else if (v < 22) tSet(t, x, y, veinB);
            }
        }
        for (i = 0; i < 2; i++) {
            for (y = 0; y < TEX_H; y++) {
                px = (16 + Math.round(11 * Math.sin(y * 0.28 + i * 2.1)) + i * 7) | 0;
                tSet(t, px, y, veinB);
                tSet(t, px + 1, y, veinA);
            }
        }
    }
