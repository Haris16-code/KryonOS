// =============================================================================
//  KRYONOS DOOM  -  "The Ultimate Doom Clone"
//  Target Engine : KryonOS JS Runtime v2.0.0  (API Level 2, Duktape ES5.1)
//  Target Device : ESP32 / ESP32-S3 + 240x320 ILI9341 TFT + resistive touch
// -----------------------------------------------------------------------------
//  ENGINE
//    * Classic DDA raycasting 3D renderer with 32x32 procedural RGB565 textures
//    * Per column depth buffer driving a billboard sprite rasteriser
//    * Sliding doors, keycard locked doors, secret doors, exit switches
//    * Distance shading table + gradient floor/ceiling (Doom mood lighting)
//    * Kryon3D / Sprite double buffering  ->  tear free, flicker free output
//  GAME
//    * 5 weapons  : Pistol, Shotgun, Chaingun, Rocket Launcher, Plasma Rifle
//    * 6 monsters : Zombieman, Shotgun Guy, Imp, Demon, Cacodemon, Baron
//    * Real AI    : sight/hearing, chase, ranged + melee attacks, pain stun,
//                   death, corpses, and monster infighting
//    * Items      : health, armour, berserk, soulsphere, 4 ammo types,
//                   3 keycards and 4 weapon pickups
//    * Doom status bar : animated face, HEALTH/ARMOUR/AMMO panels, weapon
//                   slot rack, keycard indicator and an on-screen control deck
//    * Automap, intermission scoreboard, 5 skill levels, 3 hand built levels
//    * PWM piezo sound effects + FS persistent save file
// =============================================================================

(function () {
    "use strict";

    // =========================================================================
    //  1. DISPLAY, TUNING & BUILD CONSTANTS
    // =========================================================================
    var SCREEN_W = (typeof System !== "undefined" && System.screenWidth) ? System.screenWidth() : 240;
    var SCREEN_H = (typeof System !== "undefined" && System.screenHeight) ? System.screenHeight() : 320;
    var IS_LANDSCAPE = (SCREEN_W > SCREEN_H);
    var VIEW_W   = SCREEN_W;                  // Full screen 3D viewport width
    var STATUS_H = IS_LANDSCAPE ? 34 : 100;   // Dynamic status bar height (34 on T-Deck, 100 on Portrait)
    var VIEW_H   = SCREEN_H - STATUS_H;       // 206px on T-Deck Plus, 220px on Portrait

    var BUZZER_PIN = 19;                      // piezo buzzer / speaker pin
    var SAVE_FILE  = "/local/doom_save.json";

    var MAX_ENTITY = 48;                      // monsters + items alive at once
    var MAX_BULLET = 24;                      // simultaneous projectiles
    var MAX_PUFF   = 16;                      // bullet puff particles
    var MAX_BLOOD  = 12;                      // blood splat particles

    var TEX_W = 32;                           // wall texture size (power of 2)
    var TEX_H = 32;
    var TEX_MASK_X = TEX_W - 1;
    var TEX_MASK_Y = TEX_H - 1;

    var SHADES = 32;                          // distance shading bands

    var FOV_PLANE = IS_LANDSCAPE ? 1.05 : 0.95; // Wide FOV for 320px landscape, crisp for portrait

    var DOOM_FPS = 65;                        // High-speed 60+ FPS variable ticrate

    // =========================================================================
    //  2. 16-BIT RGB565 COLOUR PALETTE  (Doom flavoured ramps)
    // =========================================================================
    //  Palette entries are exposed to the renderer as indices (0..31). Every
    //  texture and sprite is one byte per texel which keeps the JS heap tiny.
    // -------------------------------------------------------------------------
    var PAL_RGB = [
        0, 0, 0,            // 0  black
        16, 16, 16,         // 1  near black
        48, 48, 48,         // 2  dark grey
        80, 80, 80,         // 3  mid grey
        128, 128, 128,      // 4  light grey
        176, 176, 176,      // 5  silver
        216, 216, 216,      // 6  off white
        255, 255, 255,      // 7  white
        24, 12, 0,          // 8  dark brown
        56, 28, 0,          // 9  brown
        96, 48, 0,          // 10 leather
        136, 76, 16,        // 11 tan
        176, 108, 24,       // 12 orange
        216, 144, 40,       // 13 gold
        248, 184, 72,       // 14 light gold
        255, 224, 144,      // 15 cream
        8, 8, 40,           // 16 dark navy
        16, 16, 88,         // 17 navy
        24, 32, 144,        // 18 blue
        48, 64, 208,        // 19 light blue
        96, 128, 248,       // 20 sky blue
        8, 32, 8,           // 21 dark green
        16, 72, 16,         // 22 green
        48, 120, 32,        // 23 grass
        104, 176, 64,       // 24 light green
        48, 0, 0,           // 25 dark red
        104, 0, 0,          // 26 maroon
        176, 0, 0,          // 27 red
        240, 24, 24,        // 28 bright red
        255, 112, 112,      // 29 pink
        88, 0, 88,          // 30 purple
        152, 48, 152        // 31 violet
    ];

    // Named palette indices used by every texture / sprite painter below
    var C_BLACK = 0,  C_INK = 1,   C_DKGRAY = 2, C_GRAY = 3,  C_LTGRAY = 4;
    var C_SILVER = 5, C_OFFWH = 6, C_WHITE = 7,  C_DKBROWN = 8, C_BROWN = 9;
    var C_LEATHER = 10, C_TAN = 11, C_ORANGE = 12, C_GOLD = 13, C_LTGOLD = 14;
    var C_CREAM = 15, C_DKNAVY = 16, C_NAVY = 17, C_BLUE = 18, C_LTBLUE = 19;
    var C_SKY = 20, C_DKGREEN = 21, C_GREEN = 22, C_GRASS = 23, C_LTGREEN = 24;
    var C_DKRED = 25, C_MAROON = 26, C_RED = 27, C_BRIGHTRED = 28, C_PINK = 29;
    var C_PURPLE = 30, C_VIOLET = 31;

    var PAL = new Uint16Array(32);            // palette -> RGB565
    var SHADE = new Uint16Array(SHADES * 32); // [distance band][palette index]

