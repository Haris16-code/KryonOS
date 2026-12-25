
    // =========================================================================
    // 13. MONSTER CATALOGUE + LAZY SPRITE SET BUILDER
    // =========================================================================
    var MON_ZOMBIE = 0, MON_SHOTGUN = 1, MON_IMP = 2;
    var MON_DEMON = 3, MON_CACO = 4, MON_BARON = 5;
    var NUM_MONSTERS = 6;

    var MON_NAME = ["Zombieman", "Shotgun Guy", "Imp", "Demon", "Cacodemon", "Baron"];
    var MON_BLOOD = [C_RED, C_RED, C_RED, C_RED, C_BLUE, C_GREEN];

    var MON_SPR = new Array(NUM_MONSTERS);      // [type][view * 3 + frame]
    var MON_DEATH = new Array(NUM_MONSTERS);    // corpse sprite per type

    // Palette recipes for the parametric humanoid painter.
    var MON_CFG = [
        // Zombieman - former human with a rifle
        {
            skin: C_TAN, skinD: C_LEATHER, skinL: C_CREAM, hair: C_DKBROWN,
            cloth: C_DKGREEN, clothD: C_BLACK, pants: C_DKGRAY, pantsD: C_INK,
            gun: C_INK, eye: C_BLACK, bulk: 0, shooter: true
        },
        // Shotgun Guy - red uniform, sawn off shotgun
        {
            skin: C_TAN, skinD: C_LEATHER, skinL: C_CREAM, hair: C_INK,
            cloth: C_RED, clothD: C_MAROON, pants: C_MAROON, pantsD: C_DKRED,
            gun: C_INK, eye: C_BLACK, bulk: 1, shooter: true
        },
        // Imp - brown spiked demon that hurls fireballs
        {
            skin: C_BROWN, skinD: C_DKBROWN, skinL: C_LEATHER, hair: C_DKBROWN,
            cloth: C_BROWN, clothD: C_DKBROWN, pants: C_BROWN, pantsD: C_DKBROWN,
            gun: C_LEATHER, eye: C_RED, bulk: 1, horns: true, ribs: true, thrower: true
        },
        // Demon - the pinky, all muscle and teeth
        {
            skin: C_TAN, skinD: C_LEATHER, skinL: C_CREAM, hair: C_LEATHER,
            cloth: C_TAN, clothD: C_LEATHER, pants: C_TAN, pantsD: C_LEATHER,
            gun: C_CREAM, eye: C_RED, bulk: 2, bigHead: true, ribs: true
        },
        null,
        // Baron of Hell - huge green horned bruiser
        {
            skin: C_GREEN, skinD: C_DKGREEN, skinL: C_LTGREEN, hair: C_DKGREEN,
            cloth: C_GREEN, clothD: C_DKGREEN, pants: C_GREEN, pantsD: C_DKGREEN,
            gun: C_DKGREEN, eye: C_LTGOLD, bulk: 2, horns: true, ribs: true, thrower: true
        }
    ];

    function buildMonsterArt(used) {
        var ty, v, f, set;
        for (ty = 0; ty < NUM_MONSTERS; ty++) {
            if (!used[ty]) { MON_SPR[ty] = null; MON_DEATH[ty] = null; continue; }
            if (MON_SPR[ty]) continue;
            FM.seed = 104729 * (ty + 3) + 5;
            set = [];
            for (v = 0; v < 3; v++) {
                for (f = 0; f < 3; f++) {
                    set.push(ty === MON_CACO ? paintCacodemon(v, f) : paintHumanoid(MON_CFG[ty], v, f));
                }
            }
            MON_SPR[ty] = set;
            MON_DEATH[ty] = sSquash(
                set[0],
                (ty === MON_CACO) ? 0.50 : 0.42,
                (ty === MON_CACO) ? C_PINK : C_BRIGHTRED,
                MON_BLOOD[ty]
            );
        }
    }

    function buildLevelMonsters(def) {
        var used = new Uint8Array(NUM_MONSTERS);
        var m;
        for (m = 0; m < def.monsters.length; m++) used[def.monsters[m][2]] = 1;
        buildMonsterArt(used);
    }
