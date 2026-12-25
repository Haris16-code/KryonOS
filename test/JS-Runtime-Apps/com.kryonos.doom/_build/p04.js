
    // =========================================================================
    //  6. CONFIGURATION / PERSISTENT SETTINGS
    // =========================================================================
    var CFG = {
        renderScale: 2,        // 1 = full 240x208, 2 = half res (fast), 3 = 1/3
        sfx: true,
        sensitivity: 1.0,
        screenShake: true,
        showFps: false
    };

    var Save = {
        data: {
            skill: 2,                 // last chosen skill level (0..4)
            unlockedLevel: 1,         // highest level available (starts at level 1)
            maxKills: [0, 0, 0],
            maxItems: [0, 0, 0],
            bestTime: [0, 0, 0],
            secretsFound: 0,
            totalKills: 0,
            totalDeaths: 0,
            gamesPlayed: 0,
            cfg: null
        },
        load: function () {
            try {
                if (typeof FS === "undefined" || !FS.exists) return;
                if (!FS.exists(SAVE_FILE)) return;
                var raw = FS.readTextFile(SAVE_FILE);
                if (!raw) return;
                var o = JSON.parse(raw);
                if (!o) return;
                if (o.skill !== undefined) this.data.skill = o.skill;
                if (o.unlockedLevel !== undefined) this.data.unlockedLevel = o.unlockedLevel;
                if (o.maxKills) this.data.maxKills = o.maxKills;
                if (o.maxItems) this.data.maxItems = o.maxItems;
                if (o.bestTime) this.data.bestTime = o.bestTime;
                if (o.secretsFound !== undefined) this.data.secretsFound = o.secretsFound;
                if (o.totalKills !== undefined) this.data.totalKills = o.totalKills;
                if (o.totalDeaths !== undefined) this.data.totalDeaths = o.totalDeaths;
                if (o.gamesPlayed !== undefined) this.data.gamesPlayed = o.gamesPlayed;
                if (o.cfg) {
                    if (o.cfg.sfx !== undefined) CFG.sfx = o.cfg.sfx;
                    if (o.cfg.renderScale !== undefined) CFG.renderScale = o.cfg.renderScale;
                    if (o.cfg.sensitivity !== undefined) CFG.sensitivity = o.cfg.sensitivity;
                    if (o.cfg.screenShake !== undefined) CFG.screenShake = o.cfg.screenShake;
                    if (o.cfg.showFps !== undefined) CFG.showFps = o.cfg.showFps;
                }
            } catch (e) { }
        },
        save: function () {
            try {
                if (typeof FS === "undefined" || !FS.writeTextFile) return;
                this.data.cfg = {
                    sfx: CFG.sfx,
                    renderScale: CFG.renderScale,
                    sensitivity: CFG.sensitivity,
                    screenShake: CFG.screenShake,
                    showFps: CFG.showFps
                };
                FS.writeTextFile(SAVE_FILE, JSON.stringify(this.data));
            } catch (e) { }
        }
    };
