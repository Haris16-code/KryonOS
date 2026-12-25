
    // =========================================================================
    // 20. ENTITY POOL  (struct of arrays)
    // -------------------------------------------------------------------------
    //  The ESP32 heap is tiny, so entities are NOT JavaScript objects: every
    //  attribute lives in a fixed capacity typed array and the slot index is
    //  the handle. A 64 entity pool costs about 3 KB instead of tens of KB.
    // =========================================================================
    var MAX_ENT = 64;

    var ET_NONE = 0, ET_MONSTER = 1, ET_ITEM = 2, ET_PROJECTILE = 3, ET_PUFF = 4;

    // monster AI states
    var MS_IDLE = 0, MS_CHASE = 1, MS_ATTACK = 2, MS_PAIN = 3;
    var MS_DYING = 4, MS_DEAD = 5;

    var E_TY, E_X, E_Y, E_Z, E_VX, E_VY, E_W, E_H, E_RAD;
    var E_HP, E_DMG, E_LIFE, E_MLIFE, E_BOB, E_MDIR, E_MTIME, E_CD, E_PAIN, E_TT;
    var E_ST, E_ANIM, E_MON, E_AFR, E_WAKE, E_BLOOD, E_GLOW, E_FP, E_HIT;
    var E_GRUDGE, E_OWN, E_SPR;

    var Entities = { aliveMonsters: 0, count: 0 };

    function Entities_init() {
        E_TY = new Uint8Array(MAX_ENT);
        E_X = new Float32Array(MAX_ENT);
        E_Y = new Float32Array(MAX_ENT);
        E_Z = new Float32Array(MAX_ENT);
        E_VX = new Float32Array(MAX_ENT);
        E_VY = new Float32Array(MAX_ENT);
        E_W = new Float32Array(MAX_ENT);
        E_H = new Float32Array(MAX_ENT);
        E_RAD = new Float32Array(MAX_ENT);
        E_HP = new Float32Array(MAX_ENT);
        E_DMG = new Float32Array(MAX_ENT);
        E_LIFE = new Float32Array(MAX_ENT);
        E_MLIFE = new Float32Array(MAX_ENT);
        E_BOB = new Float32Array(MAX_ENT);
        E_MDIR = new Float32Array(MAX_ENT);
        E_MTIME = new Float32Array(MAX_ENT);
        E_CD = new Float32Array(MAX_ENT);
        E_PAIN = new Float32Array(MAX_ENT);
        E_TT = new Float32Array(MAX_ENT);
        E_ST = new Uint8Array(MAX_ENT);
        E_ANIM = new Uint8Array(MAX_ENT);
        E_MON = new Uint8Array(MAX_ENT);
        E_AFR = new Uint8Array(MAX_ENT);
        E_WAKE = new Uint8Array(MAX_ENT);
        E_BLOOD = new Uint8Array(MAX_ENT);
        E_GLOW = new Uint8Array(MAX_ENT);
        E_FP = new Uint8Array(MAX_ENT);
        E_HIT = new Uint8Array(MAX_ENT);
        E_GRUDGE = new Int8Array(MAX_ENT);
        E_OWN = new Int8Array(MAX_ENT);
        E_SPR = new Array(MAX_ENT);
        Entities_clear();
    }

    function Entities_clear() {
        var i;
        for (i = 0; i < MAX_ENT; i++) {
            E_TY[i] = ET_NONE;
            E_SPR[i] = null;
        }
        Entities.aliveMonsters = 0;
        Entities.count = 0;
    }

    function entAlloc() {
        var i;
        for (i = 0; i < MAX_ENT; i++) {
            if (E_TY[i] !== ET_NONE) continue;
            E_X[i] = 0; E_Y[i] = 0; E_Z[i] = 0; E_VX[i] = 0; E_VY[i] = 0;
            E_HP[i] = 0; E_DMG[i] = 0; E_LIFE[i] = 0; E_MLIFE[i] = 0;
            E_MDIR[i] = 0; E_MTIME[i] = 0; E_CD[i] = 0; E_PAIN[i] = 0;
            E_TT[i] = 0; E_ST[i] = 0; E_ANIM[i] = 0; E_AFR[i] = 0;
            E_WAKE[i] = 0; E_GLOW[i] = 0; E_FP[i] = 0; E_HIT[i] = 0;
            E_GRUDGE[i] = -1; E_OWN[i] = -1;
            E_SPR[i] = null;
            E_BLOOD[i] = C_RED;
            E_BOB[i] = FM.random() * 6.283;
            return i;
        }
        return -1;
    }

    function entKill(i) {
        E_TY[i] = ET_NONE;
        E_SPR[i] = null;
        E_GRUDGE[i] = -1;
    }

    // =========================================================================
    // 21. MONSTER STATISTICS
    // =========================================================================
    //                     zomb  shotgun  imp   demon  caco   baron
    var MON_HP       = [20,   30,     60,   150,   400,   1000];
    var MON_SPEED    = [0.95, 0.95,   1.15, 1.65,  0.95,  1.10];
    var MON_RADIUS   = [0.30, 0.32,   0.34, 0.46,  0.48,  0.48];
    var MON_HEIGHT   = [0.74, 0.76,   0.80, 0.82,  0.86,  0.96];
    var MON_WIDTH    = [0.62, 0.64,   0.68, 0.88,  0.92,  0.94];
    var MON_FLOATZ   = [0.00, 0.00,   0.00, 0.00,  0.42,  0.00];
    var MON_COOLDOWN = [1500, 1900,   1500, 900,   1500,  1300];
    var MON_DMG_LO   = [2,    4,      3,    6,     10,    14];
    var MON_DMG_HI   = [5,    10,     9,    20,    18,    26];
    var MON_MELEE    = [0,    0,      1,    1,     0,     1];
    var MON_RANGED   = [1,    1,      1,    0,     1,     1];
    var MON_PAIN     = [0.55, 0.55,   0.45, 0.25,  0.30,  0.15];
    var MON_SIGHT    = [13,   13,     14,    12,    16,    15];
    var MON_SCORE    = [10,   20,     50,    80,    150,   250];
