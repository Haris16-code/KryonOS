
    // A monster lands its blow: melee slam, hitscan shot or projectile.
    function monsterStrike(i, tx, ty, dist, tIsPlayer) {
        var m = E_MON[i];
        var lo = MON_DMG_LO[m], hi = MON_DMG_HI[m];
        var meleeRange = E_RAD[i] + 0.95;
        var g = E_GRUDGE[i];
        var s, dmg, ang, spd, kind, acc, salvos;

        if (MON_MELEE[m] && dist <= meleeRange + 0.6) {
            dmg = FM.randInt(lo, hi);
            if (tIsPlayer) Player_damage(dmg);
            else if (g >= 0) damageMonster(g, dmg, i);
            Play_sound(SND_MELEE);
            return;
        }

        if (!MON_RANGED[m]) return;

        if (m === MON_ZOMBIE || m === MON_SHOTGUN) {
            acc = (m === MON_SHOTGUN) ? 0.72 : 0.80;
            salvos = (m === MON_SHOTGUN) ? 3 : 1;
            for (s = 0; s < salvos; s++) {
                if (FM.random() < acc) {
                    dmg = FM.randInt(lo, hi);
                    if (tIsPlayer) Player_damage(dmg);
                    else if (g >= 0) damageMonster(g, dmg, i);
                } else {
                    spawnPuff(E_X[i] + (tx - E_X[i]) * 0.4,
                        E_Y[i] + (ty - E_Y[i]) * 0.4, 0.5);
                }
            }
        } else {
            kind = (m === MON_IMP) ? PROJ_FIREBALL : PROJ_PLASMA;
            dmg = FM.randInt(lo, hi);
            ang = FM.atan2(ty - E_Y[i], tx - E_X[i]) + (FM.random() - 0.5) * 0.10;
            spd = (m === MON_IMP) ? 5.0 : 6.0;
            spawnProjectile(
                E_X[i] + FM.cos(ang) * 0.4,
                E_Y[i] + FM.sin(ang) * 0.4,
                E_Z[i] + E_H[i] * 0.62,
                FM.cos(ang) * spd, FM.sin(ang) * spd,
                dmg, kind, false, i);
        }
        Play_sound(m === MON_IMP ? SND_IMP_THROW : SND_BARON);
    }
