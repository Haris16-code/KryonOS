
    // =========================================================================
    // 36. PLAYER MOVEMENT + INTERACTION
    // =========================================================================
    function Player_move(dx, dy) {
        var res = moveSlideXY(Player.x, Player.y, dx, dy, PLAYER_RADIUS);
        if (res & 1) Player.x += dx;
        if (res & 2) Player.y += dy;
    }

    function Player_pushOutOfMonsters() {
        var m = monsterNear(Player.x, Player.y, PLAYER_RADIUS * 0.5, -1);
        if (m < 0) return;
        var dx = Player.x - E_X[m], dy = Player.y - E_Y[m];
        var d = FM.sqrt(dx * dx + dy * dy);
        var minD = E_RAD[m] + PLAYER_RADIUS;
        if (d > 0.001 && d < minD) {
            var push = (minD - d);
            Player.x += (dx / d) * push;
            Player.y += (dy / d) * push;
        }
    }

    function Player_update(dt) {
        if (Player.dead) {
            Touch.clearLatches();
            GameInput.usePressed = false;
            updateShake(dt);
            return;
        }

        // ---- look ----------------------------------------------------------
        if (Touch.turnDelta !== 0) {
            Player.angle = normalizeAngle(Player.angle + Touch.turnDelta);
        }
        if (GameInput.turnDelta !== 0) {
            Player.angle = normalizeAngle(Player.angle + GameInput.turnDelta);
            GameInput.turnDelta = 0;
        }
        if (GameInput.turnLeft) Player.angle = normalizeAngle(Player.angle - 3.5 * dt);
        if (GameInput.turnRight) Player.angle = normalizeAngle(Player.angle + 3.5 * dt);

        // ---- movement -------------------------------------------------------
        var fwd = Touch.moveFwd + GameInput.moveFwd;
        var side = Touch.moveSide + GameInput.moveSide;
        if (fwd > 0.85) fwd = 1.35;                      // responsive run threshold
        else if (fwd < -0.85) fwd = -1.0;
        fwd = FM.clamp(fwd, -1.35, 1.35);
        side = FM.clamp(side, -1.0, 1.0);
        var dfx = FM.cos(Player.angle), dfy = FM.sin(Player.angle);
        var mvx = dfx * fwd + (-dfy) * side * Player.strafeScale;
        var mvy = dfy * fwd + dfx * side * Player.strafeScale;

        var ml = FM.sqrt(mvx * mvx + mvy * mvy);
        if (ml > 1) { mvx /= ml; mvy /= ml; }

        var speed = Player.moveSpeed * dt;
        if (ml > 0.02) {
            Player_move(mvx * speed, mvy * speed);

            Player.bobPhase += dt * (7.4 + ml * 3.0);
            Player.bobSin = FM.sin(Player.bobPhase);
            Player.bobCos = FM.cos(Player.bobPhase * 2) * 0.6;

            // walking into a normal door shoves it open (mobile friendly)
            var d = findDoorInFront(0.85);
            if (d && (d.kind === DOOR_NORMAL || d.kind === DOOR_SECRET) && d.state === 0) openDoor(d);
        } else {
            Player.bobSin *= (1 - Math.min(1, dt * 6));
            Player.bobCos *= (1 - Math.min(1, dt * 6));
            Player.bobPhase += dt * 1.2;
        }

        Player_pushOutOfMonsters();

        // ---- interaction ----------------------------------------------------
        if (GameInput.usePressed) {
            GameInput.usePressed = false;
            var dd = findDoorInFront(1.25);
            if (dd) openDoor(dd);
            else if (!World_TryExitSwitch()) Play_sound(SND_SWITCH);
        }

        if (GameInput.weaponSelect >= 0) {
            PlayerSwitchWeapon(GameInput.weaponSelect);
            GameInput.weaponSelect = -1;
        }
        if (GameInput.weaponCycle !== 0) {
            PlayerCycleWeapon(GameInput.weaponCycle);
            GameInput.weaponCycle = 0;
        }

        // ---- firing ----------------------------------------------------------
        if (Player.fireCooldown > 0) Player.fireCooldown -= dt;
        if (Player.muzzleTimer > 0) Player.muzzleTimer -= dt;

        if ((GameInput.fireDown || Touch.tapFire) && Player.fireCooldown <= 0) FireWeapon();

        // ---- weapon recoil recovery -----------------------------------------
        var rec = Math.min(1, dt * 9);
        Player.kickY -= Player.kickY * rec;
        Player.kickX -= Player.kickX * rec;

        // ---- secret area detection ------------------------------------------
        var si = (Player.y | 0) * MAP_W + (Player.x | 0);
        if (si >= 0 && si < MAP_CELLS) {
            var sid = World.secretId[si];
            if (sid > 0 && !World.secretFound[sid - 1]) {
                World.secretFound[sid - 1] = 1;
                Game_foundSecret();
            }
        }

        PickUpNearbyItems();
        Player.levelTime += dt;
    }

    function PickUpNearbyItems() {
        var i, dx, dy, r;
        for (i = 0; i < MAX_ENT; i++) {
            if (E_TY[i] !== ET_ITEM) continue;
            dx = E_X[i] - Player.x;
            dy = E_Y[i] - Player.y;
            r = E_RAD[i] + PLAYER_RADIUS;
            if (dx * dx + dy * dy <= r * r) {
                if (Player_pickup(E_MON[i])) {
                    entKill(i);
                    if (Player.dead) return;
                }
            }
        }
    }

    // The exit switch is a floor item - standing on it also ends the level.
    function World_TryExitSwitch() {
        var i;
        for (i = 0; i < MAX_ENT; i++) {
            if (E_TY[i] !== ET_ITEM || E_MON[i] !== IT_EXIT) continue;
            if (dist2d(Player.x, Player.y, E_X[i], E_Y[i]) < 1.15) {
                Game_endLevel(true);
                return true;
            }
        }
        return false;
    }
