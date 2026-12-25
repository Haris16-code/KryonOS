
    // =========================================================================
    // 23. COLLISION & LINE OF SIGHT HELPERS
    // =========================================================================
    function spotFree(x, y, radius) {
        if (solidAt(x | 0, y | 0)) return false;
        if (radius <= 0) return true;
        var r = radius * 0.9;
        if (solidAt((x - r) | 0, y | 0)) return false;
        if (solidAt((x + r) | 0, y | 0)) return false;
        if (solidAt(x | 0, (y - r) | 0)) return false;
        if (solidAt(x | 0, (y + r) | 0)) return false;
        if (solidAt((x - r) | 0, (y - r) | 0)) return false;
        if (solidAt((x + r) | 0, (y - r) | 0)) return false;
        if (solidAt((x - r) | 0, (y + r) | 0)) return false;
        if (solidAt((x + r) | 0, (y + r) | 0)) return false;
        return true;
    }

    // Move a thing with wall sliding. Returns true when anything moved.
    function moveSlideXY(px, py, dx, dy, radius) {
        if (spotFree(px + dx, py + dy, radius)) return 3;
        var m = 0;
        if (dx !== 0 && spotFree(px + dx, py, radius)) m |= 1;
        if (dy !== 0 && spotFree(px, py + dy, radius)) m |= 2;
        return m;
    }

    // Stepped ray check used by monster sight and hitscan traces.
    function lineOfSight(x1, y1, x2, y2) {
        var dx = x2 - x1, dy = y2 - y1;
        var d = FM.sqrt(dx * dx + dy * dy);
        if (d < 0.001) return true;
        var steps = Math.ceil(d / 0.25);
        var sx = dx / steps, sy = dy / steps;
        var x = x1, y = y1;
        for (var i = 0; i < steps; i++) {
            x += sx; y += sy;
            if (blocksSight(x | 0, y | 0)) return false;
        }
        return true;
    }

    // Nearest live monster whose body overlaps the circle. -1 when none.
    function monsterNear(x, y, radius, ignore) {
        var i, dx, dy, r, rr;
        for (i = 0; i < MAX_ENT; i++) {
            if (E_TY[i] !== ET_MONSTER) continue;
            if (i === ignore) continue;
            if (E_ST[i] === MS_DYING || E_ST[i] === MS_DEAD) continue;
            dx = E_X[i] - x; dy = E_Y[i] - y;
            r = E_RAD[i] + radius;
            rr = r * r;
            if (dx * dx + dy * dy < rr) return i;
        }
        return -1;
    }

    // =========================================================================
    // 24. PROJECTILE / PARTICLE UPDATE
    // =========================================================================
    function updateProjectiles(dt) {
        var i, nx, ny, dx, dy, hit;
        for (i = 0; i < MAX_ENT; i++) {
            if (E_TY[i] !== ET_PROJECTILE) continue;

            nx = E_X[i] + E_VX[i] * dt;
            ny = E_Y[i] + E_VY[i] * dt;

            if (solidAt(nx | 0, ny | 0)) {
                projectileImpact(i, E_X[i], E_Y[i]);
                entKill(i);
                continue;
            }
            E_X[i] = nx; E_Y[i] = ny;

            if (!E_FP[i]) {
                // enemy shot - test against the marine
                dx = E_X[i] - Player.x; dy = E_Y[i] - Player.y;
                if (dx * dx + dy * dy < 0.09 &&
                    E_Z[i] > Player.z - 0.25 && E_Z[i] < Player.z + PLAYER_EYE + 0.4) {
                    Player_damage(E_DMG[i]);
                    projectileImpact(i, E_X[i], E_Y[i]);
                    entKill(i);
                    continue;
                }
            } else {
                hit = monsterNear(E_X[i], E_Y[i], E_RAD[i] + 0.06, -1);
                if (hit >= 0) {
                    damageMonster(hit, E_DMG[i], -1);
                    projectileImpact(i, E_X[i], E_Y[i]);
                    entKill(i);
                    continue;
                }
            }

            E_LIFE[i] -= dt;
            if (E_LIFE[i] <= 0) {
                projectileImpact(i, E_X[i], E_Y[i]);
                entKill(i);
            }
        }
    }

    function projectileImpact(i, x, y) {
        var k, t, d, pd;
        if (E_MON[i] === PROJ_ROCKET) {
            Play_sound(SND_ROCKET_HIT);
            for (k = 0; k < MAX_ENT; k++) {
                if (E_TY[k] !== ET_MONSTER) continue;
                if (E_ST[k] === MS_DEAD || E_ST[k] === MS_DYING) continue;
                d = dist2d(E_X[k], E_Y[k], x, y);
                if (d < 2.2) damageMonster(k, E_DMG[i] * (1 - d / 2.6), -1);
            }
            pd = dist2d(Player.x, Player.y, x, y);
            if (pd < 2.2) Player_damage(Math.round(18 * (1 - pd / 2.6)));
            for (k = 0; k < 6; k++) {
                spawnPuff(x + (FM.random() - 0.5) * 0.6,
                    y + (FM.random() - 0.5) * 0.6,
                    E_Z[i] + (FM.random() - 0.5) * 0.5);
            }
            Shake(5);
        } else {
            Play_sound(SND_IMPACT);
            for (k = 0; k < 3; k++) {
                spawnPuff(x + (FM.random() - 0.5) * 0.25,
                    y + (FM.random() - 0.5) * 0.25, E_Z[i]);
            }
        }
    }

    function updateParticles(dt) {
        var i;
        for (i = 0; i < MAX_ENT; i++) {
            if (E_TY[i] !== ET_PUFF) continue;
            E_LIFE[i] -= dt;
            if (E_LIFE[i] <= 0) entKill(i);
        }
    }
