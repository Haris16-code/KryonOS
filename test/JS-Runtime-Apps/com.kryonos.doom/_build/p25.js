
    // -------------------------------------------------------------------------
    //  Per frame monster update (with staggered 4-phase LOS caching)
    // -------------------------------------------------------------------------
    var aiLosTick = 0;
    var E_LOS = new Uint8Array(64);

    function updateMonsters(dt) {
        var i, m, tx, ty, tRad, tIsPlayer, dx, dy, distSq, dist, sight, view, canSee;
        var meleeRange, alive = 0, f, g;
        var px = Player.x, py = Player.y;
        aiLosTick = (aiLosTick + 1) & 3;

        for (i = 0; i < MAX_ENT; i++) {
            if (E_TY[i] !== ET_MONSTER) continue;
            m = E_MON[i];

            // ---------------- death sequence ---------------------------------
            if (E_ST[i] === MS_DYING) {
                E_TT[i] += dt;
                f = E_TT[i] / 0.55;
                if (f >= 1) {
                    E_ST[i] = MS_DEAD;
                    E_SPR[i] = MON_DEATH[m];
                    E_W[i] = MON_WIDTH[m] * 1.05;
                    E_H[i] = 0.28;
                    E_RAD[i] = 0;
                } else {
                    E_Z[i] = -MON_HEIGHT[m] * 0.30 * f;
                    E_H[i] = MON_HEIGHT[m] * (1 - 0.55 * f);
                }
                continue;
            }
            if (E_ST[i] === MS_DEAD) continue;

            alive++;

            // ---------------- pain stun --------------------------------------
            if (E_ST[i] === MS_PAIN) {
                E_PAIN[i] -= dt;
                if (E_PAIN[i] <= 0) E_ST[i] = MS_CHASE;
                continue;
            }

            // ---------------- select a target --------------------------------
            tx = px; ty = py; tRad = PLAYER_RADIUS; tIsPlayer = true;
            g = E_GRUDGE[i];
            if (g >= 0) {
                if (E_TY[g] !== ET_MONSTER || E_ST[g] === MS_DEAD || E_ST[g] === MS_DYING) {
                    E_GRUDGE[i] = -1;
                } else {
                    tx = E_X[g]; ty = E_Y[g]; tRad = E_RAD[g]; tIsPlayer = false;
                }
            }

            dx = tx - E_X[i]; dy = ty - E_Y[i];
            distSq = dx * dx + dy * dy;
            sight = MON_SIGHT[m];

            // ---------------- idle -------------------------------------------
            if (E_ST[i] === MS_IDLE) {
                if (distSq < sight * sight) {
                    if (((i + aiLosTick) & 3) === 0) {
                        E_LOS[i] = lineOfSight(E_X[i], E_Y[i], tx, ty) ? 1 : 0;
                    }
                    if (E_LOS[i]) {
                        E_WAKE[i] = 1;
                        E_ST[i] = MS_CHASE;
                    } else {
                        E_ANIM[i] += dt;
                        if (E_ANIM[i] > 0.55) { E_ANIM[i] = 0; E_AFR[i] = 1 - E_AFR[i]; }
                        E_SPR[i] = monSprite(m, monsterView(i, px, py), E_AFR[i]);
                        continue;
                    }
                } else {
                    E_LOS[i] = 0;
                    E_ANIM[i] += dt;
                    if (E_ANIM[i] > 0.55) { E_ANIM[i] = 0; E_AFR[i] = 1 - E_AFR[i]; }
                    E_SPR[i] = monSprite(m, monsterView(i, px, py), E_AFR[i]);
                    continue;
                }
            }

            dist = FM.sqrt(distSq);
            view = monsterView(i, px, py);
            if (dist < sight * 1.5) {
                if (((i + aiLosTick) & 3) === 0 || E_CD[i] <= 0) {
                    E_LOS[i] = lineOfSight(E_X[i], E_Y[i], tx, ty) ? 1 : 0;
                }
                canSee = (E_LOS[i] === 1);
            } else {
                E_LOS[i] = 0;
                canSee = false;
            }

            // ---------------- attack -----------------------------------------
            if (E_ST[i] === MS_ATTACK) {
                E_TT[i] += dt;
                if (!E_HIT[i] && E_TT[i] > 0.18) {
                    E_HIT[i] = 1;
                    monsterStrike(i, tx, ty, dist, tIsPlayer);
                }
                if (E_TT[i] >= 0.45) {
                    E_ST[i] = MS_CHASE;
                    E_CD[i] = MON_COOLDOWN[m] * (0.8 + FM.random() * 0.5);
                    E_HIT[i] = 0;
                }
                E_SPR[i] = monSprite(m, view, 2);
                continue;
            }

            // ---------------- chase ------------------------------------------
            meleeRange = E_RAD[i] + tRad + 0.75;
            E_CD[i] -= dt * 1000;

            if (E_CD[i] <= 0 && canSee &&
                ((MON_MELEE[m] && dist <= meleeRange) || (MON_RANGED[m] && dist <= 9.0))) {
                E_ST[i] = MS_ATTACK;
                E_TT[i] = 0;
                E_HIT[i] = 0;
                Play_sound(m === MON_ZOMBIE ? SND_PISTOL :
                    m === MON_SHOTGUN ? SND_SHOTGUN : SND_IMP_THROW);
                continue;
            }

            // Ranged only attackers hold their ground, melee ones charge in.
            if (MON_RANGED[m] && !MON_MELEE[m] && dist < 2.4 && g < 0) {
                monsterMove(i, E_X[i] - dx, E_Y[i] - dy, dt);
            } else {
                monsterMove(i, tx, ty, dt);
            }

            E_ANIM[i] += dt;
            if (E_ANIM[i] > 0.28) { E_ANIM[i] = 0; E_AFR[i] = (E_AFR[i] + 1) % 2; }
            E_SPR[i] = monSprite(m, view, E_AFR[i]);
        }
        Entities.aliveMonsters = alive;
    }
