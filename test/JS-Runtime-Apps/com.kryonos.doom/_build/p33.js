
    // =========================================================================
    // 35. DOORS
    // =========================================================================
    function findDoorInFront(reach) {
        var dx = FM.cos(Player.angle), dy = FM.sin(Player.angle);
        var s, cx, cy, i;
        for (s = 0.25; s <= reach; s += 0.2) {
            cx = (Player.x + dx * s) | 0;
            cy = (Player.y + dy * s) | 0;
            if (cx < 0 || cy < 0 || cx >= MAP_W || cy >= MAP_H) return null;
            i = cy * MAP_W + cx;
            if (World.map[i] === CELL_DOOR) return World.doors[World.doorAt[i]];
            if (World.map[i] === CELL_SOLID) return null;
        }
        return null;
    }

    function openDoor(d) {
        if (!d) return false;
        if (d.state === 1 || d.state === 2 || d.openness > 0.02) {
            if (d.state === 2) d.timer = 5;              // keep it open
            return false;
        }
        if (d.locked) {
            var need = d.kind - 1;                       // blue 0, red 1, yellow 2
            if (!Player.keys[need]) {
                d.tried = 0.9;
                Play_sound(SND_LOCKED);
                Game_setMessage(need === 0 ? "YOU NEED A BLUE KEYCARD" :
                    need === 1 ? "YOU NEED A RED KEYCARD" :
                        "YOU NEED A YELLOW KEYCARD");
                return false;
            }
        }
        d.state = 1;
        if (d.kind === DOOR_SECRET) {
            Play_sound(SND_SECRET);
            Game_setMessage("A SECRET IS REVEALED!");
        } else {
            Play_sound(SND_DOOR);
        }
        return true;
    }

    function updateDoors(dt) {
        var i, d;
        for (i = 0; i < World.doors.length; i++) {
            d = World.doors[i];
            if (d.tried > 0) d.tried -= dt;

            if (d.state === 1) {
                d.openness += dt * 1.7;
                if (d.openness >= 1) { d.openness = 1; d.state = 2; d.timer = 5.0; }
            } else if (d.state === 2) {
                d.timer -= dt;
                if (d.timer <= 0 && dist2d(Player.x, Player.y, d.cx, d.cy) > 0.95) {
                    d.state = 3;
                    Play_sound(SND_DOOR);
                }
            } else if (d.state === 3) {
                d.openness -= dt * 1.7;
                if (d.openness <= 0) { d.openness = 0; d.state = 0; }
            }
        }
    }
