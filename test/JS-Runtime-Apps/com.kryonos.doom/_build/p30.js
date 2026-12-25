
    // =========================================================================
    // 32. SOUND  (PWM piezo buzzer driven through the Tone module)
    // =========================================================================
    var _sysMillis = (typeof System !== "undefined" && System.millis) ? System.millis : Date.now;
    function nowMs() {
        return _sysMillis();
    }

    var SND_PISTOL = 0, SND_SHOTGUN = 1, SND_CHAINGUN = 2, SND_ROCKET = 3;
    var SND_PLASMA = 4, SND_ROCKET_HIT = 5, SND_IMPACT = 6, SND_MELEE = 7;
    var SND_IMP_THROW = 8, SND_BARON = 9, SND_MONSTER_DIE = 10, SND_PAIN = 11;
    var SND_PLAYER_DIE = 12, SND_ITEM = 13, SND_WEAPON_UP = 14, SND_DOOR = 15;
    var SND_LOCKED = 16, SND_EXIT = 17, SND_SWITCH = 18, SND_SECRET = 19;
    var SND_MENU = 20, SND_NOAMMO = 21, SND_HURT_ARMOR = 22;

    //            frequency Hz, duration ms
    var SOUND_TABLE = [
        [1900, 28],    // pistol
        [820, 70],     // shotgun
        [1450, 20],    // chaingun
        [430, 90],     // rocket launch
        [2500, 32],    // plasma
        [170, 130],    // rocket explosion
        [1250, 16],    // bullet impact
        [310, 45],     // melee
        [720, 60],     // imp fireball throw
        [250, 95],     // baron
        [175, 170],    // monster death
        [610, 70],     // player pain
        [140, 280],    // player death
        [2700, 22],    // item pickup
        [3300, 45],    // new weapon
        [520, 120],    // door slides
        [215, 70],     // door locked
        [880, 220],    // level exit
        [1650, 22],    // switch
        [3700, 65],    // secret found
        [1150, 14],    // menu click
        [300, 18],     // out of ammo
        [450, 40]      // armour hit
    ];

    var Sound = {
        ready: false,
        useSpeaker: false,
        last: 0,
        freq: 0,
        until: 0,

        init: function () {
            // Modern KryonOS API 3 Speaker (I2S DMA on Core 0)
            if (typeof Speaker !== "undefined" && (Speaker.playTone || Speaker.tone)) {
                this.useSpeaker = true;
                this.ready = true;
                try { if (Speaker.setVolume) Speaker.setVolume(85); } catch (e0) {}
                return;
            }
            // Fallback to legacy Tone module
            if (typeof Tone === "undefined" || !Tone.begin) return;
            try { Tone.begin(BUZZER_PIN); this.ready = true; } catch (e) { this.ready = false; }
        },
        play: function (freq, ms) {
            if (!CFG.sfx || !this.ready) return;
            var t = nowMs();
            if (t - this.last < 18) return;               // rate limit tone spam
            this.last = t;
            if (this.useSpeaker && typeof Speaker !== "undefined") {
                try {
                    if (Speaker.playTone) Speaker.playTone(freq, ms, 80);
                    else if (Speaker.tone) Speaker.tone(freq, ms);
                    return;
                } catch (e1) {}
            }
            try {
                if (Tone.play) Tone.play(freq, ms);
                else if (Tone.tone) Tone.tone(freq, ms);
                else if (Tone.beep) Tone.beep(freq, ms);
            } catch (e) { }
        },
        stop: function () {
            if (!this.ready) return;
            if (this.useSpeaker && typeof Speaker !== "undefined") {
                try { if (Speaker.stop) Speaker.stop(); } catch (e0) {}
                return;
            }
            try {
                if (Tone.stop) Tone.stop();
                else if (Tone.noTone) Tone.noTone();
            } catch (e) { }
        }
    };

    function Play_sound(id) {
        var s = SOUND_TABLE[id];
        if (!s) return;
        Sound.play(s[0], s[1]);
    }
