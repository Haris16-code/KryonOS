
    // =========================================================================
    // 34. ITEM PICKUP
    // =========================================================================
    function ammoPickupAmount(base) {
        return Math.max(1, Math.round(base * SKILL_AMMO_SCALE[World.skill]));
    }

    function PlayerGiveWeapon(w, ammoType, ammoAmount) {
        if (!Player.hasWeapon[w]) {
            Player.hasWeapon[w] = true;
            Play_sound(SND_WEAPON_UP);
            Game_setMessage(WEAPON_NAME[w] + " ACQUIRED");
        }
        Player.ammo[ammoType] += ammoAmount;
        if (Player.ammo[ammoType] > AMMO_MAX[ammoType]) Player.ammo[ammoType] = AMMO_MAX[ammoType];
    }

    // Returns true when the item was consumed and should be removed.
    function Player_pickup(kind) {
        var a = -1, amt = 0;

        if (kind === IT_HEALTH_SMALL) {
            if (Player.health >= 100) return false;
            Player.health += 10;
            if (Player.health > 100) Player.health = 100;
        } else if (kind === IT_HEALTH_MED) {
            if (Player.health >= 100) return false;
            Player.health += 25;
            if (Player.health > 100) Player.health = 100;
        } else if (kind === IT_ARMOR_BONUS) {
            if (Player.armour >= 200) return false;
            Player.armour += 2;
            if (Player.armour > 200) Player.armour = 200;
        } else if (kind === IT_ARMOR) {
            if (Player.armour >= 100) return false;
            Player.armour = 100;
        } else if (kind === IT_SOULSPHERE) {
            if (Player.health >= 200) return false;
            Player.health = 200;
        } else if (kind === IT_BERSERK) {
            if (Player.health >= 100 && Player.berserk > 0) return false;
            if (Player.health < 100) Player.health = 100;
            Player.berserk = 1;
            Game_setMessage("BERSERK! FISTS OF FURY");
        } else if (kind === IT_CLIP) {
            a = AMMO_BULLETS; amt = ammoPickupAmount(AMMO_PICKUP_SMALL[AMMO_BULLETS]);
        } else if (kind === IT_AMMOBOX || kind === IT_BELT) {
            a = AMMO_BULLETS; amt = ammoPickupAmount(AMMO_PICKUP_LARGE[AMMO_BULLETS]);
        } else if (kind === IT_SHELLS) {
            a = AMMO_SHELLS; amt = ammoPickupAmount(AMMO_PICKUP_SMALL[AMMO_SHELLS]);
        } else if (kind === IT_ROCKET_AMMO) {
            a = AMMO_ROCKETS; amt = ammoPickupAmount(AMMO_PICKUP_SMALL[AMMO_ROCKETS]);
        } else if (kind === IT_CELL) {
            a = AMMO_CELLS; amt = ammoPickupAmount(AMMO_PICKUP_SMALL[AMMO_CELLS]);
        } else if (kind === IT_KEY_BLUE) {
            if (Player.keys[0]) return false;
            Player.keys[0] = true;
            Game_setMessage("PICKED UP A BLUE KEYCARD");
        } else if (kind === IT_KEY_RED) {
            if (Player.keys[1]) return false;
            Player.keys[1] = true;
            Game_setMessage("PICKED UP A RED KEYCARD");
        } else if (kind === IT_KEY_YELLOW) {
            if (Player.keys[2]) return false;
            Player.keys[2] = true;
            Game_setMessage("PICKED UP A YELLOW KEYCARD");
        } else if (kind === IT_W_SHOTGUN) {
            PlayerGiveWeapon(WEAPON_SHOTGUN, AMMO_SHELLS, 8);
        } else if (kind === IT_W_CHAINGUN) {
            PlayerGiveWeapon(WEAPON_CHAINGUN, AMMO_BULLETS, 30);
        } else if (kind === IT_W_ROCKET) {
            PlayerGiveWeapon(WEAPON_ROCKET, AMMO_ROCKETS, 2);
        } else if (kind === IT_W_PLASMA) {
            PlayerGiveWeapon(WEAPON_PLASMA, AMMO_CELLS, 40);
        } else if (kind === IT_EXIT) {
            Game_endLevel(true);
            return true;
        } else {
            return false;
        }

        if (a >= 0) {
            if (Player.ammo[a] >= AMMO_MAX[a]) return false;
            Player.ammo[a] += amt;
            if (Player.ammo[a] > AMMO_MAX[a]) Player.ammo[a] = AMMO_MAX[a];
        }

        Player.items++;
        Play_sound(SND_ITEM);
        return true;
    }
