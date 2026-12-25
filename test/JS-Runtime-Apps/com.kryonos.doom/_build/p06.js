
    // =========================================================================
    //  8. PROCEDURAL WALL TEXTURES  (32x32, one palette byte per texel)
    // -------------------------------------------------------------------------
    //  Textures are generated once at boot from deterministic noise, so the
    //  JS heap only has to hold 1 KB per texture and no image files are needed.
    // =========================================================================
    var TEX_BYTES = TEX_W * TEX_H;

    function texNew() { return new Uint8Array(TEX_BYTES); }

    function tSet(t, x, y, c) { t[((y & TEX_MASK_Y) << 5) + (x & TEX_MASK_X)] = c; }
    function tGet(t, x, y) { return t[((y & TEX_MASK_Y) << 5) + (x & TEX_MASK_X)]; }

    function tFill(t, c) {
        for (var i = 0; i < TEX_BYTES; i++) t[i] = c;
    }
    function tRect(t, x0, y0, x1, y1, c) {
        var x, y;
        for (y = y0; y <= y1; y++) for (x = x0; x <= x1; x++) tSet(t, x, y, c);
    }
    function tHL(t, x0, x1, y, c) { var x; for (x = x0; x <= x1; x++) tSet(t, x, y, c); }
    function tVL(t, x, y0, y1, c) { var y; for (y = y0; y <= y1; y++) tSet(t, x, y, c); }

    function tSpeckle(t, c, n) {
        for (var i = 0; i < n; i++) tSet(t, FM.noise(TEX_W), FM.noise(TEX_H), c);
    }

    // Light top/left + dark bottom/right bevel, the classic Doom look.
    function tBevel(t, x0, y0, x1, y1, body, hi, lo) {
        tRect(t, x0, y0, x1, y1, body);
        tHL(t, x0, x1, y0, hi);
        tVL(t, x0, y0, y1, hi);
        tHL(t, x0, x1, y1, lo);
        tVL(t, x1, y0, y1, lo);
    }

    // 16 x 16 or 8 x 8 masonry blocks with mortar lines and per-brick shading.
    function tBrick(t, base, hi, lo, mortar, bw, bh) {
        var x, y, row, lx, ly, off, c, n;
        for (y = 0; y < TEX_H; y++) {
            row = (y / bh) | 0;
            off = (row & 1) ? (bw >> 1) : 0;
            for (x = 0; x < TEX_W; x++) {
                lx = (x + off) % bw;
                ly = y % bh;
                if (ly === 0 || lx === 0) {
                    c = mortar;
                } else {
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

    // Industrial metal panel with a rivet every 8 texels.
    function tMetalPanel(t, base, hi, lo, rivet, dark) {
        tFill(t, base);
        tSpeckle(t, lo, 90);
        tSpeckle(t, hi, 40);
        var x, y;
        for (y = 0; y < TEX_H; y += 8) {
            tHL(t, 0, TEX_W - 1, y, dark);
            tHL(t, 0, TEX_W - 1, y + 1, hi);
        }
        for (x = 0; x < TEX_W; x += 16) {
            tVL(t, x, 0, TEX_H - 1, lo);
            tVL(t, x + 1, 0, TEX_H - 1, hi);
            for (y = 4; y < TEX_H; y += 8) {
                tSet(t, x + 4, y, rivet);
                tSet(t, x + 5, y, lo);
            }
        }
    }

    function tVertPlanks(t, base, hi, lo, gap) {
        var x, y;
        tFill(t, base);
        for (y = 0; y < TEX_H; y++) {
            for (x = 0; x < TEX_W; x++) {
                var n = FM.noise(9);
                if (n === 0) tSet(t, x, y, hi);
                else if (n === 1) tSet(t, x, y, lo);
            }
        }
        for (x = 0; x < TEX_W; x += gap) {
            tVL(t, x, 0, TEX_H - 1, lo);
            tVL(t, x + 1, 0, TEX_H - 1, hi);
        }
    }

    function tHorizPlanks(t, base, hi, lo, gap) {
        var x, y;
        tFill(t, base);
        for (y = 0; y < TEX_H; y++) {
            for (x = 0; x < TEX_W; x++) {
                var n = FM.noise(9);
                if (n === 0) tSet(t, x, y, hi);
                else if (n === 1) tSet(t, x, y, lo);
            }
        }
        for (y = 0; y < TEX_H; y += gap) {
            tHL(t, 0, TEX_W - 1, y, lo);
            tHL(t, 0, TEX_W - 1, y + 1, hi);
        }
    }

    // Simple, deterministic noise field used for marble / organic walls.
    function tMarbleVeins(t, base, veinA, veinB) {
        var x, y, v;
        tFill(t, base);
        for (y = 0; y < TEX_H; y++) {
            for (x = 0; x < TEX_W; x++) {
                v = FM.noise(100);
                if (v < 14) tSet(t, x, y, veinA);
                else if (v < 22) tSet(t, x, y, veinB);
            }
        }
        // Flow two sinusoidal veins across the tile for a marble feel
        var i, px;
        for (i = 0; i < 2; i++) {
            for (y = 0; y < TEX_H; y++) {
                px = ((TEX_W >> 1) + Math.round(11 * Math.sin(y * 0.28 + i * 2.1)) + i * 7) | 0;
                tSet(t, px, y, veinB);
                tSet(t, px + 1, y, veinA);
            }
        }
    }
