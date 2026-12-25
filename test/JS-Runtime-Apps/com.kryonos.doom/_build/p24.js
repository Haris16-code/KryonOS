
    // =========================================================================
    // 25. MONSTER AI
    // -------------------------------------------------------------------------
    //    IDLE -> CHASE -> ATTACK -> CHASE ... with PAIN interrupts and a
    //    DYING -> DEAD sequence that leaves a corpse behind.
    //  Monsters also fight each other when one damages another (infighting).
    // =========================================================================

    // Wake every monster that can hear a loud noise at (x, y).
    function alertMonsters(x, y, radius) {
        var i, dx, dy, r2 = radius * radius;
        for (i = 0; i < MAX_ENT; i++) {
            if (E_TY[i] !== ET_MONSTER || E_WAKE[i]) continue;
            if (E_ST[i] === MS_DYING || E_ST[i] === MS_DEAD) continue;
            dx = E_X[i] - x; dy = E_Y[i] - y;
            if (dx * dx + dy * dy < r2) {
                E_WAKE[i] = 1;
                E_ST[i] = MS_CHASE;
            }
        }
    }

    // Apply damage to a monster. src is the attacking monster index or -1.
    function damageMonster(i, amount, src) {
        if (E_TY[i] !== ET_MONSTER) return;
        if (E_ST[i] === MS_DYING || E_ST[i] === MS_DEAD) return;

        amount = Math.round(amount);
        if (amount < 1) amount = 1;
        E_HP[i] -= amount;
        E_WAKE[i] = 1;
        spawnBlood(E_X[i], E_Y[i], E_Z[i] + E_H[i] * 0.55, E_BLOOD[i]);

        // infighting - being shot by another monster makes it fight back
        if (src >= 0 && src !== i && E_TY[src] === ET_MONSTER) E_GRUDGE[i] = src;

        if (E_HP[i] <= 0) {
            E_ST[i] = MS_DYING;
            E_TT[i] = 0;
            E_SPR[i] = MON_SPR[E_MON[i]][0];
            Game_onMonsterKilled(i);
            Play_sound(SND_MONSTER_DIE);
        } else if (FM.random() < MON_PAIN[E_MON[i]]) {
            E_ST[i] = MS_PAIN;
            E_PAIN[i] = 0.18;
        }
    }

    // Pick the sprite rotation (front / profile / back) for a monster.
    function monsterView(i, px, py) {
        var ang = FM.atan2(E_Y[i] - py, E_X[i] - px);     // player -> monster
        var facing = FM.atan2(py - E_Y[i], px - E_X[i]);  // monster -> player
        var rel = normalizeAngle(facing - ang);
        if (rel < 0.9 || rel > 5.38) return 0;
        if (rel > 2.24 && rel < 4.04) return 2;
        return 1;
    }

    // Move a monster one step towards (tx, ty) with simple obstacle avoidance.
    function monsterMove(i, tx, ty, dt) {
        var dx = tx - E_X[i], dy = ty - E_Y[i];
        var d = FM.sqrt(dx * dx + dy * dy);
        if (d < 0.06) return;

        var spd = MON_SPEED[E_MON[i]] * SKILL_MONSTER_SPD[World.skill];
        var step = spd * dt;
        if (step > d) step = d;
        var mx = (dx / d) * step, my = (dy / d) * step;

        // Randomise the wander direction periodically so monsters never jam
        E_MTIME[i] += dt;
        if (E_MTIME[i] > 0.6) { E_MTIME[i] = 0; E_MDIR[i] = FM.random() * 6.283; }

        var res = moveSlideXY(E_X[i], E_Y[i], mx, my, E_RAD[i]);
        if (res & 1) E_X[i] += mx;
        if (res & 2) E_Y[i] += my;

        if (res === 0) {
            var wx = FM.cos(E_MDIR[i]) * step, wy = FM.sin(E_MDIR[i]) * step;
            res = moveSlideXY(E_X[i], E_Y[i], wx, wy, E_RAD[i]);
            if (res & 1) E_X[i] += wx;
            if (res & 2) E_Y[i] += wy;
        }

        // push apart monsters that are standing on top of each other
        var other = monsterNear(E_X[i], E_Y[i], E_RAD[i] * 0.85, i);
        if (other >= 0) {
            var ox = E_X[i] - E_X[other], oy = E_Y[i] - E_Y[other];
            var od = FM.sqrt(ox * ox + oy * oy);
            if (od > 0.01) {
                var r2 = moveSlideXY(E_X[i], E_Y[i], (ox / od) * step * 0.7, (oy / od) * step * 0.7, E_RAD[i]);
                if (r2 & 1) E_X[i] += (ox / od) * step * 0.7;
                if (r2 & 2) E_Y[i] += (oy / od) * step * 0.7;
            }
        }
    }
