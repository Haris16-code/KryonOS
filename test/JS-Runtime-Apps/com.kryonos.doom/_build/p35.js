
    // =========================================================================
    // 37. WEAPONS
    // =========================================================================
    var WEAPON_AMMO_TYPE = [-1, AMMO_BULLETS, AMMO_SHELLS, AMMO_BULLETS, AMMO_ROCKETS, AMMO_CELLS];
    var WEAPON_DMG_LO    = [8, 8, 4, 6, 20, 8];
    var WEAPON_DMG_HI    = [16, 16, 6, 10, 40, 12];
    var WEAPON_PELLETS   = [1, 1, 7, 1, 1, 1];
    var WEAPON_SPREAD    = [0.05, 0.015, 0.100, 0.045, 0.0, 0.030];
    var WEAPON_COOLDOWN  = [0.40, 0.30, 0.75, 0.10, 0.90, 0.085];
    var WEAPON_RANGE     = [1.7, 22, 13, 22, 22, 22];
    var WEAPON_SOUNDW    = [SND_MELEE, SND_PISTOL, SND_SHOTGUN, SND_CHAINGUN, SND_ROCKET, SND_PLASMA];
    var WEAPON_KICK      = [3, 5, 13, 4, 17, 3];
    var WEAPON_PROJW     = [-1, -1, -1, -1, PROJ_ROCKET, PROJ_PLASMA];

    // Mild auto aim - snaps onto the nearest visible monster in the cone.
    // Essential for a touch only control scheme.
    function Player_autoAim(ang) {
        var i, dx, dy, d, a, rel, tol;
        var bestAng = ang, bestD = 1e9, found = false;
        for (i = 0; i < MAX_ENT; i++) {
            if (E_TY[i] !== ET_MONSTER) continue;
            if (E_ST[i] === MS_DEAD || E_ST[i] === MS_DYING) continue;
            dx = E_X[i] - Player.x; dy = E_Y[i] - Player.y;
            d = FM.sqrt(dx * dx + dy * dy);
            if (d > 24 || d < 0.001) continue;
            a = FM.atan2(dy, dx);
            rel = a - ang;
            while (rel > 3.14159265) rel -= TWO_PI;
            while (rel < -3.14159265) rel += TWO_PI;
            tol = FM.atan2(E_RAD[i] + 0.28, d);
            if (Math.abs(rel) <= tol && d < bestD) {
                if (lineOfSight(Player.x, Player.y, E_X[i], E_Y[i])) {
                    bestD = d; bestAng = a; found = true;
                }
            }
        }
        return found ? bestAng : ang;
    }

    // March a bullet along a ray until it hits a wall or a monster.
    function hitscan(ox, oy, ang, range, dmgLo, dmgHi) {
        var dx = FM.cos(ang), dy = FM.sin(ang);
        var step = 0.14;
        var n = Math.ceil(range / step);
        var x = ox, y = oy, i;
        for (i = 0; i < n; i++) {
            x += dx * step;
            y += dy * step;
            if (solidAt(x | 0, y | 0)) {
                spawnPuff(x - dx * 0.12, y - dy * 0.12, 0.5);
                return;
            }
            var m = monsterNear(x, y, 0.30, -1);
            if (m >= 0) {
                damageMonster(m, FM.randInt(dmgLo, dmgHi), -1);
                return;
            }
        }
    }

    function FireWeapon() {
        var w = Player.weapon;
        if (!Player.hasWeapon[w]) { PlayerCycleWeapon(1); return; }

        var at = WEAPON_AMMO_TYPE[w];
        if (at >= 0 && Player.ammo[at] <= 0) {
            Play_sound(SND_NOAMMO);
            Player.fireCooldown = 0.35;
            PlayerSwitchToBestWeapon();
            return;
        }
        if (at >= 0) Player.ammo[at]--;

        Player.fireCooldown = WEAPON_COOLDOWN[w];
        if (w !== WEAPON_FIST) Player.muzzleTimer = 0.075;
        Player.kickY = WEAPON_KICK[w];
        Player.kickX = (FM.random() - 0.5) * WEAPON_KICK[w] * 0.5;
        Play_sound(WEAPON_SOUNDW[w]);
        alertMonsters(Player.x, Player.y, 11);

        var baseAng = Player_autoAim(Player.angle);
        var p, a;

        if (WEAPON_PROJW[w] >= 0) {
            var spd = (w === WEAPON_ROCKET) ? 8.0 : 11.0;
            spawnProjectile(
                Player.x + FM.cos(baseAng) * 0.35,
                Player.y + FM.sin(baseAng) * 0.35,
                0.42,
                FM.cos(baseAng) * spd, FM.sin(baseAng) * spd,
                FM.randInt(WEAPON_DMG_LO[w], WEAPON_DMG_HI[w]),
                WEAPON_PROJW[w], true, -1);
            if (w === WEAPON_ROCKET) Shake(4);
            return;
        }

        var lo = WEAPON_DMG_LO[w], hi = WEAPON_DMG_HI[w];
        if (w === WEAPON_FIST && Player.berserk > 0) { lo *= 10; hi *= 10; }
        var pellets = WEAPON_PELLETS[w];
        for (p = 0; p < pellets; p++) {
            a = baseAng + (FM.random() - 0.5) * 2 * WEAPON_SPREAD[w];
            hitscan(Player.x, Player.y, a, WEAPON_RANGE[w], lo, hi);
        }
    }

    function PlayerSwitchWeapon(w) {
        if (w < 0 || w >= NUM_WEAPONS) return;
        if (!Player.hasWeapon[w]) { Play_sound(SND_NOAMMO); return; }
        if (Player.weapon === w) return;
        Player.weapon = w;
        Player.fireCooldown = 0.22;
        Player.kickY = 12;
        Player.muzzleTimer = 0;
        Play_sound(SND_MENU);
    }

    function PlayerCycleWeapon(dir) {
        if (dir === 0) return;
        var w = Player.weapon, i;
        for (i = 0; i < NUM_WEAPONS; i++) {
            w += dir;
            if (w < 0) w = NUM_WEAPONS - 1;
            if (w >= NUM_WEAPONS) w = 0;
            if (Player.hasWeapon[w]) { PlayerSwitchWeapon(w); return; }
        }
    }

    // Fall back to the most powerful weapon that still has ammunition.
    function PlayerSwitchToBestWeapon() {
        var w, at;
        for (w = NUM_WEAPONS - 1; w >= 0; w--) {
            if (!Player.hasWeapon[w]) continue;
            at = WEAPON_AMMO_TYPE[w];
            if (at < 0 || Player.ammo[at] > 0) {
                if (Player.weapon !== w) {
                    Player.weapon = w;
                    Player.fireCooldown = 0.30;
                    Play_sound(SND_MENU);
                }
                return;
            }
        }
    }
