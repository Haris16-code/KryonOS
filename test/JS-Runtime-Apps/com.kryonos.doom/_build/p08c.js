
    // -------------------------------------------------------------------------
    //  Build only the textures a level needs. Unused textures are released so
    //  that the peak heap stays low on every level.
    // -------------------------------------------------------------------------
    function buildTextures(used) {
        var i;
        for (i = 1; i < NUM_TEXTURES; i++) {
            if (!used[i]) { TEX[i] = null; continue; }
            if (TEX[i]) continue;
            FM.seed = 7919 * i + 13;             // deterministic per texture
            if (i === T_STONE) TEX[i] = texStone();
            else if (i === T_STONE_D) TEX[i] = texStoneDark();
            else if (i === T_MARBLE) TEX[i] = texMarble();
            else if (i === T_METAL) TEX[i] = texMetal();
            else if (i === T_TECH) TEX[i] = texTech();
            else if (i === T_RUST) TEX[i] = texRust();
            else if (i === T_WOOD) TEX[i] = texWood();
            else if (i === T_SUPPORT) TEX[i] = texSupport();
            else if (i === T_COMP) TEX[i] = texComp();
            else if (i === T_LAMP) TEX[i] = texLamp();
            else if (i === T_BLOOD) TEX[i] = texBlood();
            else if (i === T_SKULL) TEX[i] = texSkull();
            else if (i === T_HAZARD) TEX[i] = texHazard();
            else if (i === T_GRATE) TEX[i] = texGrate();
            else if (i === T_BRICK) TEX[i] = texBrick();
            else if (i === T_MOSS) TEX[i] = texMoss();
            else if (i === T_SLIME) TEX[i] = texSlime();
            else if (i === T_GORE) TEX[i] = texGore();
            else if (i === T_EXIT) TEX[i] = texExitWall();
            else if (i === T_SECRET) TEX[i] = texSecret();
            else if (i === T_BONE) TEX[i] = texBone();
            else if (i === T_FLESH) TEX[i] = texGore();
            else if (i === T_DOOR) TEX[i] = texDoor(C_LTGRAY);
            else if (i === T_DOOR_B) TEX[i] = texDoor(C_BLUE);
            else if (i === T_DOOR_R) TEX[i] = texDoor(C_RED);
            else if (i === T_DOOR_Y) TEX[i] = texDoor(C_LTGOLD);
        }
        TEX_GLOW[T_LAMP] = 1;
        TEX_GLOW[T_EXIT] = 1;
    }

    // Work out which wall textures the level references and build only those.
    function buildLevelTextures(def) {
        var used = new Uint8Array(NUM_TEXTURES);
        var a;
        used[T_STONE_D] = 1;                     // default rock texture
        for (a = 0; a < def.areas.length; a++) {
            used[def.areas[a][4]] = 1;
            if (def.areas[a][4] === T_SECRET) used[T_SECRET] = 1;
        }
        for (a = 0; a < def.doors.length; a++) {
            used[doorTexture(def.doors[a][2])] = 1;
        }
        buildTextures(used);
    }
