
    // =========================================================================
    // 28. HARDWARE BILLBOARD PIPELINE  (Kryon3D Native C++ Billboard Engine)
    // -------------------------------------------------------------------------
    //  Monsters, pickups, projectiles, and particle puffs are collected into a
    //  flat stride-6 array for Kryon3D.drawScene() (or submitted via
    //  Kryon3D.drawBillboard() as fallback). Camera-facing rotation, depth
    //  sorting, and distance scaling are performed natively in C++.
    // =========================================================================

    // Pre-allocated static scratch typed array to eliminate garbage collection at 60 FPS
    var STATIC_BILLBOARDS_RAW = new Float32Array(MAX_ENT * 6);
    var STATIC_BILLBOARD_COUNT = 0;

    function Renderer_initSpriteList() { }
    function Renderer_buildSpriteList() { }

    function Renderer_collectBillboards(cx, cz, maxDistSq) {
        var count = 0;
        var i, ex, ez, ey, w, h, col, mType, dx, dz, dSq;
        var cdx = camDirX, cdz = camDirZ;

        for (i = 0; i < MAX_ENT; i++) {
            if (E_TY[i] === ET_NONE) continue;
            ex = E_X[i];
            ez = -E_Y[i];

            dx = ex - cx;
            dz = ez - cz;
            dSq = dx * dx + dz * dz;
            if (dSq > maxDistSq || dSq < 0.04) continue;
            if ((dx * cdx + dz * cdz) < -0.5) continue;

            ey = 0.5 + E_Z[i];
            w = E_W[i] || 0.7;
            h = E_H[i] || 0.85;

            col = PAL[C_GREEN];
            if (E_TY[i] === ET_MONSTER) {
                mType = E_MON[i];
                col = (mType === MON_CACO) ? PAL[C_RED] :
                      (mType === MON_BARON) ? PAL[C_BROWN] :
                      (mType === MON_DEMON) ? PAL[C_PINK] :
                      (mType === MON_SHOTGUN) ? PAL[C_BROWN] : PAL[C_MAROON];
            } else if (E_TY[i] === ET_ITEM) {
                col = PAL[C_LTBLUE];
            } else if (E_TY[i] === ET_PROJECTILE) {
                col = PAL[C_ORANGE];
            } else if (E_TY[i] === ET_PUFF) {
                col = PAL[C_LTGRAY];
            }

            var base = count * 6;
            STATIC_BILLBOARDS_RAW[base]     = ex;
            STATIC_BILLBOARDS_RAW[base + 1] = ey;
            STATIC_BILLBOARDS_RAW[base + 2] = ez;
            STATIC_BILLBOARDS_RAW[base + 3] = w;
            STATIC_BILLBOARDS_RAW[base + 4] = h;
            STATIC_BILLBOARDS_RAW[base + 5] = col;
            count++;
        }
        STATIC_BILLBOARD_COUNT = count;
        return STATIC_BILLBOARDS_RAW.subarray(0, count * 6);
    }

    function Renderer_drawSprites() {
        // When G3D.drawScene is available, billboards are already rendered in LevelMesh.render()
        if (!G3D || G3D.drawScene || !G3D.drawBillboard) return;

        var list = Renderer_collectBillboards(Player.x, -Player.y, 144);
        for (var i = 0; i + 5 < list.length; i += 6) {
            G3D.drawBillboard(list[i], list[i + 1], list[i + 2], list[i + 3], list[i + 4], list[i + 5]);
        }
    }
