
    // =========================================================================
    // 22. SPAWNERS
    // =========================================================================
    function spawnMonster(type, x, y, skill) {
        var i = entAlloc();
        if (i < 0) return -1;
        E_TY[i] = ET_MONSTER;
        E_MON[i] = type;
        E_X[i] = x; E_Y[i] = y; E_Z[i] = MON_FLOATZ[type];
        E_W[i] = MON_WIDTH[type];
        E_H[i] = MON_HEIGHT[type];
        E_RAD[i] = MON_RADIUS[type];
        E_HP[i] = Math.round(MON_HP[type] * SKILL_MONSTER_HP[skill]);
        E_BLOOD[i] = MON_BLOOD[type];
        E_SPR[i] = MON_SPR[type][0];
        E_ST[i] = MS_IDLE;
        E_CD[i] = 300 + FM.randInt(0, 700);
        return i;
    }

    function spawnItem(kind, x, y) {
        var i = entAlloc();
        if (i < 0) return -1;
        E_TY[i] = ET_ITEM;
        E_MON[i] = kind;
        E_X[i] = x; E_Y[i] = y; E_Z[i] = 0;
        E_W[i] = 0.46; E_H[i] = 0.46;
        E_RAD[i] = ITEM_RADIUS[kind];
        E_SPR[i] = ITEM_SPR[kind];
        E_GLOW[i] = (kind === IT_SOULSPHERE || kind === IT_EXIT ||
            kind === IT_KEY_BLUE || kind === IT_KEY_RED || kind === IT_KEY_YELLOW) ? 1 : 0;
        return i;
    }

    var PROJ_FIREBALL = 0, PROJ_PLASMA = 1, PROJ_ROCKET = 2;

    function spawnProjectile(x, y, z, vx, vy, dmg, kind, fromPlayer, ownerIdx) {
        var i = entAlloc();
        if (i < 0) return -1;
        E_TY[i] = ET_PROJECTILE;
        E_X[i] = x; E_Y[i] = y; E_Z[i] = z;
        E_VX[i] = vx; E_VY[i] = vy;
        E_DMG[i] = dmg;
        E_MON[i] = kind;
        E_FP[i] = fromPlayer ? 1 : 0;
        E_OWN[i] = (ownerIdx === undefined) ? -1 : ownerIdx;
        E_LIFE[i] = 6.0;
        if (kind === PROJ_FIREBALL) { E_SPR[i] = SPR_FIREBALL; E_W[i] = 0.34; E_H[i] = 0.34; E_RAD[i] = 0.12; }
        else if (kind === PROJ_PLASMA) { E_SPR[i] = SPR_PLASMA; E_W[i] = 0.32; E_H[i] = 0.32; E_RAD[i] = 0.12; }
        else { E_SPR[i] = SPR_ROCKET; E_W[i] = 0.30; E_H[i] = 0.44; E_RAD[i] = 0.16; }
        return i;
    }

    // Count live particles, optionally only those shorter than maxLife.
    function countPuffs(shortOnes) {
        var n = 0, i;
        for (i = 0; i < MAX_ENT; i++) {
            if (E_TY[i] !== ET_PUFF) continue;
            if (shortOnes && E_MLIFE[i] >= 0.4) continue;
            n++;
        }
        return n;
    }

    function spawnPuff(x, y, z) {
        if (countPuffs(true) > MAX_PUFF) return -1;
        var i = entAlloc();
        if (i < 0) return -1;
        E_TY[i] = ET_PUFF;
        E_X[i] = x; E_Y[i] = y; E_Z[i] = z;
        E_W[i] = 0.26; E_H[i] = 0.26;
        E_SPR[i] = SPR_PUFF;
        E_LIFE[i] = 0.22; E_MLIFE[i] = 0.22;
        return i;
    }

    function spawnBlood(x, y, z, col) {
        if (countPuffs(true) > MAX_BLOOD) return -1;
        var i = entAlloc();
        if (i < 0) return -1;
        E_TY[i] = ET_PUFF;
        E_X[i] = x; E_Y[i] = y; E_Z[i] = z;
        E_W[i] = 0.22; E_H[i] = 0.22;
        E_SPR[i] = SPR_BLOOD;
        E_BLOOD[i] = col;
        E_LIFE[i] = 0.30; E_MLIFE[i] = 0.30;
        return i;
    }

    // Sprite set lookup: index = view * 3 + frame
    function monSprite(type, view, frame) {
        if (view < 0) view = 0; else if (view > 2) view = 2;
        if (frame < 0) frame = 0; else if (frame > 2) frame = 2;
        return MON_SPR[type][view * 3 + frame];
    }
