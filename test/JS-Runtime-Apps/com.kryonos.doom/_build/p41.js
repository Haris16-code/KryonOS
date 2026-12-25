
    // =========================================================================
    // 50. GAME STATE MACHINE
    // =========================================================================
    var ST_TITLE = 0, ST_SKILL = 1, ST_LEVELS = 2, ST_OPTIONS = 3, ST_SCORES = 4;
    var ST_PLAY = 5, ST_PAUSE = 6, ST_OPTS_PAUSE = 7, ST_MAP = 8;
    var ST_DYING = 9, ST_INTERMISSION = 10, ST_VICTORY = 11, ST_DEAD = 12;
    var ST_QUIT = 99;

    var Game_state = ST_TITLE;
    var Game_returnState = ST_TITLE;
    var Game_score = 0;
    var Game_introTimer = 0;
    var Game_dyingTimer = 0;
    var Game_runActive = false;
    var running = true;

    function Game_startLevel(index, freshRun) {
        if (World.loaded) World_free();
        World_init(index, Save.data.skill);
        buildLevelTextures(LEVELS[index]);
        buildLevelMonsters(LEVELS[index]);

        Entities_clear();
        var i;
        for (i = 0; i < World.monsterSpawns.length; i++) {
            var ms = World.monsterSpawns[i];
            spawnMonster(ms[2], ms[0], ms[1], Save.data.skill);
        }
        for (i = 0; i < World.itemSpawns.length; i++) {
            var is = World.itemSpawns[i];
            spawnItem(is[2], is[0], is[1]);
        }

        if (freshRun) {
            Player_reset(World.startX, World.startY, World.startAngle);
        } else {
            Player.x = World.startX;
            Player.y = World.startY;
            Player.angle = World.startAngle;
            Player_carryOver();
        }

        Automap_init();
        Renderer_setup();
        LevelMesh.build();
        Game_introTimer = 2.2;
        Game_dyingTimer = 0;
        Hud.message = "";
        Hud.messageTimer = 0;
        viewFlashRed = 0;
        viewFlashYellow = 0;
        sbDirty = true;
        ctrlDirty = true;
        Game_state = ST_PLAY;
    }

    // Called from Player_pickup / the exit switch.
    function Game_endLevel(completed) {
        if (Game_state !== ST_PLAY) return;
        if (!completed) return;

        Save.data.totalKills += Player.kills;
        if (Player.kills > Save.data.maxKills[World.levelIndex]) {
            Save.data.maxKills[World.levelIndex] = Player.kills;
        }
        if (Player.items > Save.data.maxItems[World.levelIndex]) {
            Save.data.maxItems[World.levelIndex] = Player.items;
        }
        var t = Math.round(Player.levelTime);
        if (Save.data.bestTime[World.levelIndex] === 0 ||
            t < Save.data.bestTime[World.levelIndex]) {
            Save.data.bestTime[World.levelIndex] = t;
        }
        if (World.levelIndex + 1 > Save.data.unlockedLevel &&
            World.levelIndex + 1 < NUM_LEVELS) {
            Save.data.unlockedLevel = World.levelIndex + 1;
        }
        Game_score += Player.kills * 10 + Player.secrets * 100 + Player.items * 5;
        Save.save();

        Play_sound(SND_EXIT);
        Game_state = (World.levelIndex >= NUM_LEVELS - 1) ? ST_VICTORY : ST_INTERMISSION;
    }

    function Game_onMonsterKilled(idx) {
        Player.kills++;
        Game_score += MON_SCORE[E_MON[idx]];
        Hud.rampageKills++;
        if (Hud.rampageKills >= 3) {
            Hud.rampageTimer = 3.0;
            Hud.rampageKills = 0;
        }
    }

    function Game_onPlayerDied() {
        Game_dyingTimer = 1.4;
        Save.data.totalDeaths++;
        Save.save();
        Game_state = ST_DYING;
    }

    function Game_foundSecret() {
        Player.secrets++;
        Save.data.secretsFound++;
        Save.save();
        Game_setMessage("A SECRET IS REVEALED!");
        Play_sound(SND_SECRET);
    }

    function Game_flashPickup() {
        viewFlashYellow = 0.18;
    }
