
    // =========================================================================
    // 33. PLAYER STATE
    // =========================================================================
    var PLAYER_RADIUS = 0.28;
    var PLAYER_EYE = 0.5;

    var Player = {
        x: 2.5, y: 2.5, z: 0, angle: 0,
        health: 100, armour: 0,
        weapon: 1,
        hasWeapon: [],
        ammo: [50, 0, 0, 0],
        keys: [false, false, false],
        berserk: 0,
        dead: false,

        radius: PLAYER_RADIUS,
        moveSpeed: 3.05,
        strafeScale: 0.78,

        bobPhase: 0,
        bobSin: 0,
        bobCos: 0,

        kickX: 0, kickY: 0,
        muzzleTimer: 0,
        fireCooldown: 0,

        shakeAngle: 0, shakeY: 0, shakeTime: 0, shakeMag: 0,

        kills: 0, items: 0, secrets: 0, levelTime: 0
    };

    function Player_reset(px, py, angle) {
        Player.x = px; Player.y = py; Player.z = 0; Player.angle = angle;
        Player.health = 100;
        Player.armour = 0;
        Player.weapon = WEAPON_PISTOL;
        Player.hasWeapon = [];
        Player.hasWeapon[WEAPON_FIST] = true;
        Player.hasWeapon[WEAPON_PISTOL] = true;
        Player.ammo = [50, 0, 0, 0];
        Player.keys = [false, false, false];
        Player.berserk = 0;
        Player.dead = false;
        Player.kickX = 0; Player.kickY = 0;
        Player.muzzleTimer = 0; Player.fireCooldown = 0;
        Player.shakeAngle = 0; Player.shakeY = 0; Player.shakeTime = 0;
        Player.bobPhase = 0; Player.bobSin = 0; Player.bobCos = 0;
        Player.kills = 0; Player.items = 0; Player.secrets = 0;
        Player.levelTime = 0;
    }

    // Between levels - keep the loadout, clear the transient state.
    function Player_carryOver() {
        Player.kickX = 0; Player.kickY = 0;
        Player.muzzleTimer = 0; Player.fireCooldown = 0;
        Player.shakeAngle = 0; Player.shakeY = 0; Player.shakeTime = 0;
        Player.keys = [false, false, false];
        Player.levelTime = 0;
        if (Player.health < 50) Player.health = 50;      // small mercy
    }

    function Shake(mag) {
        if (!CFG.screenShake) return;
        Player.shakeMag = mag;
        Player.shakeTime = 0.28;
    }

    function updateShake(dt) {
        if (Player.shakeTime <= 0) return;
        Player.shakeTime -= dt;
        if (Player.shakeTime <= 0) {
            Player.shakeTime = 0;
            Player.shakeAngle = 0;
            Player.shakeY = 0;
        } else {
            var f = Player.shakeTime / 0.28;
            Player.shakeY = (FM.random() * 2 - 1) * Player.shakeMag * f;
            Player.shakeAngle = (FM.random() * 2 - 1) * Player.shakeMag * 0.006 * f;
        }
    }

    // -------------------------------------------------------------------------
    //  Apply damage to the marine.
    // -------------------------------------------------------------------------
    function Player_damage(amount) {
        if (Player.dead) return;
        amount = Math.round(amount * SKILL_DAMAGE[World.skill]);
        if (amount < 1) amount = 1;

        if (Player.armour > 0) {
            var absorbed = Math.ceil(amount / 3);
            if (absorbed > Player.armour) absorbed = Player.armour;
            Player.armour -= absorbed;
            amount -= absorbed;
            Play_sound(SND_HURT_ARMOR);
        }
        Player.health -= amount;
        viewFlashRed = 1;

        if (Player.health <= 0) {
            Player.health = 0;
            Player.dead = true;
            Shake(6);
            Play_sound(SND_PLAYER_DIE);
            Game_onPlayerDied();
        } else {
            Play_sound(SND_PAIN);
            Shake(3);
        }
    }
