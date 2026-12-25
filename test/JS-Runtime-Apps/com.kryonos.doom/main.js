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



    // 16-bit RGB565 packing (prefers the native kernel helper when present)
    function packColor(r, g, b) {
        if (r < 0) r = 0; else if (r > 255) r = 255;
        if (g < 0) g = 0; else if (g > 255) g = 255;
        if (b < 0) b = 0; else if (b > 255) b = 255;
        if (typeof System !== "undefined" && System.color) {
            try { return System.color(r, g, b); } catch (e) { }
        }
        return ((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3);
    }

    // Pre-compute the palette plus the full distance shading pyramid.
    function buildPaletteTables() {
        var p, s, q, f;
        for (p = 0; p < 32; p++) {
            PAL[p] = packColor(PAL_RGB[p * 3], PAL_RGB[p * 3 + 1], PAL_RGB[p * 3 + 2]);
        }
        for (s = 0; s < SHADES; s++) {
            f = 1.0 - (s / (SHADES - 1)) * 0.84;
            for (q = 0; q < 32; q++) {
                SHADE[s * 32 + q] = packColor(
                    PAL_RGB[q * 3] * f,
                    PAL_RGB[q * 3 + 1] * f,
                    PAL_RGB[q * 3 + 2] * f
                );
            }
        }
    }
    buildPaletteTables();

    // Translate a world distance into a shading band offset (x32 stride).
    function shadeBand(dist) {
        var s = (dist * 2.6) | 0;
        if (s < 0) s = 0; else if (s >= SHADES) s = SHADES - 1;
        return s * 32;
    }

    // Direct RGB565 shortcuts used by the HUD, menus and automap
    var COL_BLACK   = PAL[C_BLACK];
    var COL_WHITE   = PAL[C_WHITE];
    var COL_GRAY    = PAL[C_GRAY];
    var COL_LTGRAY  = PAL[C_LTGRAY];
    var COL_DKGRAY  = PAL[C_DKGRAY];
    var COL_INK     = PAL[C_INK];
    var COL_RED     = PAL[C_RED];
    var COL_BRED    = PAL[C_BRIGHTRED];
    var COL_GREEN   = PAL[C_GREEN];
    var COL_LTGREEN = PAL[C_LTGREEN];
    var COL_YELLOW  = PAL[C_LTGOLD];
    var COL_GOLD    = PAL[C_GOLD];
    var COL_ORANGE  = PAL[C_ORANGE];
    var COL_BLUE    = PAL[C_BLUE];
    var COL_LTBLUE  = PAL[C_LTBLUE];
    var COL_NAVY    = PAL[C_NAVY];
    var COL_BROWN   = PAL[C_BROWN];
    var COL_DKBROWN = PAL[C_DKBROWN];
    var COL_TAN     = PAL[C_TAN];
    var COL_PURPLE  = PAL[C_PURPLE];
    var COL_CREAM   = PAL[C_CREAM];
    var COL_MAROON  = PAL[C_MAROON];

    // =========================================================================
    //  3. FAST MATH BRIDGE  (hardware FPU bound at boot, zero typeof checks)
    // =========================================================================
    var TWO_PI = 6.283185307179586;
    var _hasFM = (typeof FastMath !== "undefined" && FastMath !== null);
    var _fmSin   = (_hasFM && FastMath.sin) ? FastMath.sin : Math.sin;
    var _fmCos   = (_hasFM && FastMath.cos) ? FastMath.cos : Math.cos;
    var _fmSqrt  = (_hasFM && FastMath.sqrt) ? FastMath.sqrt : Math.sqrt;
    var _fmHypot = (_hasFM && FastMath.hypot) ? FastMath.hypot : function (a, b) { return Math.sqrt(a * a + b * b); };
    var _fmLerp  = (_hasFM && FastMath.lerp) ? FastMath.lerp : function (a, b, t) { return a + (b - a) * t; };
    var _fmRand  = (_hasFM && FastMath.random) ? FastMath.random : Math.random;
    var _fmRandR = (_hasFM && FastMath.randomRange) ? FastMath.randomRange : function (lo, hi) { return lo + Math.random() * (hi - lo); };

    var FM = {
        sin: _fmSin,
        cos: _fmCos,
        sqrt: function (v) { return v <= 0 ? 0 : _fmSqrt(v); },
        hypot: _fmHypot,
        atan2: Math.atan2,
        floor: Math.floor,
        abs: function (v) { return v < 0 ? -v : v; },
        min: function (a, b) { return a < b ? a : b; },
        max: function (a, b) { return a > b ? a : b; },
        clamp: function (v, lo, hi) {
            if (v < lo) return lo;
            if (v > hi) return hi;
            return v;
        },
        lerp: _fmLerp,
        random: _fmRand,
        randomRange: _fmRandR,
        randInt: function (lo, hi) {          // inclusive integer range
            return lo + ((this.random() * (hi - lo + 1)) | 0);
        },
        // Deterministic Lehmer PRNG - texture noise is identical every boot.
        seed: 20260929,
        nextNoise: function () {
            this.seed = (this.seed * 48271) % 2147483647;
            return this.seed / 2147483647;
        },
        noise: function (n) { return (this.nextNoise() * n) | 0; }
    };

    function dist2d(ax, ay, bx, by) {
        var dx = ax - bx, dy = ay - by;
        return FM.hypot(dx, dy);
    }

    function normalizeAngle(a) {
        while (a < 0) a += TWO_PI;
        while (a >= TWO_PI) a -= TWO_PI;
        return a;
    }


    // =========================================================================
    //  4. ON-SCREEN TEXT & PANEL HELPERS (hardware pixel font)
    //     font 1 = 6x8 px, font 2 = 10x14 px, font 4 = 16x24 px
    // =========================================================================
    function strWidth(text, font) {
        var cw = (font === 1) ? 6 : (font === 2) ? 10 : 16;
        return text.length * cw;
    }

    function drawText(text, x, y, col, font, bg) {
        if (bg === undefined || bg === null) System.setTextColor(col);
        else System.setTextColor(col, bg);
        System.drawString(text, x, y, font || 2);
    }

    // Draw a string horizontally centred around cx.
    function drawTextC(text, cx, y, col, font, bg) {
        var f = font || 2;
        drawText(text, cx - (strWidth(text, f) >> 1), y, col, f, bg);
    }

    // Zero padded number helper ("7" -> "007")
    function pad(num, len) {
        var s = "" + num;
        while (s.length < len) s = "0" + s;
        return s;
    }

    function pointInRect(px, py, x, y, w, h) {
        return (px >= x && px < x + w && py >= y && py < y + h);
    }

    // Doom style bevelled panel: dark body, light top/left, dark bottom/right.
    function bevelPanel(x, y, w, h, body, light, dark) {
        System.fillRect(x, y, w, h, body);
        System.drawFastHLine(x, y, w, light);
        System.drawFastVLine(x, y, h, light);
        System.drawFastHLine(x, y + h - 1, w, dark);
        System.drawFastVLine(x + w - 1, y, h, dark);
    }


    // =========================================================================
    //  5. HARDWARE 3D DISPLAY & PSRAM DOUBLE BUFFER PIPELINE
    // -------------------------------------------------------------------------
    //  KryonOS API 3 Native 3D Engine:
    //     MODE_FULL   Kryon3D full buffer (16-bit RGB565 in 8MB PSRAM)
    //     MODE_VIEW   Kryon3D viewport only buffer
    //  NOTE: Kryon3D hardware support is mandatory for this high-performance build.
    // =========================================================================
    var MODE_DIRECT = 0, MODE_VIEW = 1, MODE_FULL = 2;

    var DISPLAY_MODE = MODE_DIRECT;
    var directToGlass = false;
    var G3D = (typeof Kryon3D !== "undefined") ? Kryon3D :
              ((typeof System !== "undefined" && System.graphics3d) ? System.graphics3d : null);

    function Display_init() {
        var ok = false;

        // Verify native hardware 3D engine presence
        if (!G3D || !G3D.begin) {
            if (typeof System !== "undefined" && System.fillScreen) {
                System.fillScreen(PAL[C_BLACK]);
                System.setTextColor(PAL[C_BRIGHTRED], PAL[C_BLACK]);
                System.drawString("FATAL: Kryon3D Required", 10, 80, 2);
                System.setTextColor(PAL[C_WHITE], PAL[C_BLACK]);
                System.drawString("This game requires native Kryon3D", 10, 110, 1);
                System.drawString("engine support in KryonOS firmware.", 10, 125, 1);
                while (true) { System.delay(200); }
            }
            throw new Error("Kryon3D Hardware Engine Required");
        }

        // Allocate 16-bit RGB565 full frame buffer in 8MB PSRAM (~153.6 KB)
        try { ok = (G3D.begin(SCREEN_W, SCREEN_H, 16) === true); } catch (e) { ok = false; }
        if (ok) {
            DISPLAY_MODE = MODE_FULL;
        } else {
            // Viewport fallback if contiguous allocation is constrained
            try { ok = (G3D.begin(SCREEN_W, VIEW_H, 16) === true); } catch (e2) { ok = false; }
            if (ok) DISPLAY_MODE = MODE_VIEW;
        }

        if (!ok) {
            if (typeof System !== "undefined" && System.fillScreen) {
                System.fillScreen(PAL[C_BLACK]);
                System.setTextColor(PAL[C_BRIGHTRED], PAL[C_BLACK]);
                System.drawString("PSRAM ALLOC FAILED", 10, 80, 2);
                System.setTextColor(PAL[C_WHITE], PAL[C_BLACK]);
                System.drawString("Could not allocate 3D double buffer.", 10, 110, 1);
                while (true) { System.delay(200); }
            }
            throw new Error("Failed to allocate Kryon3D PSRAM double buffer");
        }

        try {
            if (G3D.setViewport) G3D.setViewport(0, 0, SCREEN_W, VIEW_H);
            if (G3D.setLight) G3D.setLight(0.5, 1.0, -0.7, 0.35, 0.65);
            if (G3D.setFog) G3D.setFog(true, PAL[C_INK], 6.0, 18.0);
            if (G3D.directDraw) G3D.directDraw(false);
        } catch (e4) { }
        directToGlass = false;
    }

    // Flush the viewport buffer, then paint the HUD straight onto the glass.
    function Display_beginHud() {
        if (DISPLAY_MODE === MODE_VIEW) {
            try { G3D.render(0, 0); } catch (e) { }
            try { G3D.directDraw(true); } catch (e2) { }
            directToGlass = true;
        }
    }

    // Move back into the off screen buffer for the next frame.
    var hudPushedThisFrame = true;

    function Display_beginFrame() {
        hudPushedThisFrame = false;
        if (DISPLAY_MODE === MODE_VIEW) {
            try { G3D.directDraw(false); } catch (e) { }
            directToGlass = false;
        }
    }

    // Push a completed frame to the panel in a single DMA burst (zero tear, zero flicker).
    function Display_present() {
        if (DISPLAY_MODE === MODE_FULL) {
            var inPlay = (World.loaded && Game_state === ST_PLAY);
            try {
                if (inPlay && !hudPushedThisFrame) {
                    G3D.render(0, 0, VIEW_H);
                } else {
                    G3D.render(0, 0);
                }
            } catch (e) { }
        }
    }

    function Display_close() {
        if ((DISPLAY_MODE === MODE_FULL || DISPLAY_MODE === MODE_VIEW) && G3D && G3D.end) {
            try { G3D.end(); } catch (e) { }
        }
        DISPLAY_MODE = MODE_DIRECT;
        directToGlass = false;
    }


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


    // =========================================================================
    //  7. TOUCH INPUT MANAGER (single point resistive panel)
    // -------------------------------------------------------------------------
    //   Left half of the 3D viewport  = virtual movement stick (appears on tap)
    //   Right half of the 3D viewport = swipe to look around, quick tap fires
    //   Status bar control deck       = FIRE / USE / WPN / MAP / MENU buttons
    //   NOTE: the OS reserves the top-right 40x200 corner as a force-close
    //         gesture, so no game control is ever placed there.
    // =========================================================================
    var TOUCH_STICK_MAX = 42;

    var Touch = {
        down: false,
        px: 0, py: 0, ox: 0, oy: 0, lx: 0, ly: 0,
        age: 0,
        moved: false,
        zone: 0,                 // 0 none, 1 move stick, 2 look / fire
        moveFwd: 0,
        moveSide: 0,
        turnDelta: 0,
        tapFire: false,
        tapped: false,
        lastTapMs: 0,

        update: function (dtMs) {
            this.turnDelta = 0;
            this.tapFire = false;
            this.tapped = false;

            var t = null;
            try { t = System.getTouch(); } catch (e) { t = null; }

            if (!t || typeof t.touched === "undefined") {
                this.down = false;
                this.moveFwd = 0;
                this.moveSide = 0;
                return;
            }

            var tx = t.x | 0, ty = t.y | 0;

            if (t.touched) {
                if (!this.down) {
                    this.down = true;
                    this.moved = false;
                    this.age = 0;
                    this.px = tx; this.py = ty;
                    this.ox = tx; this.oy = ty;
                    this.lx = tx; this.ly = ty;
                    if (ty < VIEW_H) this.zone = (tx < (VIEW_W >> 1)) ? 1 : 2;
                    else this.zone = 0;                 // status deck owns the rest
                } else {
                    this.age += dtMs;
                    if (FM.abs(tx - this.ox) > 7 || FM.abs(ty - this.oy) > 7) this.moved = true;
                    if (this.zone === 2) {
                        this.turnDelta += (tx - this.lx) * 0.0035 * CFG.sensitivity;
                    }
                }
                this.px = tx; this.py = ty;
                this.lx = tx; this.ly = ty;

                if (this.zone === 1) {
                    this.moveSide = FM.clamp((tx - this.ox) / TOUCH_STICK_MAX, -1, 1);
                    this.moveFwd  = FM.clamp(-(ty - this.oy) / TOUCH_STICK_MAX, -1, 1);
                } else {
                    this.moveFwd = 0; this.moveSide = 0;
                }
            } else {
                if (this.down) {
                    var now = nowMs();
                    if (this.zone === 2 && !this.moved && this.age < 320) this.tapFire = true;
                    // Debounce: reject noisy electrical releases < 25ms and rate limit taps to >= 180ms
                    if (!this.moved && this.age >= 25 && (now - this.lastTapMs >= 180)) {
                        this.tapped = true;
                        this.lastTapMs = now;
                    }
                }
                this.down = false;
                this.zone = 0;
                this.moveFwd = 0;
                this.moveSide = 0;
            }
        },

        // Consume a latched short tap (every menu screen uses this).
        consumeTap: function () {
            if (this.tapped) { this.tapped = false; return true; }
            return false;
        },

        clearLatches: function () {
            this.tapFire = false;
            this.tapped = false;
            this.turnDelta = 0;
            this.lastTapMs = nowMs();
        }
    };


    // =========================================================================
    //  8. PROCEDURAL WALL TEXTURES  (32x32, one palette byte per texel)
    // -------------------------------------------------------------------------
    //  Textures are generated once at boot from deterministic noise, so the
    //  JS heap only has to hold 1 KB per texture and no image files are needed.
    // =========================================================================
    var TEX_BYTES = TEX_W * TEX_H;

    function texNew() { return new Uint8Array(TEX_BYTES); }

    function tSet(t, x, y, c) { t[((y & TEX_MASK_Y) << 5) + (x & TEX_MASK_X)] = c; }
    function tGet(t, x, y) { return t[((y & TEX_MASK_Y) << 5) + (x & TEX_MASK_X)]; }

    function tFill(t, c) {
        for (var i = 0; i < TEX_BYTES; i++) t[i] = c;
    }
    function tRect(t, x0, y0, x1, y1, c) {
        var x, y;
        for (y = y0; y <= y1; y++) for (x = x0; x <= x1; x++) tSet(t, x, y, c);
    }
    function tHL(t, x0, x1, y, c) { var x; for (x = x0; x <= x1; x++) tSet(t, x, y, c); }
    function tVL(t, x, y0, y1, c) { var y; for (y = y0; y <= y1; y++) tSet(t, x, y, c); }

    function tSpeckle(t, c, n) {
        for (var i = 0; i < n; i++) tSet(t, FM.noise(TEX_W), FM.noise(TEX_H), c);
    }

    // Light top/left + dark bottom/right bevel, the classic Doom look.
    function tBevel(t, x0, y0, x1, y1, body, hi, lo) {
        tRect(t, x0, y0, x1, y1, body);
        tHL(t, x0, x1, y0, hi);
        tVL(t, x0, y0, y1, hi);
        tHL(t, x0, x1, y1, lo);
        tVL(t, x1, y0, y1, lo);
    }

    // 16 x 16 or 8 x 8 masonry blocks with mortar lines and per-brick shading.
    function tBrick(t, base, hi, lo, mortar, bw, bh) {
        var x, y, row, lx, ly, off, c, n;
        for (y = 0; y < TEX_H; y++) {
            row = (y / bh) | 0;
            off = (row & 1) ? (bw >> 1) : 0;
            for (x = 0; x < TEX_W; x++) {
                lx = (x + off) % bw;
                ly = y % bh;
                if (ly === 0 || lx === 0) {
                    c = mortar;
                } else {
                    n = FM.noise(6);
                    if (n === 0) c = hi;
                    else if (n === 1) c = lo;
                    else if (n === 2 && ly > bh - 3) c = lo;
                    else c = base;
                }
                tSet(t, x, y, c);
            }
        }
    }

    // Industrial metal panel with a rivet every 8 texels.
    function tMetalPanel(t, base, hi, lo, rivet, dark) {
        tFill(t, base);
        tSpeckle(t, lo, 90);
        tSpeckle(t, hi, 40);
        var x, y;
        for (y = 0; y < TEX_H; y += 8) {
            tHL(t, 0, TEX_W - 1, y, dark);
            tHL(t, 0, TEX_W - 1, y + 1, hi);
        }
        for (x = 0; x < TEX_W; x += 16) {
            tVL(t, x, 0, TEX_H - 1, lo);
            tVL(t, x + 1, 0, TEX_H - 1, hi);
            for (y = 4; y < TEX_H; y += 8) {
                tSet(t, x + 4, y, rivet);
                tSet(t, x + 5, y, lo);
            }
        }
    }

    function tVertPlanks(t, base, hi, lo, gap) {
        var x, y;
        tFill(t, base);
        for (y = 0; y < TEX_H; y++) {
            for (x = 0; x < TEX_W; x++) {
                var n = FM.noise(9);
                if (n === 0) tSet(t, x, y, hi);
                else if (n === 1) tSet(t, x, y, lo);
            }
        }
        for (x = 0; x < TEX_W; x += gap) {
            tVL(t, x, 0, TEX_H - 1, lo);
            tVL(t, x + 1, 0, TEX_H - 1, hi);
        }
    }

    function tHorizPlanks(t, base, hi, lo, gap) {
        var x, y;
        tFill(t, base);
        for (y = 0; y < TEX_H; y++) {
            for (x = 0; x < TEX_W; x++) {
                var n = FM.noise(9);
                if (n === 0) tSet(t, x, y, hi);
                else if (n === 1) tSet(t, x, y, lo);
            }
        }
        for (y = 0; y < TEX_H; y += gap) {
            tHL(t, 0, TEX_W - 1, y, lo);
            tHL(t, 0, TEX_W - 1, y + 1, hi);
        }
    }

    // Simple, deterministic noise field used for marble / organic walls.
    function tMarbleVeins(t, base, veinA, veinB) {
        var x, y, v;
        tFill(t, base);
        for (y = 0; y < TEX_H; y++) {
            for (x = 0; x < TEX_W; x++) {
                v = FM.noise(100);
                if (v < 14) tSet(t, x, y, veinA);
                else if (v < 22) tSet(t, x, y, veinB);
            }
        }
        // Flow two sinusoidal veins across the tile for a marble feel
        var i, px;
        for (i = 0; i < 2; i++) {
            for (y = 0; y < TEX_H; y++) {
                px = ((TEX_W >> 1) + Math.round(11 * Math.sin(y * 0.28 + i * 2.1)) + i * 7) | 0;
                tSet(t, px, y, veinB);
                tSet(t, px + 1, y, veinA);
            }
        }
    }


    // =========================================================================
    //  8. PROCEDURAL WALL TEXTURES  (32x32, one palette byte per texel)
    // -------------------------------------------------------------------------
    //  Textures are generated from deterministic noise so nothing has to be
    //  stored on disk. Each texture is a separate small allocation (1 KB) and
    //  only the textures a level actually uses stay resident, which keeps the
    //  ESP32 heap happy.
    // =========================================================================
    var TEX_W = 32;
    var TEX_H = 32;
    var TEX_BYTES = TEX_W * TEX_H;

    var T_STONE   = 1,  T_STONE_D = 2,  T_MARBLE  = 3,  T_METAL   = 4;
    var T_TECH    = 5,  T_RUST    = 6,  T_WOOD    = 7,  T_SUPPORT = 8;
    var T_COMP    = 9,  T_LAMP    = 10, T_BLOOD   = 11, T_SKULL   = 12;
    var T_HAZARD  = 13, T_GRATE   = 14, T_BRICK   = 15, T_MOSS    = 16;
    var T_SLIME   = 17, T_GORE    = 18, T_EXIT    = 19, T_SECRET  = 20;
    var T_BONE    = 21, T_FLESH   = 22;
    var T_DOOR    = 23, T_DOOR_B  = 24, T_DOOR_R  = 25, T_DOOR_Y  = 26;

    var NUM_TEXTURES = 27;
    var TEX = new Array(NUM_TEXTURES);           // TEX[id] = Uint8Array(1024)
    var TEX_GLOW = new Uint8Array(NUM_TEXTURES); // 1 = light emitting surface

    function texNew() { return new Uint8Array(TEX_BYTES); }

    function tSet(t, x, y, c) { t[((y & 31) << 5) + (x & 31)] = c; }
    function tGet(t, x, y) { return t[((y & 31) << 5) + (x & 31)]; }

    function tFill(t, c) { for (var i = 0; i < TEX_BYTES; i++) t[i] = c; }

    function tRect(t, x0, y0, x1, y1, c) {
        var x, y;
        for (y = y0; y <= y1; y++) for (x = x0; x <= x1; x++) tSet(t, x, y, c);
    }
    function tHL(t, x0, x1, y, c) { var x; for (x = x0; x <= x1; x++) tSet(t, x, y, c); }
    function tVL(t, x, y0, y1, c) { var y; for (y = y0; y <= y1; y++) tSet(t, x, y, c); }

    function tSpeckle(t, c, n) {
        for (var i = 0; i < n; i++) tSet(t, FM.noise(TEX_W), FM.noise(TEX_H), c);
    }

    // Light top/left plus dark bottom/right bevel - the classic Doom look.
    function tBevel(t, x0, y0, x1, y1, body, hi, lo) {
        tRect(t, x0, y0, x1, y1, body);
        tHL(t, x0, x1, y0, hi);
        tVL(t, x0, y0, y1, hi);
        tHL(t, x0, x1, y1, lo);
        tVL(t, x1, y0, y1, lo);
    }

    // Masonry blocks with mortar lines and per brick shading.
    function tBrick(t, base, hi, lo, mortar, bw, bh) {
        var x, y, row, lx, ly, off, c, n;
        for (y = 0; y < TEX_H; y++) {
            row = (y / bh) | 0;
            off = (row & 1) ? (bw >> 1) : 0;
            for (x = 0; x < TEX_W; x++) {
                lx = (x + off) % bw;
                ly = y % bh;
                if (ly === 0 || lx === 0) c = mortar;
                else {
                    n = FM.noise(6);
                    if (n === 0) c = hi;
                    else if (n === 1) c = lo;
                    else if (n === 2 && ly > bh - 3) c = lo;
                    else c = base;
                }
                tSet(t, x, y, c);
            }
        }
    }

    // Industrial metal panel with rivets.
    function tMetalPanel(t, base, hi, lo, rivet, dark) {
        tFill(t, base);
        tSpeckle(t, lo, 90);
        tSpeckle(t, hi, 40);
        var x, y;
        for (y = 0; y < TEX_H; y += 8) {
            tHL(t, 0, 31, y, dark);
            tHL(t, 0, 31, y + 1, hi);
        }
        for (x = 0; x < TEX_W; x += 16) {
            tVL(t, x, 0, 31, lo);
            tVL(t, x + 1, 0, 31, hi);
            for (y = 4; y < TEX_H; y += 8) {
                tSet(t, x + 4, y, rivet);
                tSet(t, x + 5, y, lo);
            }
        }
    }

    function tPlanks(t, base, hi, lo, gap, vertical) {
        var x, y, n;
        tFill(t, base);
        for (y = 0; y < TEX_H; y++) {
            for (x = 0; x < TEX_W; x++) {
                n = FM.noise(9);
                if (n === 0) tSet(t, x, y, hi);
                else if (n === 1) tSet(t, x, y, lo);
            }
        }
        for (x = 0; x < 32; x += gap) {
            if (vertical) { tVL(t, x, 0, 31, lo); tVL(t, x + 1, 0, 31, hi); }
            else { tHL(t, 0, 31, x, lo); tHL(t, 0, 31, x + 1, hi); }
        }
    }

    function tMarbleVeins(t, base, veinA, veinB) {
        var x, y, v, i, px;
        tFill(t, base);
        for (y = 0; y < TEX_H; y++) {
            for (x = 0; x < TEX_W; x++) {
                v = FM.noise(100);
                if (v < 14) tSet(t, x, y, veinA);
                else if (v < 22) tSet(t, x, y, veinB);
            }
        }
        for (i = 0; i < 2; i++) {
            for (y = 0; y < TEX_H; y++) {
                px = (16 + Math.round(11 * Math.sin(y * 0.28 + i * 2.1)) + i * 7) | 0;
                tSet(t, px, y, veinB);
                tSet(t, px + 1, y, veinA);
            }
        }
    }


    // -------------------------------------------------------------------------
    //  Individual texture builders (one small 1 KB allocation each)
    // -------------------------------------------------------------------------
    function texStone() {
        var t = texNew();
        tBrick(t, C_GRAY, C_LTGRAY, C_DKGRAY, C_INK, 16, 8);
        tSpeckle(t, C_SILVER, 60);
        return t;
    }

    function texStoneDark() {
        var t = texNew();
        tBrick(t, C_DKGRAY, C_GRAY, C_INK, C_BLACK, 16, 16);
        tSpeckle(t, C_GRAY, 120);
        tSpeckle(t, C_INK, 80);
        return t;
    }

    function texMarble() {
        var t = texNew();
        tMarbleVeins(t, C_OFFWH, C_LTGRAY, C_GRAY);
        tBevel(t, 0, 0, 31, 31, C_LTGRAY, C_WHITE, C_GRAY);
        tRect(t, 2, 2, 29, 29, C_OFFWH);
        tMarbleVeins(t, C_OFFWH, C_LTGRAY, C_SILVER);
        tBevel(t, 0, 0, 31, 31, tGet(t, 1, 1), C_WHITE, C_GRAY);
        return t;
    }

    function texMetal() {
        var t = texNew();
        tMetalPanel(t, C_GRAY, C_LTGRAY, C_DKGRAY, C_SILVER, C_INK);
        return t;
    }

    function texTech() {
        var t = texNew(), x, y;
        tMetalPanel(t, C_DKNAVY, C_NAVY, C_BLACK, C_SILVER, C_BLACK);
        for (y = 4; y < TEX_H; y += 12) {
            for (x = 4; x < TEX_W; x += 12) {
                tRect(t, x, y, x + 3, y + 3, C_BLUE);
                tRect(t, x + 1, y + 1, x + 2, y + 2, C_LTBLUE);
            }
        }
        tHL(t, 0, 31, 15, C_LTBLUE);
        tHL(t, 0, 31, 16, C_NAVY);
        return t;
    }

    function texRust() {
        var t = texNew();
        tMetalPanel(t, C_LEATHER, C_ORANGE, C_DKBROWN, C_TAN, C_DKBROWN);
        tSpeckle(t, C_ORANGE, 150);
        tSpeckle(t, C_DKBROWN, 120);
        tSpeckle(t, C_RED, 25);
        return t;
    }

    function texWood() {
        var t = texNew();
        tPlanks(t, C_BROWN, C_LEATHER, C_DKBROWN, 8, true);
        tHL(t, 0, 31, 0, C_DKBROWN);
        tHL(t, 0, 31, 31, C_DKBROWN);
        return t;
    }

    function texSupport() {
        var t = texNew(), x;
        tFill(t, C_DKGRAY);
        tSpeckle(t, C_GRAY, 70);
        tRect(t, 0, 0, 5, 31, C_GRAY);
        tRect(t, 26, 0, 31, 31, C_GRAY);
        tVL(t, 0, 0, 31, C_SILVER);
        tVL(t, 31, 0, 31, C_INK);
        for (x = 0; x < 32; x++) {
            tSet(t, x, 7 + (x >> 2), C_SILVER);
            tSet(t, x, 24 - (x >> 2), C_SILVER);
            tSet(t, x, 8 + (x >> 2), C_GRAY);
            tSet(t, x, 25 - (x >> 2), C_GRAY);
        }
        tRect(t, 3, 2, 30, 4, C_SILVER);
        tRect(t, 3, 27, 30, 29, C_SILVER);
        return t;
    }

    function texComp() {
        var t = texNew(), x, y;
        tFill(t, C_DKGRAY);
        for (y = 3; y < 29; y += 10) {
            tRect(t, 3, y, 14, y + 6, C_BLACK);
            tRect(t, 18, y, 29, y + 6, C_BLACK);
            for (x = 4; x < 14; x += 3) {
                tSet(t, x, y + 2, C_GREEN);
                tSet(t, x, y + 3, C_LTGREEN);
                tSet(t, x + 1, y + 5, C_DKGREEN);
            }
            tSet(t, 20, y + 2, C_RED);
            tSet(t, 21, y + 2, C_ORANGE);
            tSet(t, 24, y + 5, C_BLUE);
            tSet(t, 26, y + 5, C_LTBLUE);
        }
        tBevel(t, 0, 0, 31, 31, C_DKGRAY, C_SILVER, C_BLACK);
        return t;
    }

    function texLamp() {
        var t = texNew();
        tFill(t, C_DKGRAY);
        tSpeckle(t, C_GRAY, 50);
        tRect(t, 4, 4, 27, 27, C_DKBROWN);
        tRect(t, 6, 6, 25, 25, C_LTGOLD);
        tRect(t, 8, 8, 23, 23, C_CREAM);
        tRect(t, 11, 11, 20, 20, C_WHITE);
        tBevel(t, 0, 0, 31, 31, C_DKGRAY, C_SILVER, C_BLACK);
        return t;
    }

    function texBlood() {
        var t = texNew(), x, dl;
        tBrick(t, C_MAROON, C_RED, C_DKRED, C_BLACK, 16, 8);
        for (x = 0; x < 32; x++) {
            dl = 4 + FM.noise(20);
            tVL(t, x, 0, dl, C_DKRED);
            if (FM.noise(4) === 0) tVL(t, x, 0, dl + 3, C_RED);
        }
        tSpeckle(t, C_DKRED, 90);
        return t;
    }

    function texSkull() {
        var t = texNew(), sx, sy;
        tBrick(t, C_BONE, C_OFFWH, C_LTGRAY, C_GRAY, 16, 16);
        for (sy = 2; sy < 32; sy += 16) {
            for (sx = 1; sx < 32; sx += 12) {
                tRect(t, sx + 1, sy + 1, sx + 7, sy + 8, C_CREAM);
                tRect(t, sx + 2, sy + 3, sx + 3, sy + 4, C_BLACK);
                tRect(t, sx + 5, sy + 3, sx + 6, sy + 4, C_BLACK);
                tRect(t, sx + 3, sy + 6, sx + 5, sy + 6, C_BLACK);
                tRect(t, sx + 1, sy + 9, sx + 7, sy + 10, C_LTGRAY);
            }
        }
        return t;
    }

    function texHazard() {
        var t = texNew(), x, y, c;
        for (y = 0; y < 32; y++) {
            for (x = 0; x < 32; x++) {
                c = (((x + y) >> 2) & 1) ? C_LTGOLD : C_BLACK;
                tSet(t, x, y, c);
            }
        }
        tRect(t, 0, 0, 31, 1, C_CREAM);
        tRect(t, 0, 30, 31, 31, C_DKGRAY);
        tVL(t, 0, 0, 31, C_CREAM);
        tVL(t, 31, 0, 31, C_DKGRAY);
        return t;
    }

    function texGrate() {
        var t = texNew(), x, y;
        tFill(t, C_BLACK);
        for (y = 0; y < 32; y += 8) {
            tRect(t, 0, y, 31, y + 4, C_DKGRAY);
            tHL(t, 0, 31, y, C_GRAY);
            tHL(t, 0, 31, y + 4, C_INK);
        }
        for (x = 0; x < 32; x += 11) {
            tVL(t, x, 0, 31, C_GRAY);
            tVL(t, x + 1, 0, 31, C_DKGRAY);
        }
        tSpeckle(t, C_SILVER, 40);
        return t;
    }


    function texBrick() {
        var t = texNew();
        tBrick(t, C_DKRED, C_RED, C_MAROON, C_DKGRAY, 16, 8);
        tSpeckle(t, C_BRIGHTRED, 40);
        tSpeckle(t, C_BLACK, 60);
        return t;
    }

    function texMoss() {
        var t = texNew(), x, y, m;
        tBrick(t, C_DKGRAY, C_GRAY, C_INK, C_BLACK, 16, 8);
        for (y = 0; y < 32; y++) {
            for (x = 0; x < 32; x++) {
                m = FM.noise(10);
                if (m < 3) tSet(t, x, y, C_DKGREEN);
                else if (m === 3) tSet(t, x, y, C_GREEN);
            }
        }
        return t;
    }

    function texSlime() {
        var t = texNew(), x, y, s;
        tFill(t, C_DKGREEN);
        for (y = 0; y < 32; y++) {
            for (x = 0; x < 32; x++) {
                s = FM.noise(12);
                if (s < 4) tSet(t, x, y, C_GREEN);
                else if (s === 4) tSet(t, x, y, C_LTGREEN);
                else if (s === 5) tSet(t, x, y, C_BLACK);
            }
        }
        for (x = 0; x < 32; x += 5) tVL(t, x, 0, 6 + FM.noise(8), C_LTGREEN);
        return t;
    }

    function texGore() {
        var t = texNew(), y;
        tFill(t, C_MAROON);
        tSpeckle(t, C_RED, 160);
        tSpeckle(t, C_DKRED, 120);
        tSpeckle(t, C_PINK, 40);
        for (y = 0; y < 32; y += 6) tHL(t, 0, 31, y, C_DKRED);
        return t;
    }

    function texExitWall() {
        var t = texNew();
        tMetalPanel(t, C_DKGREEN, C_GREEN, C_BLACK, C_LTGREEN, C_BLACK);
        tRect(t, 6, 8, 25, 23, C_BLACK);
        tRect(t, 8, 10, 23, 21, C_DKGREEN);
        tRect(t, 11, 13, 20, 18, C_GREEN);
        tRect(t, 13, 15, 18, 16, C_LTGREEN);
        return t;
    }

    // A secret door that is almost identical to the surrounding metal panel.
    function texSecret() {
        var t = texNew();
        tMetalPanel(t, C_GRAY, C_LTGRAY, C_DKGRAY, C_SILVER, C_INK);
        tRect(t, 2, 2, 29, 29, C_GRAY);
        tHL(t, 2, 29, 2, C_LTGRAY);
        tVL(t, 2, 2, 29, C_LTGRAY);
        tHL(t, 2, 29, 29, C_DKGRAY);
        tVL(t, 29, 2, 29, C_DKGRAY);
        tSpeckle(t, C_DKGRAY, 40);
        return t;
    }

    function texBone() {
        var t = texNew(), y;
        tBrick(t, C_BONE, C_CREAM, C_LTGRAY, C_GRAY, 8, 8);
        for (y = 3; y < 32; y += 9) {
            tRect(t, 2, y, 20, y + 2, C_CREAM);
            tSet(t, 21, y + 1, C_CREAM);
            tSet(t, 22, y + 1, C_CREAM);
            tRect(t, 12, y + 4, 29, y + 6, C_OFFWH);
        }
        tSpeckle(t, C_LTGRAY, 50);
        return t;
    }

    // A heavy blast door: two leaves with a coloured key reader in the middle.
    function texDoor(keyCol) {
        var t = texNew(), x, y;
        tMetalPanel(t, C_DKGRAY, C_GRAY, C_INK, C_SILVER, C_INK);
        tVL(t, 15, 0, 31, C_INK);
        tVL(t, 16, 0, 31, C_GRAY);
        for (x = 0; x < 32; x++) {
            if ((x & 2) === 0) { tSet(t, x, 2, keyCol); tSet(t, x, 3, keyCol); }
        }
        tHL(t, 0, 31, 1, C_INK);
        tHL(t, 0, 31, 4, C_INK);
        tBevel(t, 11, 13, 20, 22, C_INK, C_GRAY, C_INK);
        tRect(t, 13, 15, 18, 20, keyCol);
        tRect(t, 14, 16, 17, 19, C_BLACK);
        tSet(t, 15, 17, keyCol);
        tSet(t, 16, 18, keyCol);
        for (y = 8; y < 32; y += 9) {
            tSet(t, 2, y, C_SILVER);
            tSet(t, 29, y, C_SILVER);
        }
        tBevel(t, 0, 0, 31, 31, tGet(t, 1, 1), C_GRAY, C_INK);
        return t;
    }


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


    // =========================================================================
    //  9. SPRITE SYSTEM  (palette indexed bitmaps, index 255 = transparent)
    // =========================================================================
    var SPR_TRANS = 255;

    function sprNew(w, h) {
        var s = { w: w, h: h, d: new Uint8Array(w * h) };
        var i, n = w * h;
        for (i = 0; i < n; i++) s.d[i] = SPR_TRANS;
        return s;
    }

    function sSet(s, x, y, c) {
        x = x | 0; y = y | 0;
        if (x < 0 || y < 0 || x >= s.w || y >= s.h) return;
        s.d[y * s.w + x] = c;
    }

    function sGet(s, x, y) {
        if (x < 0 || y < 0 || x >= s.w || y >= s.h) return SPR_TRANS;
        return s.d[y * s.w + x];
    }

    function sClearAll(s, c) {
        for (var i = 0; i < s.d.length; i++) s.d[i] = c;
    }

    function sRect(s, x0, y0, x1, y1, c) {
        var x, y;
        for (y = y0; y <= y1; y++) for (x = x0; x <= x1; x++) sSet(s, x, y, c);
    }

    function sEllipse(s, cx, cy, rx, ry, c) {
        if (rx < 0.6) rx = 0.6;
        if (ry < 0.6) ry = 0.6;
        var x, y, dx, dy;
        for (y = Math.ceil(cy - ry); y <= Math.floor(cy + ry); y++) {
            for (x = Math.ceil(cx - rx); x <= Math.floor(cx + rx); x++) {
                dx = (x - cx) / rx;
                dy = (y - cy) / ry;
                if (dx * dx + dy * dy <= 1.0) sSet(s, x, y, c);
            }
        }
    }

    // Mirror the left half of the sprite onto the right half (X symmetry).
    function sMirrorX(s, axisX) {
        var x, y;
        for (y = 0; y < s.h; y++) {
            for (x = 0; x < axisX; x++) {
                sSet(s, 2 * axisX - 1 - x, y, sGet(s, x, y));
            }
        }
    }

    // Flip the sprite horizontally (used to build left facing views).
    function sFlipX(s) {
        var out = sprNew(s.w, s.h), x, y;
        for (y = 0; y < s.h; y++) {
            for (x = 0; x < s.w; x++) out.d[y * s.w + (s.w - 1 - x)] = s.d[y * s.w + x];
        }
        return out;
    }

    // Add a 1px dark silhouette outline - makes sprites readable on any wall.
    function sOutline(s, c) {
        var copy = new Uint8Array(s.d.length), i, x, y, n;
        for (i = 0; i < s.d.length; i++) copy[i] = s.d[i];
        for (y = 0; y < s.h; y++) {
            for (x = 0; x < s.w; x++) {
                i = y * s.w + x;
                if (copy[i] !== SPR_TRANS) continue;
                n = 0;
                if (x > 0 && copy[i - 1] !== SPR_TRANS) n = 1;
                else if (x < s.w - 1 && copy[i + 1] !== SPR_TRANS) n = 1;
                else if (y > 0 && copy[i - s.w] !== SPR_TRANS) n = 1;
                else if (y < s.h - 1 && copy[i + s.w] !== SPR_TRANS) n = 1;
                if (n) s.d[i] = c;
            }
        }
    }

    // Vertically compress a sprite into a corpse pile and add a blood pool.
    function sSquash(src, keepFrac, bloodA, bloodB) {
        var w = src.w, h = src.h;
        var out = sprNew(w, h);
        var newH = Math.round(h * keepFrac);
        if (newH < 4) newH = 4;
        var top = h - newH;
        var x, y, sy, c;

        // blood pool behind the corpse
        sEllipse(out, (w >> 1), h - 2, (w >> 1), 2.4, bloodB);
        sEllipse(out, (w >> 1) - 2, h - 3, 2.2, 1.4, bloodA);
        sEllipse(out, (w >> 1) + 3, h - 4, 1.8, 1.2, bloodA);

        for (y = 0; y < newH; y++) {
            sy = Math.floor((y / newH) * h);
            for (x = 0; x < w; x++) {
                c = src.d[sy * w + x];
                if (c !== SPR_TRANS) out.d[(top + y) * w + x] = c;
            }
        }
        return out;
    }


    // =========================================================================
    // 10. MONSTER SPRITE ART - parametric Doom style humanoid painter
    //     view  : 0 = facing the camera, 1 = profile, 2 = facing away
    //     frame : 0 = ready, 1 = stride, 2 = attack
    // =========================================================================
    var MON_W = 16, MON_H = 24;

    function paintHumanoid(cfg, view, frame) {
        var s = sprNew(MON_W, MON_H);
        var cx = 8;
        var skin = cfg.skin, skinD = cfg.skinD, skinL = cfg.skinL;
        var cloth = cfg.cloth, clothD = cfg.clothD;
        var pants = cfg.pants, pantsD = cfg.pantsD;
        var gunCol = (cfg.gun === undefined) ? C_INK : cfg.gun;
        var bulk = cfg.bulk | 0;
        var tw = 3 + bulk;                    // torso half width in pixels
        var stride = (frame === 1) ? 1 : 0;
        var attacking = (frame === 2);
        var back = (view === 2);
        var side = (view === 1);
        var x, y;

        // ---------------- legs ------------------------------------------------
        var legTop = 17;
        if (side) {
            sRect(s, cx - 1, legTop, cx + 1, 23, pants);
            sRect(s, cx - 3 - stride, legTop + 1, cx - 2 - stride, 23, pantsD);
            sRect(s, cx + 2 + stride, legTop, cx + 3 + stride, 22, pantsD);
            sRect(s, cx - 4 - stride, 23, cx + 1, 23, C_INK);
            sRect(s, cx + 2 + stride, 22, cx + 4 + stride, 23, C_INK);
        } else {
            sRect(s, cx - tw + 1, legTop, cx - 1, 23, pants);
            sRect(s, cx, legTop, cx + tw - 2, 23, pants);
            sRect(s, cx - tw, 23, cx - 1 - stride, 23, C_INK);
            sRect(s, cx, 23, cx + tw - 1 + stride, 23, C_INK);
            sRect(s, cx - 1, legTop, cx - 1, 22, pantsD);
        }

        // ---------------- torso -----------------------------------------------
        var torsoTop = 9 + (bulk > 1 ? 1 : 0), torsoBot = 16;
        sRect(s, cx - tw, torsoTop, cx + tw - 1, torsoBot, cloth);
        sRect(s, cx - tw, torsoTop, cx - tw, torsoBot, clothD);
        sRect(s, cx + tw - 1, torsoTop, cx + tw - 1, torsoBot, clothD);
        if (!side) {
            sRect(s, cx - tw + 1, torsoTop + 2, cx - tw + 1, torsoBot - 1, clothD);
            if (cfg.ribs) {
                for (y = torsoTop + 1; y < torsoBot; y += 2) {
                    sRect(s, cx - tw + 2, y, cx + tw - 3, y, skinD);
                }
            }
        }

        // ---------------- arms -------------------------------------------------
        var armTop = torsoTop + 1, armBot = torsoBot + 2;
        if (attacking) {
            if (side) {
                sRect(s, cx + tw - 1, torsoTop, cx + tw + 3, torsoTop + 1, skin);
                sRect(s, cx + tw + 1, torsoTop, cx + tw + 3, torsoTop + 1, gunCol);
            } else {
                sRect(s, cx - tw - 1, torsoTop + 1, cx - tw - 1, torsoTop + 3, skin);
                sRect(s, cx + tw, torsoTop + 1, cx + tw, torsoTop + 3, skin);
                sRect(s, cx + tw, torsoTop + 4, cx + tw + 2, torsoTop + 5, gunCol);
                sRect(s, cx - tw - 3, torsoTop + 4, cx - tw - 1, torsoTop + 5, gunCol);
            }
            if (cfg.shooter) {
                sEllipse(s, cx + tw + 3, torsoTop + 4, 2.2, 2.0, C_LTGOLD);
                sEllipse(s, cx + tw + 3, torsoTop + 4, 1.2, 1.1, C_WHITE);
            } else if (cfg.thrower) {
                sEllipse(s, cx + tw + 3, torsoTop + 4, 2.3, 2.1, cfg.eye);
                sEllipse(s, cx + tw + 3, torsoTop + 4, 1.2, 1.1, C_LTGOLD);
            }
        } else {
            sRect(s, cx - tw - 2, armTop, cx - tw - 1, armBot, skinD);
            sRect(s, cx + tw, armTop, cx + tw + 1, armBot, skinD);
            sRect(s, cx - tw - 2, armBot - 1, cx - tw - 1, armBot, skin);
            sRect(s, cx + tw, armBot - 1, cx + tw + 1, armBot, skin);
            // claws / knuckles
            sSet(s, cx - tw - 2, armBot + 1, C_CREAM);
            sSet(s, cx + tw + 1, armBot + 1, C_CREAM);
        }

        // ---------------- head -------------------------------------------------
        var hy = 5 + (bulk > 1 ? 1 : 0);
        var hr = 3.2 + (cfg.bigHead ? 0.9 : 0);
        sEllipse(s, cx - 0.5, hy, hr, hr + 0.4, skin);
        sEllipse(s, cx - 0.5, hy + 2.2, hr - 1.0, 1.6, skinD);
        if (!back) {
            sEllipse(s, cx - 0.5, hy - 1.2, hr - 1.1, hr - 1.2, skinL);
            if (side) {
                sSet(s, cx + 1, hy - 1, cfg.eye);
                sSet(s, cx + 2, hy - 1, C_BLACK);
            } else {
                sSet(s, cx - 3, hy - 1, C_WHITE);
                sSet(s, cx + 2, hy - 1, C_WHITE);
                sSet(s, cx - 3, hy, cfg.eye);
                sSet(s, cx + 2, hy, cfg.eye);
            }
            sSet(s, cx - 2, hy + 2, C_WHITE);
            sSet(s, cx + 1, hy + 2, C_WHITE);
        }
        if (cfg.horns) {
            sRect(s, cx - 4, hy - 4, cx - 4, hy - 2, C_CREAM);
            sRect(s, cx + 3, hy - 4, cx + 3, hy - 2, C_CREAM);
            sSet(s, cx - 5, hy - 5, C_CREAM);
            sSet(s, cx + 4, hy - 5, C_CREAM);
        }
        if (back) {
            sEllipse(s, cx - 0.5, hy - 0.4, hr - 0.3, hr, cfg.hair !== undefined ? cfg.hair : skinD);
        } else if (cfg.hair !== undefined) {
            sEllipse(s, cx - 0.5, hy - 1.7, hr + 0.2, 2.1, cfg.hair);
        }

        sOutline(s, C_BLACK);
        return s;
    }


    // =========================================================================
    // 12. MONSTER SPRITE ART - the Cacodemon, a floating one eyed sphere
    // =========================================================================
    function paintCacodemon(view, frame) {
        var s = sprNew(MON_W, MON_H);
        var cx = 7.5;
        var rw = (view === 1) ? 5.0 : 6.6;
        var rh = 7.0;
        var cy = 11.5;
        var skin = C_RED, skinD = C_MAROON, skinL = C_BRIGHTRED;
        var attacking = (frame === 2);
        var openWide = attacking || (frame === 1);
        var x, my, mw, mh, ey, er;

        // body
        sEllipse(s, cx, cy, rw, rh, skin);
        sEllipse(s, cx, cy + 4.6, rw - 0.6, 3.2, skinD);
        sEllipse(s, cx - 1.6, cy - 3.4, rw - 2.6, 2.8, skinL);
        sSet(s, 3, 8, skinL); sSet(s, 12, 7, skinL);
        sSet(s, 2, 13, skinD); sSet(s, 13, 12, skinD);
        sSet(s, 5, 16, skinD); sSet(s, 10, 17, skinD);

        // mouth
        my = attacking ? 15 : 16;
        mw = openWide ? 4.8 : 3.4;
        mh = attacking ? 3.2 : (openWide ? 2.4 : 1.5);
        sEllipse(s, cx, my, mw, mh, C_BLACK);

        if (view !== 2) {
            ey = attacking ? 9 : 10;
            er = attacking ? 3.6 : 3.1;
            sEllipse(s, cx, ey, er, er - 0.3, C_WHITE);
            sEllipse(s, cx, ey, er - 1.5, er - 1.7, C_GREEN);
            sEllipse(s, cx, ey, 0.9, 1.0, C_BLACK);
            if (attacking) sEllipse(s, cx, ey, er + 0.8, er + 0.5, skinL);
        } else {
            for (x = 3; x < 13; x += 3) {
                sRect(s, x, 5, x, 7, skinD);
                sSet(s, x, 4, C_DKRED);
            }
        }

        // teeth
        for (x = -3; x <= 3; x += 2) sSet(s, (cx + x) | 0, (my - mh + 1) | 0, C_WHITE);
        if (attacking) {
            for (x = -3; x <= 3; x += 3) sSet(s, (cx + x) | 0, (my + mh - 1) | 0, C_WHITE);
        }

        // horns
        sRect(s, 2, 5, 2, 7, C_CREAM);
        sRect(s, 13, 5, 13, 7, C_CREAM);
        sSet(s, 1, 4, C_CREAM);
        sSet(s, 14, 4, C_CREAM);

        if (attacking) {
            sEllipse(s, cx, my + 3, 2.6, 2.4, C_BLUE);
            sEllipse(s, cx, my + 3, 1.4, 1.3, C_LTBLUE);
        }

        sOutline(s, C_BLACK);
        return s;
    }


    // =========================================================================
    // 13. MONSTER CATALOGUE + LAZY SPRITE SET BUILDER
    // =========================================================================
    var MON_ZOMBIE = 0, MON_SHOTGUN = 1, MON_IMP = 2;
    var MON_DEMON = 3, MON_CACO = 4, MON_BARON = 5;
    var NUM_MONSTERS = 6;

    var MON_NAME = ["Zombieman", "Shotgun Guy", "Imp", "Demon", "Cacodemon", "Baron"];
    var MON_BLOOD = [C_RED, C_RED, C_RED, C_RED, C_BLUE, C_GREEN];

    var MON_SPR = new Array(NUM_MONSTERS);      // [type][view * 3 + frame]
    var MON_DEATH = new Array(NUM_MONSTERS);    // corpse sprite per type

    // Palette recipes for the parametric humanoid painter.
    var MON_CFG = [
        // Zombieman - former human with a rifle
        {
            skin: C_TAN, skinD: C_LEATHER, skinL: C_CREAM, hair: C_DKBROWN,
            cloth: C_DKGREEN, clothD: C_BLACK, pants: C_DKGRAY, pantsD: C_INK,
            gun: C_INK, eye: C_BLACK, bulk: 0, shooter: true
        },
        // Shotgun Guy - red uniform, sawn off shotgun
        {
            skin: C_TAN, skinD: C_LEATHER, skinL: C_CREAM, hair: C_INK,
            cloth: C_RED, clothD: C_MAROON, pants: C_MAROON, pantsD: C_DKRED,
            gun: C_INK, eye: C_BLACK, bulk: 1, shooter: true
        },
        // Imp - brown spiked demon that hurls fireballs
        {
            skin: C_BROWN, skinD: C_DKBROWN, skinL: C_LEATHER, hair: C_DKBROWN,
            cloth: C_BROWN, clothD: C_DKBROWN, pants: C_BROWN, pantsD: C_DKBROWN,
            gun: C_LEATHER, eye: C_RED, bulk: 1, horns: true, ribs: true, thrower: true
        },
        // Demon - the pinky, all muscle and teeth
        {
            skin: C_TAN, skinD: C_LEATHER, skinL: C_CREAM, hair: C_LEATHER,
            cloth: C_TAN, clothD: C_LEATHER, pants: C_TAN, pantsD: C_LEATHER,
            gun: C_CREAM, eye: C_RED, bulk: 2, bigHead: true, ribs: true
        },
        null,
        // Baron of Hell - huge green horned bruiser
        {
            skin: C_GREEN, skinD: C_DKGREEN, skinL: C_LTGREEN, hair: C_DKGREEN,
            cloth: C_GREEN, clothD: C_DKGREEN, pants: C_GREEN, pantsD: C_DKGREEN,
            gun: C_DKGREEN, eye: C_LTGOLD, bulk: 2, horns: true, ribs: true, thrower: true
        }
    ];

    function buildMonsterArt(used) {
        var ty, v, f, set;
        for (ty = 0; ty < NUM_MONSTERS; ty++) {
            if (!used[ty]) { MON_SPR[ty] = null; MON_DEATH[ty] = null; continue; }
            if (MON_SPR[ty]) continue;
            FM.seed = 104729 * (ty + 3) + 5;
            set = [];
            for (v = 0; v < 3; v++) {
                for (f = 0; f < 3; f++) {
                    set.push(ty === MON_CACO ? paintCacodemon(v, f) : paintHumanoid(MON_CFG[ty], v, f));
                }
            }
            MON_SPR[ty] = set;
            MON_DEATH[ty] = sSquash(
                set[0],
                (ty === MON_CACO) ? 0.50 : 0.42,
                (ty === MON_CACO) ? C_PINK : C_BRIGHTRED,
                MON_BLOOD[ty]
            );
        }
    }

    function buildLevelMonsters(def) {
        var used = new Uint8Array(NUM_MONSTERS);
        var m;
        for (m = 0; m < def.monsters.length; m++) used[def.monsters[m][2]] = 1;
        buildMonsterArt(used);
    }


    // =========================================================================
    // 12. PICKUP / PROP SPRITES  (14 x 14)
    // =========================================================================
    var IT_SZ = 14;

    function itemHealth(big) {
        var s = sprNew(IT_SZ, IT_SZ);
        var x0 = big ? 1 : 3, x1 = big ? 12 : 10;
        var y0 = big ? 3 : 6, y1 = 12;
        sRect(s, x0, y0, x1, y1, C_WHITE);
        sRect(s, x0, y0, x1, y0, C_OFFWH);
        sRect(s, x0, y1, x1, y1, C_LTGRAY);
        sRect(s, x1, y0, x1, y1, C_LTGRAY);
        var mx = (x0 + x1) >> 1, my = (y0 + y1) >> 1;
        sRect(s, mx - 1, my - 2, mx, my + 1, C_RED);
        sRect(s, mx - 2, my - 1, mx + 1, my, C_RED);
        if (big) sRect(s, 3, y1 - 1, 4, y1 - 1, C_GRAY);
        sOutline(s, C_BLACK);
        return s;
    }

    function itemArmor(bonus) {
        var s = sprNew(IT_SZ, IT_SZ);
        var body = bonus ? C_GREEN : C_LTGREEN;
        var dark = bonus ? C_DKGREEN : C_GREEN;
        sEllipse(s, 6.5, 5.5, 4.2, 3.6, body);
        sRect(s, 2, 5, 11, 11, body);
        sRect(s, 3, 11, 10, 12, dark);
        sRect(s, 5, 4, 8, 7, C_DKGREEN);
        sRect(s, 6, 5, 7, 7, C_BLACK);
        sRect(s, 2, 5, 3, 11, C_LTGREEN);
        if (!bonus) {
            sRect(s, 1, 3, 12, 12, C_PURPLE);
            sRect(s, 3, 5, 10, 10, C_LTGREEN);
            sRect(s, 4, 6, 9, 8, C_DKGREEN);
            sEllipse(s, 6.5, 3.5, 3.4, 2.4, C_VIOLET);
        }
        sOutline(s, C_BLACK);
        return s;
    }

    function itemSoulsphere() {
        var s = sprNew(IT_SZ, IT_SZ);
        sEllipse(s, 6.5, 7, 5.0, 5.6, C_BLUE);
        sEllipse(s, 6.5, 7, 4.0, 4.6, C_LTBLUE);
        sEllipse(s, 5.0, 5.2, 1.8, 2.0, C_WHITE);
        sSet(s, 9, 4, C_WHITE);
        sSet(s, 4, 10, C_NAVY);
        sSet(s, 10, 9, C_NAVY);
        sOutline(s, C_BLACK);
        return s;
    }

    function itemBerserk() {
        var s = sprNew(IT_SZ, IT_SZ);
        sRect(s, 2, 4, 11, 12, C_WHITE);
        sRect(s, 2, 4, 11, 5, C_OFFWH);
        sRect(s, 2, 12, 11, 12, C_LTGRAY);
        sRect(s, 5, 6, 8, 10, C_GREEN);
        sRect(s, 6, 7, 7, 8, C_DKGREEN);
        sRect(s, 9, 2, 11, 3, C_LTGRAY);
        sOutline(s, C_BLACK);
        return s;
    }


    function itemAmmoBox(kind) {
        var s = sprNew(IT_SZ, IT_SZ);
        var body, hi, lo, bullet, i;
        if (kind === 1) { body = C_LEATHER; hi = C_TAN; lo = C_DKBROWN; bullet = C_GOLD; }
        else if (kind === 2) { body = C_MAROON; hi = C_RED; lo = C_DKRED; bullet = C_GOLD; }
        else if (kind === 3) { body = C_DKGREEN; hi = C_GREEN; lo = C_BLACK; bullet = C_LTGREEN; }
        else { body = C_GRAY; hi = C_LTGRAY; lo = C_DKGRAY; bullet = C_GOLD; }
        sRect(s, 2, 6, 11, 12, body);
        sRect(s, 2, 6, 11, 6, hi);
        sRect(s, 2, 12, 11, 12, lo);
        sRect(s, 11, 6, 11, 12, lo);
        for (i = 3; i <= 9; i += 3) {
            sRect(s, i, 3, i + 1, 6, bullet);
            sSet(s, i, 2, bullet);
            sSet(s, i + 1, 2, bullet);
        }
        sOutline(s, C_BLACK);
        return s;
    }

    function itemRocket() {
        var s = sprNew(IT_SZ, IT_SZ);
        sRect(s, 6, 4, 8, 12, C_LTGRAY);
        sRect(s, 6, 4, 6, 12, C_SILVER);
        sRect(s, 8, 4, 8, 12, C_GRAY);
        sRect(s, 5, 2, 9, 4, C_RED);
        sSet(s, 7, 1, C_MAROON);
        sRect(s, 4, 10, 5, 11, C_DKGRAY);
        sRect(s, 9, 10, 10, 11, C_DKGRAY);
        sRect(s, 6, 12, 8, 12, C_ORANGE);
        sOutline(s, C_BLACK);
        return s;
    }

    function itemKey(colA, colB) {
        var s = sprNew(IT_SZ, IT_SZ);
        sRect(s, 2, 4, 11, 10, C_OFFWH);
        sRect(s, 2, 4, 11, 5, C_WHITE);
        sRect(s, 2, 9, 11, 10, C_LTGRAY);
        sRect(s, 3, 6, 10, 8, colA);
        sRect(s, 4, 7, 9, 7, colB);
        sRect(s, 9, 3, 11, 4, C_SILVER);
        sRect(s, 6, 3, 7, 4, colB);
        sOutline(s, C_BLACK);
        return s;
    }

    function itemWeapon(kind) {
        var s = sprNew(IT_SZ, IT_SZ);
        if (kind === WEAPON_SHOTGUN) {
            sRect(s, 4, 1, 6, 11, C_DKGRAY);
            sRect(s, 4, 1, 4, 11, C_GRAY);
            sRect(s, 6, 1, 6, 11, C_INK);
            sRect(s, 7, 6, 12, 9, C_BROWN);
            sRect(s, 7, 6, 12, 6, C_LEATHER);
            sRect(s, 4, 12, 9, 13, C_DKBROWN);
        } else if (kind === WEAPON_CHAINGUN) {
            sRect(s, 3, 2, 10, 9, C_GRAY);
            sRect(s, 3, 2, 10, 3, C_LTGRAY);
            sRect(s, 3, 9, 10, 9, C_DKGRAY);
            sRect(s, 5, 1, 8, 2, C_SILVER);
            sRect(s, 4, 10, 9, 13, C_INK);
            sRect(s, 2, 5, 3, 7, C_LTGRAY);
        } else if (kind === WEAPON_ROCKET) {
            sRect(s, 2, 3, 11, 9, C_DKGREEN);
            sRect(s, 2, 3, 11, 4, C_GREEN);
            sRect(s, 2, 9, 11, 9, C_BLACK);
            sEllipse(s, 9, 6, 2.4, 2.6, C_BLACK);
            sRect(s, 4, 10, 8, 13, C_DKGRAY);
        } else {
            sRect(s, 1, 3, 12, 8, C_NAVY);
            sRect(s, 1, 3, 12, 4, C_BLUE);
            sRect(s, 2, 9, 11, 10, C_LTBLUE);
            sRect(s, 5, 2, 8, 3, C_LTBLUE);
            sRect(s, 9, 5, 13, 6, C_CREAM);
            sRect(s, 3, 11, 8, 13, C_INK);
        }
        sOutline(s, C_BLACK);
        return s;
    }

    function itemExitSwitch() {
        var s = sprNew(IT_SZ, IT_SZ);
        sRect(s, 1, 1, 12, 12, C_DKGRAY);
        sRect(s, 2, 2, 11, 11, C_GRAY);
        sRect(s, 3, 3, 10, 10, C_RED);
        sRect(s, 3, 3, 10, 4, C_BRIGHTRED);
        sRect(s, 5, 5, 8, 8, C_LTGOLD);
        sRect(s, 6, 6, 7, 7, C_WHITE);
        sOutline(s, C_BLACK);
        return s;
    }


    // =========================================================================
    // 13. PROJECTILE / EFFECT SPRITES
    // =========================================================================
    function ballSprite(r, colOuter, colMid, colCore) {
        var n = r * 2 + 2;
        var s = sprNew(n, n);
        var c = (n >> 1) - 0.5;
        sEllipse(s, c, c, r, r, colOuter);
        sEllipse(s, c, c, r - 1, r - 1, colMid);
        sEllipse(s, c - 0.5, c - 0.5, r - 2, r - 2, colCore);
        return s;
    }

    var SPR_FIREBALL = null, SPR_PLASMA = null, SPR_ROCKET = null;
    var SPR_PUFF = null, SPR_BLOOD = null, SPR_SPARK = null;

    function buildEffectSprites() {
        SPR_FIREBALL = ballSprite(4, C_DKRED, C_ORANGE, C_LTGOLD);
        SPR_PLASMA = ballSprite(4, C_NAVY, C_BLUE, C_LTBLUE);

        var s = sprNew(10, 10);
        SPR_ROCKET = s;
        sRect(s, 4, 1, 5, 8, C_LTGRAY);
        sRect(s, 4, 1, 4, 8, C_SILVER);
        sSet(s, 4, 0, C_DKGRAY);
        sSet(s, 5, 0, C_DKGRAY);
        sRect(s, 2, 7, 7, 9, C_RED);
        sRect(s, 3, 8, 6, 9, C_ORANGE);
        sSet(s, 1, 8, C_DKGRAY);
        sSet(s, 8, 8, C_DKGRAY);
        sOutline(s, C_BLACK);

        s = sprNew(12, 12);
        SPR_PUFF = s;
        sEllipse(s, 5.5, 6, 5.2, 4.6, C_LTGRAY);
        sEllipse(s, 5.5, 6, 3.6, 3.2, C_OFFWH);
        sEllipse(s, 5.5, 5.4, 2.0, 1.8, C_WHITE);
        sSet(s, 2, 3, C_GRAY);
        sSet(s, 9, 8, C_GRAY);

        s = sprNew(8, 8);
        SPR_BLOOD = s;
        sEllipse(s, 3.5, 3.5, 3.2, 3.0, C_MAROON);
        sEllipse(s, 3.5, 3.5, 2.2, 2.1, C_RED);
        sEllipse(s, 3.5, 3.2, 1.0, 1.0, C_BRIGHTRED);

        s = sprNew(8, 8);
        SPR_SPARK = s;
        sRect(s, 3, 0, 4, 7, C_LTGOLD);
        sRect(s, 0, 3, 7, 4, C_LTGOLD);
        sRect(s, 3, 3, 4, 4, C_WHITE);
        sSet(s, 2, 2, C_CREAM); sSet(s, 5, 5, C_CREAM);
        sSet(s, 5, 2, C_CREAM); sSet(s, 2, 5, C_CREAM);
    }

    // =========================================================================
    // 14. PICKUP ID TABLE  (mapped to loaded sprites once weapons are defined)
    // =========================================================================
    var IT_HEALTH_SMALL = 0, IT_HEALTH_MED = 1, IT_ARMOR_BONUS = 2, IT_ARMOR = 3;
    var IT_SOULSPHERE = 4, IT_BERSERK = 5;
    var IT_CLIP = 6, IT_AMMOBOX = 7, IT_SHELLS = 8, IT_BELT = 9;
    var IT_ROCKET_AMMO = 10, IT_CELL = 11;
    var IT_KEY_BLUE = 12, IT_KEY_RED = 13, IT_KEY_YELLOW = 14;
    var IT_W_SHOTGUN = 15, IT_W_CHAINGUN = 16, IT_W_ROCKET = 17, IT_W_PLASMA = 18;
    var IT_EXIT = 19;
    var NUM_ITEMS = 20;

    var ITEM_SPR = new Array(NUM_ITEMS);
    var ITEM_RADIUS = new Array(NUM_ITEMS);   // pickup radius, world units

    function buildItemSprites() {
        ITEM_SPR[IT_HEALTH_SMALL] = itemHealth(false);
        ITEM_SPR[IT_HEALTH_MED] = itemHealth(true);
        ITEM_SPR[IT_ARMOR_BONUS] = itemArmor(true);
        ITEM_SPR[IT_ARMOR] = itemArmor(false);
        ITEM_SPR[IT_SOULSPHERE] = itemSoulsphere();
        ITEM_SPR[IT_BERSERK] = itemBerserk();
        ITEM_SPR[IT_CLIP] = itemAmmoBox(0);
        ITEM_SPR[IT_AMMOBOX] = itemAmmoBox(1);
        ITEM_SPR[IT_SHELLS] = itemAmmoBox(2);
        ITEM_SPR[IT_BELT] = itemAmmoBox(3);
        ITEM_SPR[IT_ROCKET_AMMO] = itemRocket();
        ITEM_SPR[IT_CELL] = itemAmmoBox(3);
        ITEM_SPR[IT_KEY_BLUE] = itemKey(C_BLUE, C_LTBLUE);
        ITEM_SPR[IT_KEY_RED] = itemKey(C_RED, C_BRIGHTRED);
        ITEM_SPR[IT_KEY_YELLOW] = itemKey(C_GOLD, C_LTGOLD);
        ITEM_SPR[IT_W_SHOTGUN] = itemWeapon(WEAPON_SHOTGUN);
        ITEM_SPR[IT_W_CHAINGUN] = itemWeapon(WEAPON_CHAINGUN);
        ITEM_SPR[IT_W_ROCKET] = itemWeapon(WEAPON_ROCKET);
        ITEM_SPR[IT_W_PLASMA] = itemWeapon(WEAPON_PLASMA);
        ITEM_SPR[IT_EXIT] = itemExitSwitch();

        var i;
        for (i = 0; i < NUM_ITEMS; i++) ITEM_RADIUS[i] = 0.44;
        ITEM_RADIUS[IT_SOULSPHERE] = 0.5;
        ITEM_RADIUS[IT_EXIT] = 0.55;
    }


    // =========================================================================
    // 15. WEAPON SYSTEM DATA
    // =========================================================================
    var WEAPON_FIST = 0, WEAPON_PISTOL = 1, WEAPON_SHOTGUN = 2;
    var WEAPON_CHAINGUN = 3, WEAPON_ROCKET = 4, WEAPON_PLASMA = 5;
    var NUM_WEAPONS = 6;

    var AMMO_BULLETS = 0, AMMO_SHELLS = 1, AMMO_ROCKETS = 2, AMMO_CELLS = 3;
    var NUM_AMMO = 4;

    var AMMO_NAME = ["BULL", "SHEL", "RCKT", "CELL"];
    var AMMO_MAX = [200, 50, 50, 300];
    var AMMO_PICKUP_SMALL = [10, 4, 1, 20];
    var AMMO_PICKUP_LARGE = [50, 20, 5, 100];

    // name, ammo type, ammo per shot, damage per shot, spread (rad), pellets,
    // cooldown ms, sound id, is melee, is projectile
    var WEAPON_NAME = ["FIST", "PISTOL", "SHOTGUN", "CHAINGUN", "ROCKET", "PLASMA"];

    buildItemSprites();

    // =========================================================================
    // 16. FIRST PERSON WEAPON SPRITES  (32 x 26, anchored bottom-centre)
    // =========================================================================
    var W_SPR_W = 32, W_SPR_H = 26;
    var WEAPON_SPR = new Array(NUM_WEAPONS);
    var MUZZLE_FLASH = null;

    function paintWeaponFist() {
        var s = sprNew(W_SPR_W, W_SPR_H);
        sEllipse(s, 22, 15, 5.2, 4.6, C_TAN);
        sEllipse(s, 22, 14, 4.0, 3.2, C_CREAM);
        sRect(s, 19, 9, 21, 12, C_CREAM);
        sRect(s, 23, 9, 25, 12, C_CREAM);
        sRect(s, 19, 15, 25, 19, C_LEATHER);
        sEllipse(s, 10, 21, 5.0, 4.2, C_TAN);
        sEllipse(s, 10, 20, 3.8, 3.0, C_CREAM);
        sRect(s, 7, 16, 9, 19, C_CREAM);
        sRect(s, 11, 16, 13, 19, C_CREAM);
        sOutline(s, C_BLACK);
        return s;
    }

    function paintWeaponPistol() {
        var s = sprNew(W_SPR_W, W_SPR_H);
        sRect(s, 14, 4, 18, 17, C_DKGRAY);
        sRect(s, 14, 4, 14, 17, C_GRAY);
        sRect(s, 18, 4, 18, 17, C_INK);
        sRect(s, 13, 4, 19, 8, C_GRAY);
        sRect(s, 13, 4, 19, 5, C_SILVER);
        sRect(s, 15, 2, 17, 4, C_INK);
        sSet(s, 15, 1, C_BLACK); sSet(s, 17, 1, C_BLACK);
        sRect(s, 14, 17, 19, 22, C_DKBROWN);
        sEllipse(s, 16, 22, 5.4, 4.2, C_TAN);
        sRect(s, 12, 20, 21, 25, C_TAN);
        sRect(s, 12, 23, 21, 25, C_LEATHER);
        sRect(s, 15, 20, 17, 21, C_CREAM);
        sOutline(s, C_BLACK);
        return s;
    }

    function paintWeaponShotgun() {
        var s = sprNew(W_SPR_W, W_SPR_H);
        var i;
        for (i = 0; i < 2; i++) {
            sRect(s, 12 + i * 4, 2, 14 + i * 4, 19, C_DKGRAY);
            sRect(s, 12 + i * 4, 2, 12 + i * 4, 19, C_GRAY);
            sRect(s, 14 + i * 4, 2, 14 + i * 4, 19, C_INK);
            sRect(s, 12 + i * 4, 2, 14 + i * 4, 3, C_SILVER);
        }
        sRect(s, 10, 12, 20, 17, C_BROWN);
        sRect(s, 10, 12, 20, 13, C_LEATHER);
        sRect(s, 10, 16, 20, 17, C_DKBROWN);
        for (i = 10; i < 20; i += 3) sRect(s, i, 13, i, 16, C_DKBROWN);
        sRect(s, 13, 17, 22, 24, C_DKBROWN);
        sRect(s, 13, 17, 22, 18, C_LEATHER);
        sEllipse(s, 12, 21, 4.6, 4.0, C_TAN);
        sEllipse(s, 22, 22, 4.4, 3.6, C_TAN);
        sOutline(s, C_BLACK);
        return s;
    }

    function paintWeaponChaingun() {
        var s = sprNew(W_SPR_W, W_SPR_H);
        sRect(s, 13, 1, 19, 17, C_GRAY);
        sRect(s, 13, 1, 13, 17, C_LTGRAY);
        sRect(s, 19, 1, 19, 17, C_DKGRAY);
        var i;
        for (i = 0; i < 5; i++) {
            sRect(s, 13 + (i % 3) * 2, 2 + i * 3, 14 + (i % 3) * 2, 3 + i * 3, C_INK);
        }
        sRect(s, 11, 2, 12, 17, C_DKGRAY);
        sRect(s, 20, 2, 21, 17, C_DKGRAY);
        sRect(s, 10, 17, 22, 25, C_GRAY);
        sRect(s, 10, 17, 22, 18, C_LTGRAY);
        sRect(s, 10, 24, 22, 25, C_INK);
        sRect(s, 13, 19, 19, 23, C_INK);
        sEllipse(s, 12, 22, 4.2, 3.6, C_TAN);
        sEllipse(s, 21, 23, 4.0, 3.4, C_TAN);
        sOutline(s, C_BLACK);
        return s;
    }

    function paintWeaponRocket() {
        var s = sprNew(W_SPR_W, W_SPR_H);
        sRect(s, 10, 2, 22, 20, C_DKGREEN);
        sRect(s, 10, 2, 10, 20, C_GREEN);
        sRect(s, 22, 2, 22, 20, C_BLACK);
        sEllipse(s, 16, 3, 5.6, 2.8, C_BLACK);
        sEllipse(s, 16, 3, 4.0, 1.7, C_DKGRAY);
        sRect(s, 12, 8, 20, 9, C_BLACK);
        sRect(s, 12, 13, 20, 14, C_BLACK);
        sRect(s, 12, 17, 20, 19, C_DKGRAY);
        sRect(s, 13, 20, 19, 25, C_INK);
        sEllipse(s, 13, 23, 4.2, 3.4, C_TAN);
        sRect(s, 18, 21, 21, 25, C_LEATHER);
        sOutline(s, C_BLACK);
        return s;
    }

    function paintWeaponPlasma() {
        var s = sprNew(W_SPR_W, W_SPR_H);
        sRect(s, 11, 2, 21, 19, C_NAVY);
        sRect(s, 11, 2, 11, 19, C_BLUE);
        sRect(s, 21, 2, 21, 19, C_DKNAVY);
        sEllipse(s, 16, 3, 5.2, 2.6, C_BLUE);
        sEllipse(s, 16, 3, 3.2, 1.5, C_LTBLUE);
        sRect(s, 13, 7, 19, 8, C_LTBLUE);
        sRect(s, 13, 12, 19, 13, C_LTBLUE);
        sRect(s, 12, 15, 20, 19, C_BLACK);
        sRect(s, 14, 16, 18, 18, C_BLUE);
        sRect(s, 12, 19, 20, 25, C_INK);
        sEllipse(s, 12, 23, 4.0, 3.4, C_TAN);
        sEllipse(s, 21, 24, 3.8, 3.0, C_TAN);
        sOutline(s, C_BLACK);
        return s;
    }

    function buildWeaponSprites() {
        WEAPON_SPR[WEAPON_FIST] = paintWeaponFist();
        WEAPON_SPR[WEAPON_PISTOL] = paintWeaponPistol();
        WEAPON_SPR[WEAPON_SHOTGUN] = paintWeaponShotgun();
        WEAPON_SPR[WEAPON_CHAINGUN] = paintWeaponChaingun();
        WEAPON_SPR[WEAPON_ROCKET] = paintWeaponRocket();
        WEAPON_SPR[WEAPON_PLASMA] = paintWeaponPlasma();

        var s = sprNew(16, 16);
        MUZZLE_FLASH = s;
        sEllipse(s, 7.5, 7.5, 7.2, 6.4, C_LTGOLD);
        sEllipse(s, 7.5, 7.5, 4.6, 4.0, C_CREAM);
        sEllipse(s, 7.5, 7.5, 2.2, 2.0, C_WHITE);
        sRect(s, 7, 0, 8, 15, C_LTGOLD);
        sRect(s, 0, 7, 15, 8, C_LTGOLD);
    }
    buildWeaponSprites();


    // =========================================================================
    // 17. STATUS BAR FACE  (20 x 20) - reacts to health and to killing streaks
    // =========================================================================
    var FACE_W = 20, FACE_H = 20;
    var NUM_FACES = 7;
    var FACE_SPR = new Array(NUM_FACES);

    function paintFace(state) {
        var s = sprNew(FACE_W, FACE_H);
        var skin = (state >= 3) ? C_LEATHER : C_TAN;
        var skinD = (state >= 3) ? C_BROWN : C_LEATHER;
        var i;

        // skull / face block
        sEllipse(s, 9.5, 11.5, 6.4, 7.6, skin);
        sRect(s, 4, 11, 15, 16, skin);
        sEllipse(s, 9.5, 16.5, 4.6, 2.6, skinD);

        // hair
        sEllipse(s, 9.5, 6.4, 7.0, 5.0, C_DKBROWN);
        sRect(s, 3, 4, 16, 7, C_DKBROWN);
        sSet(s, 2, 7, C_DKBROWN); sSet(s, 17, 7, C_DKBROWN);
        sEllipse(s, 9.5, 5.2, 5.6, 3.0, C_BROWN);

        // eyes
        if (state === 5) {
            // dead - crossed out eyes
            sRect(s, 4, 9, 7, 12, C_WHITE);
            sRect(s, 12, 9, 15, 12, C_WHITE);
            for (i = 0; i < 3; i++) {
                sSet(s, 4 + i, 9 + i, C_BLACK); sSet(s, 6 - i, 9 + i, C_BLACK);
            }
            for (i = 0; i < 3; i++) {
                sSet(s, 12 + i, 9 + i, C_BLACK); sSet(s, 14 - i, 9 + i, C_BLACK);
            }
        } else {
            sRect(s, 4, 9, 7, 11, C_WHITE);
            sRect(s, 12, 9, 15, 11, C_WHITE);
            var py = (state >= 3) ? 10 : 10;
            sRect(s, 5, py, 6, py, (state === 6) ? C_RED : C_BLUE);
            sRect(s, 13, py, 14, py, (state === 6) ? C_RED : C_BLUE);
            sSet(s, 5, py - 1, C_BLACK); sSet(s, 13, py - 1, C_BLACK);
        }

        // brow - lowers as the marine gets angrier / more hurt
        var browY = (state >= 2) ? 7 : 8;
        if (state === 6) browY = 6;
        sRect(s, 4, browY, 7, browY, C_DKBROWN);
        sRect(s, 12, browY, 15, browY, C_DKBROWN);
        if (state === 6) {
            sSet(s, 4, browY + 1, C_DKBROWN);
            sSet(s, 15, browY + 1, C_DKBROWN);
        }

        // nose
        sRect(s, 9, 11, 10, 14, skinD);
        sSet(s, 9, 12, C_BROWN);

        // mouth
        if (state === 5) {
            sEllipse(s, 9.5, 16.5, 2.6, 1.8, C_BLACK);
        } else if (state === 6) {
            sRect(s, 6, 15, 13, 17, C_BLACK);
            sRect(s, 7, 15, 12, 15, C_WHITE);
            sRect(s, 7, 17, 12, 17, C_WHITE);
        } else if (state >= 2) {
            sRect(s, 6, 16, 13, 16, C_MAROON);
            sSet(s, 7, 16, C_BLACK); sSet(s, 10, 16, C_BLACK);
        } else {
            sRect(s, 7, 16, 12, 16, C_MAROON);
            sSet(s, 8, 15, C_MAROON); sSet(s, 11, 15, C_MAROON);
        }

        // blood overlay scaled by damage
        var blood = [0, 1, 2, 4, 6, 5, 0][state];
        for (i = 0; i < blood; i++) {
            var bx = 3 + FM.noise(14);
            sRect(s, bx, 3, bx, 3 + FM.noise(3), C_MAROON);
            if (i % 3 === 0) sSet(s, bx, 6, C_RED);
        }
        if (state === 3) {
            sRect(s, 7, 16, 12, 18, C_MAROON);
            sSet(s, 9, 18, C_RED);
        }

        return s;
    }

    function buildFaceSprites() {
        for (var i = 0; i < NUM_FACES; i++) FACE_SPR[i] = paintFace(i);
    }
    buildFaceSprites();

    // Face state is chosen from health, then overridden by a kill streak.
    function faceForPlayer(health, rampage) {
        if (health <= 0) return 5;
        if (rampage > 0) return 6;
        if (health >= 80) return 0;
        if (health >= 60) return 1;
        if (health >= 40) return 2;
        if (health >= 20) return 3;
        return 4;
    }


    // =========================================================================
    // 18. LEVEL / MAP SYSTEM
    // -------------------------------------------------------------------------
    //  Levels are described as lists of rectangular areas plus explicit doors,
    //  monster and item placements. This guarantees connectivity by
    //  construction and keeps each level a compact piece of data.
    //
    //  Area tuple : [x, y, w, h, wallTexture, floorPalette, ceilingPalette]
    // =========================================================================
    var MAP_W = 40, MAP_H = 32;
    var MAP_CELLS = MAP_W * MAP_H;

    var CELL_SOLID = 0, CELL_FLOOR = 1, CELL_DOOR = 2;

    var DOOR_NORMAL = 0, DOOR_BLUE = 1, DOOR_RED = 2, DOOR_YELLOW = 3, DOOR_SECRET = 4;

    function A(x, y, w, h, wall, flr, ceil) {
        return [x, y, w, h, wall, flr, ceil];
    }

    // -------------------------------------------------------------------------
    //  SKILL LEVELS (Doom style)
    // -------------------------------------------------------------------------
    var SKILL_NAME = [
        "I'M TOO YOUNG TO DIE",
        "HEY, NOT TOO ROUGH",
        "HURT ME PLENTY",
        "ULTRA-VIOLENCE",
        "NIGHTMARE!"
    ];
    //                              easy  norm  hard
    var SKILL_MONSTER_SKIP = [2, 1, 0, 0, 0];   // skip every Nth monster
    var SKILL_MONSTER_HP   = [0.7, 0.85, 1.0, 1.15, 1.6];
    var SKILL_MONSTER_SPD  = [0.8, 0.9, 1.0, 1.15, 1.45];
    var SKILL_DAMAGE       = [0.6, 0.8, 1.0, 1.3, 1.8];
    var SKILL_AMMO_SCALE   = [1.6, 1.3, 1.0, 0.85, 0.6];
    var SKILL_RESPAWN      = [0, 0, 0, 0, 1];

    // =========================================================================
    //  LEVEL 1 - TECH BASE
    // =========================================================================
    var LEVEL_1 = {
        name: "TECH BASE",
        par: 90,
        start: { x: 5.5, y: 5.5, a: 0 },
        areas: [
            //     x   y   w   h   wall        floor        ceiling
            A(2, 2, 8, 6, T_STONE, C_GRAY, C_DKGRAY),        // HANGAR
            A(14, 2, 8, 6, T_WOOD, C_BROWN, C_DKGRAY),        // STORAGE
            A(26, 2, 7, 6, T_METAL, C_DKGRAY, C_INK),         // ARMORY
            A(34, 2, 5, 7, T_COMP, C_NAVY, C_BLACK),          // CONTROL
            A(2, 11, 37, 7, T_MARBLE, C_LTGRAY, C_GRAY),      // CENTRAL HALL
            A(3, 21, 9, 8, T_TECH, C_DKGRAY, C_NAVY),         // COMPUTER LAB
            A(16, 21, 8, 8, T_BLOOD, C_MAROON, C_DKRED),      // BLOOD PIT
            A(28, 21, 10, 8, T_METAL, C_DKGREEN, C_BLACK),    // EXIT VAULT
            A(13, 28, 5, 3, T_SECRET, C_GOLD, C_BLACK),       // SECRET VAULT
            // corridors
            A(10, 4, 4, 1, T_STONE, C_GRAY, C_DKGRAY),
            A(22, 4, 4, 1, T_WOOD, C_BROWN, C_DKGRAY),
            A(33, 4, 1, 1, T_METAL, C_DKGRAY, C_INK),
            A(4, 8, 1, 3, T_STONE, C_GRAY, C_DKGRAY),
            A(37, 9, 1, 2, T_COMP, C_NAVY, C_BLACK),
            A(6, 18, 1, 3, T_TECH, C_DKGRAY, C_NAVY),
            A(19, 18, 1, 3, T_BLOOD, C_MAROON, C_DKRED),
            A(32, 18, 1, 3, T_METAL, C_DKGREEN, C_BLACK),
            A(12, 24, 4, 1, T_TECH, C_DKGRAY, C_NAVY),
            A(12, 29, 1, 1, T_TECH, C_DKGRAY, C_NAVY)
        ],
        doors: [
            [11, 4, DOOR_NORMAL],
            [23, 4, DOOR_BLUE],       // blue keycard guards the ARMORY
            [4, 9, DOOR_NORMAL],
            [37, 9, DOOR_NORMAL],
            [6, 19, DOOR_NORMAL],
            [19, 19, DOOR_RED],       // red keycard guards the BLOOD PIT
            [32, 19, DOOR_YELLOW],    // yellow keycard guards the EXIT VAULT
            [13, 24, DOOR_NORMAL],
            [12, 29, DOOR_SECRET]     // hidden route into the SECRET VAULT
        ],
        monsters: [
            [7.5, 3.5, MON_ZOMBIE], [5.5, 6.5, MON_ZOMBIE],
            [16.5, 3.5, MON_ZOMBIE], [20.5, 6.5, MON_SHOTGUN],
            [28.5, 3.5, MON_SHOTGUN], [30.5, 6.5, MON_IMP],
            [36.5, 4.5, MON_SHOTGUN], [37.5, 7.5, MON_ZOMBIE],
            [10.5, 14.5, MON_IMP], [28.5, 16.5, MON_IMP],
            [20.5, 12.5, MON_ZOMBIE], [6.5, 16.5, MON_ZOMBIE],
            [5.5, 23.5, MON_IMP], [10.5, 26.5, MON_IMP],
            [18.5, 24.5, MON_DEMON], [21.5, 26.5, MON_CACO],
            [30.5, 24.5, MON_DEMON], [35.5, 26.5, MON_IMP],
            [14.5, 30.5, MON_ZOMBIE]
        ],
        items: [
            [4.5, 3.5, IT_HEALTH_SMALL], [6.5, 6.5, IT_CLIP],
            [18.5, 5.5, IT_KEY_BLUE], [16.5, 6.5, IT_SHELLS],
            [20.5, 3.5, IT_HEALTH_MED],
            [28.5, 2.5, IT_W_SHOTGUN], [30.5, 2.5, IT_SHELLS],
            [29.5, 6.5, IT_AMMOBOX],
            [35.5, 7.5, IT_ARMOR],
            [2.5, 14.5, IT_HEALTH_MED], [34.5, 13.5, IT_SHELLS],
            [20.5, 17.5, IT_ARMOR_BONUS],
            [4.5, 27.5, IT_W_CHAINGUN], [5.5, 22.5, IT_KEY_RED],
            [9.5, 22.5, IT_CELL], [8.5, 27.5, IT_HEALTH_MED],
            [20.5, 22.5, IT_KEY_YELLOW], [17.5, 27.5, IT_BERSERK],
            [22.5, 27.5, IT_W_ROCKET],
            [30.5, 21.5, IT_ARMOR], [33.5, 22.5, IT_EXIT],
            [36.5, 27.5, IT_SHELLS],
            [14.5, 29.5, IT_ROCKET_AMMO], [16.5, 29.5, IT_SOULSPHERE]
        ]
    };


    // =========================================================================
    //  LEVEL 2 - SLIME REFINERY
    // =========================================================================
    var LEVEL_2 = {
        name: "SLIME REFINERY",
        par: 140,
        start: { x: 5.5, y: 26.5, a: -1.5707963 },
        areas: [
            A(2, 22, 9, 8, T_BRICK, C_BROWN, C_DKGRAY),        // RECEIVING
            A(2, 2, 10, 8, T_RUST, C_DKGRAY, C_INK),           // REFINERY
            A(15, 2, 9, 7, T_GRATE, C_DKGRAY, C_BLACK),        // PUMP ROOM
            A(27, 2, 11, 7, T_HAZARD, C_GOLD, C_DKGRAY),       // STORAGE
            A(2, 12, 36, 6, T_SUPPORT, C_GRAY, C_DKGRAY),      // CATWALK
            A(14, 21, 10, 9, T_SLIME, C_DKGREEN, C_DKGREEN),   // SLIME PIT
            A(26, 20, 12, 10, T_METAL, C_DKGRAY, C_NAVY),      // REACTOR
            // corridors
            A(3, 10, 1, 2, T_RUST, C_DKGRAY, C_INK),
            A(19, 9, 1, 3, T_GRATE, C_DKGRAY, C_BLACK),
            A(32, 9, 1, 3, T_HAZARD, C_GOLD, C_DKGRAY),
            A(5, 18, 1, 4, T_BRICK, C_BROWN, C_DKGRAY),
            A(18, 18, 1, 3, T_SLIME, C_DKGREEN, C_DKGREEN),
            A(31, 18, 1, 2, T_METAL, C_DKGRAY, C_NAVY),
            A(11, 25, 4, 2, T_SLIME, C_DKGREEN, C_DKGREEN),
            A(24, 25, 3, 2, T_METAL, C_DKGRAY, C_NAVY)
        ],
        doors: [
            [3, 10, DOOR_NORMAL],
            [19, 10, DOOR_BLUE],
            [32, 10, DOOR_NORMAL],
            [5, 19, DOOR_NORMAL],
            [18, 19, DOOR_RED],
            [31, 18, DOOR_YELLOW]
        ],
        monsters: [
            [5.5, 4.5, MON_IMP], [9.5, 3.5, MON_IMP],
            [4.5, 8.5, MON_SHOTGUN], [10.5, 7.5, MON_ZOMBIE],
            [17.5, 3.5, MON_SHOTGUN], [21.5, 5.5, MON_IMP],
            [19.5, 7.5, MON_DEMON],
            [29.5, 3.5, MON_ZOMBIE], [34.5, 4.5, MON_IMP],
            [36.5, 7.5, MON_DEMON], [30.5, 7.5, MON_SHOTGUN],
            [8.5, 13.5, MON_IMP], [16.5, 16.5, MON_IMP],
            [25.5, 13.5, MON_CACO], [34.5, 16.5, MON_IMP],
            [29.5, 14.5, MON_ZOMBIE],
            [4.5, 24.5, MON_ZOMBIE], [8.5, 28.5, MON_SHOTGUN],
            [16.5, 23.5, MON_DEMON], [21.5, 27.5, MON_DEMON],
            [19.5, 24.5, MON_CACO], [15.5, 28.5, MON_IMP],
            [28.5, 22.5, MON_BARON], [35.5, 27.5, MON_IMP],
            [33.5, 22.5, MON_CACO], [37.5, 24.5, MON_SHOTGUN]
        ],
        items: [
            [3.5, 3.5, IT_HEALTH_SMALL], [7.5, 7.5, IT_CLIP],
            [2.5, 8.5, IT_KEY_BLUE], [10.5, 2.5, IT_SHELLS],
            [16.5, 7.5, IT_HEALTH_MED], [22.5, 3.5, IT_SHELLS],
            [20.5, 2.5, IT_KEY_RED], [23.5, 7.5, IT_AMMOBOX],
            [28.5, 7.5, IT_ARMOR], [36.5, 2.5, IT_W_CHAINGUN],
            [33.5, 7.5, IT_BELT], [27.5, 2.5, IT_HEALTH_MED],
            [4.5, 15.5, IT_HEALTH_SMALL], [22.5, 12.5, IT_ARMOR_BONUS],
            [36.5, 17.5, IT_SHELLS], [12.5, 17.5, IT_AMMOBOX],
            [3.5, 22.5, IT_HEALTH_SMALL], [10.5, 29.5, IT_ARMOR],
            [17.5, 22.5, IT_KEY_YELLOW], [21.5, 22.5, IT_BERSERK],
            [15.5, 22.5, IT_W_ROCKET], [22.5, 28.5, IT_ROCKET_AMMO],
            [18.5, 28.5, IT_SOULSPHERE],
            [27.5, 21.5, IT_CELL], [36.5, 20.5, IT_W_PLASMA],
            [37.5, 29.5, IT_CELL], [34.5, 29.5, IT_HEALTH_MED],
            [31.5, 24.5, IT_EXIT]
        ]
    };


    // =========================================================================
    //  LEVEL 3 - HELL'S CORE
    // =========================================================================
    var LEVEL_3 = {
        name: "HELL'S CORE",
        par: 180,
        start: { x: 6.5, y: 28.5, a: -2.3561945 },
        areas: [
            A(2, 25, 7, 6, T_GORE, C_MAROON, C_BLACK),         // INFERNO ENTRANCE
            A(2, 14, 36, 7, T_BLOOD, C_MAROON, C_DKRED),       // BLOOD HALL
            A(12, 2, 16, 8, T_SKULL, C_MAROON, C_DKRED),       // CATHEDRAL
            A(30, 2, 8, 8, T_FLESH, C_DKRED, C_BLACK),         // GORE NEST
            A(2, 2, 8, 8, T_BONE, C_LTGRAY, C_DKRED),          // CRIMSON VAULT
            A(10, 23, 12, 8, T_MOSS, C_DKGREEN, C_BLACK),      // FIRE PIT
            A(24, 24, 8, 7, T_EXIT, C_DKGREEN, C_BLACK),       // THE CORE
            A(33, 25, 5, 5, T_SECRET, C_GOLD, C_BLACK),        // SECRET VAULT
            // corridors
            A(5, 21, 1, 4, T_GORE, C_MAROON, C_BLACK),
            A(19, 21, 1, 2, T_MOSS, C_DKGREEN, C_BLACK),
            A(27, 21, 1, 3, T_EXIT, C_DKGREEN, C_BLACK),
            A(4, 10, 1, 4, T_BONE, C_LTGRAY, C_DKRED),
            A(19, 10, 1, 4, T_SKULL, C_MAROON, C_DKRED),
            A(33, 10, 1, 4, T_FLESH, C_DKRED, C_BLACK),
            A(22, 27, 2, 1, T_MOSS, C_DKGREEN, C_BLACK),
            A(32, 27, 1, 1, T_SECRET, C_GOLD, C_BLACK)
        ],
        doors: [
            [5, 22, DOOR_NORMAL],
            [19, 21, DOOR_NORMAL],
            [27, 22, DOOR_YELLOW],
            [4, 11, DOOR_NORMAL],
            [19, 11, DOOR_BLUE],
            [33, 11, DOOR_RED],
            [32, 27, DOOR_SECRET]
        ],
        monsters: [
            [3.5, 3.5, MON_IMP], [7.5, 4.5, MON_DEMON], [5.5, 8.5, MON_CACO],
            [14.5, 4.5, MON_DEMON], [20.5, 3.5, MON_CACO],
            [25.5, 5.5, MON_BARON], [17.5, 8.5, MON_IMP],
            [23.5, 8.5, MON_IMP], [21.5, 6.5, MON_SHOTGUN],
            [32.5, 3.5, MON_BARON], [36.5, 6.5, MON_CACO],
            [30.5, 8.5, MON_DEMON],
            [6.5, 16.5, MON_IMP], [13.5, 18.5, MON_DEMON],
            [22.5, 15.5, MON_CACO], [30.5, 18.5, MON_IMP],
            [35.5, 15.5, MON_BARON], [10.5, 19.5, MON_SHOTGUN],
            [26.5, 16.5, MON_ZOMBIE], [36.5, 19.5, MON_SHOTGUN],
            [4.5, 28.5, MON_ZOMBIE], [7.5, 26.5, MON_IMP],
            [12.5, 25.5, MON_DEMON], [19.5, 28.5, MON_DEMON],
            [15.5, 29.5, MON_CACO], [11.5, 29.5, MON_IMP],
            [20.5, 24.5, MON_BARON],
            [26.5, 26.5, MON_BARON], [29.5, 29.5, MON_CACO],
            [25.5, 29.5, MON_DEMON],
            [35.5, 27.5, MON_BARON], [36.5, 29.5, MON_CACO]
        ],
        items: [
            [3.5, 8.5, IT_ARMOR], [8.5, 2.5, IT_HEALTH_MED], [6.5, 5.5, IT_SHELLS],
            [13.5, 2.5, IT_HEALTH_MED], [19.5, 2.5, IT_W_ROCKET],
            [26.5, 2.5, IT_ARMOR], [16.5, 6.5, IT_BERSERK],
            [24.5, 6.5, IT_BELT], [21.5, 8.5, IT_KEY_RED],
            [31.5, 2.5, IT_KEY_YELLOW], [36.5, 2.5, IT_W_PLASMA],
            [34.5, 8.5, IT_CELL], [31.5, 6.5, IT_SOULSPHERE],
            [4.5, 15.5, IT_KEY_BLUE], [9.5, 17.5, IT_HEALTH_SMALL],
            [15.5, 15.5, IT_SHELLS], [27.5, 17.5, IT_AMMOBOX],
            [33.5, 16.5, IT_HEALTH_MED], [20.5, 20.5, IT_ARMOR_BONUS],
            [36.5, 20.5, IT_ROCKET_AMMO], [3.5, 20.5, IT_CELL],
            [3.5, 26.5, IT_HEALTH_SMALL], [6.5, 30.5, IT_CLIP],
            [11.5, 24.5, IT_ROCKET_AMMO], [17.5, 24.5, IT_HEALTH_MED],
            [21.5, 29.5, IT_CELL], [13.5, 30.5, IT_BERSERK],
            [25.5, 24.5, IT_HEALTH_MED], [30.5, 24.5, IT_SHELLS],
            [27.5, 26.5, IT_EXIT],
            [34.5, 25.5, IT_SOULSPHERE], [36.5, 25.5, IT_ARMOR]
        ]
    };

    var LEVELS = [LEVEL_1, LEVEL_2, LEVEL_3];
    var NUM_LEVELS = 3;


    // =========================================================================
    // 19. WORLD STATE / LEVEL LOADER
    // =========================================================================
    var World = {
        loaded: false,
        def: null,
        levelIndex: 0,
        skill: 2,

        map: null,          // CELL_SOLID / CELL_FLOOR / CELL_DOOR per cell
        wallTex: null,      // texture id used when this cell is solid
        floorPal: null,     // palette index of the floor of this cell
        ceilPal: null,      // palette index of the ceiling of this cell
        doorAt: null,       // Int16Array : cell -> door index (-1 when none)
        secretId: null,     // Uint8Array : cell -> secret area id + 1 (0 = none)

        doors: [],
        monsterSpawns: [],
        itemSpawns: [],
        secretFound: null,  // one flag per secret area

        startX: 0, startY: 0, startAngle: 0,
        name: "",
        par: 0,
        totalMonsters: 0, totalItems: 0, totalSecrets: 0
    };

    var DIR8X = [0, 0, -1, 1, -1, 1, -1, 1];
    var DIR8Y = [-1, 1, 0, 0, -1, -1, 1, 1];

    function cellAt(cx, cy) {
        if (cx < 0 || cy < 0 || cx >= MAP_W || cy >= MAP_H) return CELL_SOLID;
        return World.map[cy * MAP_W + cx];
    }

    // Solid test used by collision, raycasting and monster pathing.
    function solidAt(cx, cy) {
        if (cx < 0 || cy < 0 || cx >= MAP_W || cy >= MAP_H) return true;
        var i = cy * MAP_W + cx;
        var c = World.map[i];
        if (c === CELL_SOLID) return true;
        if (c === CELL_DOOR) {
            var d = World.doors[World.doorAt[i]];
            return d.openness < 0.72;
        }
        return false;
    }

    // Solid test that ignores doors (used for line of sight checks).
    function blocksSight(cx, cy) {
        if (cx < 0 || cy < 0 || cx >= MAP_W || cy >= MAP_H) return true;
        var c = World.map[cy * MAP_W + cx];
        if (c === CELL_SOLID) return true;
        if (c === CELL_DOOR) return World.doors[World.doorAt[cy * MAP_W + cx]].openness < 0.6;
        return false;
    }

    function doorTexture(kind) {
        if (kind === DOOR_BLUE) return T_DOOR_B;
        if (kind === DOOR_RED) return T_DOOR_R;
        if (kind === DOOR_YELLOW) return T_DOOR_Y;
        if (kind === DOOR_SECRET) return T_SECRET;
        return T_DOOR;
    }

    function doorNeedsKey(kind) {
        return (kind === DOOR_BLUE || kind === DOOR_RED || kind === DOOR_YELLOW);
    }


    // -------------------------------------------------------------------------
    //  Build the grids for a level. Called once per level start.
    // -------------------------------------------------------------------------
    function World_init(levelIndex, skill) {
        var def = LEVELS[levelIndex];
        World.def = def;
        World.levelIndex = levelIndex;
        World.skill = skill;
        World.name = def.name;
        World.par = def.par;

        var i, x, y, a, ar;
        World.map = new Uint8Array(MAP_CELLS);
        World.wallTex = new Uint8Array(MAP_CELLS);
        World.floorPal = new Uint8Array(MAP_CELLS);
        World.ceilPal = new Uint8Array(MAP_CELLS);
        World.secretId = new Uint8Array(MAP_CELLS);
        World.doorAt = new Int16Array(MAP_CELLS);
        var regionTex = new Uint8Array(MAP_CELLS);

        for (i = 0; i < MAP_CELLS; i++) {
            World.map[i] = CELL_SOLID;
            World.wallTex[i] = T_STONE_D;
            World.floorPal[i] = C_DKGRAY;
            World.ceilPal[i] = C_INK;
            World.doorAt[i] = -1;
            regionTex[i] = T_STONE_D;
        }

        // ---- carve every room and corridor out of the solid rock -----------
        var secretAreas = 0;
        for (a = 0; a < def.areas.length; a++) {
            ar = def.areas[a];
            var isSecret = (ar[4] === T_SECRET);
            if (isSecret) secretAreas++;
            var secretTag = isSecret ? secretAreas : 0;
            for (y = ar[1]; y < ar[1] + ar[3]; y++) {
                if (y < 0 || y >= MAP_H) continue;
                for (x = ar[0]; x < ar[0] + ar[2]; x++) {
                    if (x < 0 || x >= MAP_W) continue;
                    i = y * MAP_W + x;
                    World.map[i] = CELL_FLOOR;
                    World.floorPal[i] = ar[5];
                    World.ceilPal[i] = ar[6];
                    regionTex[i] = ar[4];
                    World.secretId[i] = secretTag;
                }
            }
        }
        World.totalSecrets = secretAreas;
        World.secretFound = new Uint8Array(secretAreas > 0 ? secretAreas : 1);

        // ---- give every solid cell the texture of the area it borders ------
        for (i = 0; i < MAP_CELLS; i++) {
            if (World.map[i] !== CELL_SOLID) continue;
            x = i % MAP_W;
            y = (i / MAP_W) | 0;
            var tex = -1;
            for (var k = 0; k < 8 && tex < 0; k++) {
                var nx = x + DIR8X[k], ny = y + DIR8Y[k];
                if (nx < 0 || ny < 0 || nx >= MAP_W || ny >= MAP_H) continue;
                var ni = ny * MAP_W + nx;
                if (World.map[ni] === CELL_FLOOR) tex = regionTex[ni];
            }
            if (tex > 0) World.wallTex[i] = tex;
        }

        // ---- doors -----------------------------------------------------------
        World.doors = [];
        for (a = 0; a < def.doors.length; a++) {
            var dd = def.doors[a];
            x = dd[0]; y = dd[1];
            i = y * MAP_W + x;
            World.map[i] = CELL_DOOR;
            World.wallTex[i] = doorTexture(dd[2]);
            World.doorAt[i] = World.doors.length;
            World.doors.push({
                x: x, y: y,
                cx: x + 0.5, cy: y + 0.5,
                kind: dd[2],
                state: 0,           // 0 closed, 1 opening, 2 open, 3 closing
                openness: 0,
                timer: 0,
                locked: doorNeedsKey(dd[2]),
                tried: 0
            });
        }

        // ---- entity spawn tables --------------------------------------------
        var skip = SKILL_MONSTER_SKIP[skill];
        World.monsterSpawns = [];
        for (a = 0; a < def.monsters.length; a++) {
            if (skip > 1 && (a % skip) === (skip - 1)) continue;
            World.monsterSpawns.push(def.monsters[a]);
        }
        World.itemSpawns = [];
        for (a = 0; a < def.items.length; a++) World.itemSpawns.push(def.items[a]);

        World.totalMonsters = World.monsterSpawns.length;
        World.totalItems = World.itemSpawns.length;

        World.startX = def.start.x;
        World.startY = def.start.y;
        World.startAngle = def.start.a;
        World.loaded = true;
    }

    // Frees the grids so the next level starts from a clean heap.
    function World_free() {
        World.map = null;
        World.wallTex = null;
        World.floorPal = null;
        World.ceilPal = null;
        World.doorAt = null;
        World.secretId = null;
        World.secretFound = null;
        World.doors = [];
        World.monsterSpawns = [];
        World.itemSpawns = [];
        World.loaded = false;
        try { if (typeof System !== "undefined" && System.collectGarbage) System.collectGarbage(); } catch (e) { }
    }


    // =========================================================================
    // 20. ENTITY POOL  (struct of arrays)
    // -------------------------------------------------------------------------
    //  The ESP32 heap is tiny, so entities are NOT JavaScript objects: every
    //  attribute lives in a fixed capacity typed array and the slot index is
    //  the handle. A 64 entity pool costs about 3 KB instead of tens of KB.
    // =========================================================================
    var MAX_ENT = 64;

    var ET_NONE = 0, ET_MONSTER = 1, ET_ITEM = 2, ET_PROJECTILE = 3, ET_PUFF = 4;

    // monster AI states
    var MS_IDLE = 0, MS_CHASE = 1, MS_ATTACK = 2, MS_PAIN = 3;
    var MS_DYING = 4, MS_DEAD = 5;

    var E_TY, E_X, E_Y, E_Z, E_VX, E_VY, E_W, E_H, E_RAD;
    var E_HP, E_DMG, E_LIFE, E_MLIFE, E_BOB, E_MDIR, E_MTIME, E_CD, E_PAIN, E_TT;
    var E_ST, E_ANIM, E_MON, E_AFR, E_WAKE, E_BLOOD, E_GLOW, E_FP, E_HIT;
    var E_GRUDGE, E_OWN, E_SPR;

    var Entities = { aliveMonsters: 0, count: 0 };

    function Entities_init() {
        E_TY = new Uint8Array(MAX_ENT);
        E_X = new Float32Array(MAX_ENT);
        E_Y = new Float32Array(MAX_ENT);
        E_Z = new Float32Array(MAX_ENT);
        E_VX = new Float32Array(MAX_ENT);
        E_VY = new Float32Array(MAX_ENT);
        E_W = new Float32Array(MAX_ENT);
        E_H = new Float32Array(MAX_ENT);
        E_RAD = new Float32Array(MAX_ENT);
        E_HP = new Float32Array(MAX_ENT);
        E_DMG = new Float32Array(MAX_ENT);
        E_LIFE = new Float32Array(MAX_ENT);
        E_MLIFE = new Float32Array(MAX_ENT);
        E_BOB = new Float32Array(MAX_ENT);
        E_MDIR = new Float32Array(MAX_ENT);
        E_MTIME = new Float32Array(MAX_ENT);
        E_CD = new Float32Array(MAX_ENT);
        E_PAIN = new Float32Array(MAX_ENT);
        E_TT = new Float32Array(MAX_ENT);
        E_ST = new Uint8Array(MAX_ENT);
        E_ANIM = new Uint8Array(MAX_ENT);
        E_MON = new Uint8Array(MAX_ENT);
        E_AFR = new Uint8Array(MAX_ENT);
        E_WAKE = new Uint8Array(MAX_ENT);
        E_BLOOD = new Uint8Array(MAX_ENT);
        E_GLOW = new Uint8Array(MAX_ENT);
        E_FP = new Uint8Array(MAX_ENT);
        E_HIT = new Uint8Array(MAX_ENT);
        E_GRUDGE = new Int8Array(MAX_ENT);
        E_OWN = new Int8Array(MAX_ENT);
        E_SPR = new Array(MAX_ENT);
        Entities_clear();
    }

    function Entities_clear() {
        var i;
        for (i = 0; i < MAX_ENT; i++) {
            E_TY[i] = ET_NONE;
            E_SPR[i] = null;
        }
        Entities.aliveMonsters = 0;
        Entities.count = 0;
    }

    function entAlloc() {
        var i;
        for (i = 0; i < MAX_ENT; i++) {
            if (E_TY[i] !== ET_NONE) continue;
            E_X[i] = 0; E_Y[i] = 0; E_Z[i] = 0; E_VX[i] = 0; E_VY[i] = 0;
            E_HP[i] = 0; E_DMG[i] = 0; E_LIFE[i] = 0; E_MLIFE[i] = 0;
            E_MDIR[i] = 0; E_MTIME[i] = 0; E_CD[i] = 0; E_PAIN[i] = 0;
            E_TT[i] = 0; E_ST[i] = 0; E_ANIM[i] = 0; E_AFR[i] = 0;
            E_WAKE[i] = 0; E_GLOW[i] = 0; E_FP[i] = 0; E_HIT[i] = 0;
            E_GRUDGE[i] = -1; E_OWN[i] = -1;
            E_SPR[i] = null;
            E_BLOOD[i] = C_RED;
            E_BOB[i] = FM.random() * 6.283;
            return i;
        }
        return -1;
    }

    function entKill(i) {
        E_TY[i] = ET_NONE;
        E_SPR[i] = null;
        E_GRUDGE[i] = -1;
    }

    // =========================================================================
    // 21. MONSTER STATISTICS
    // =========================================================================
    //                     zomb  shotgun  imp   demon  caco   baron
    var MON_HP       = [20,   30,     60,   150,   400,   1000];
    var MON_SPEED    = [0.95, 0.95,   1.15, 1.65,  0.95,  1.10];
    var MON_RADIUS   = [0.30, 0.32,   0.34, 0.46,  0.48,  0.48];
    var MON_HEIGHT   = [0.74, 0.76,   0.80, 0.82,  0.86,  0.96];
    var MON_WIDTH    = [0.62, 0.64,   0.68, 0.88,  0.92,  0.94];
    var MON_FLOATZ   = [0.00, 0.00,   0.00, 0.00,  0.42,  0.00];
    var MON_COOLDOWN = [1500, 1900,   1500, 900,   1500,  1300];
    var MON_DMG_LO   = [2,    4,      3,    6,     10,    14];
    var MON_DMG_HI   = [5,    10,     9,    20,    18,    26];
    var MON_MELEE    = [0,    0,      1,    1,     0,     1];
    var MON_RANGED   = [1,    1,      1,    0,     1,     1];
    var MON_PAIN     = [0.55, 0.55,   0.45, 0.25,  0.30,  0.15];
    var MON_SIGHT    = [13,   13,     14,    12,    16,    15];
    var MON_SCORE    = [10,   20,     50,    80,    150,   250];


    // =========================================================================
    // 22. SPAWNERS
    // =========================================================================
    function spawnMonster(type, x, y, skill) {
        var i = entAlloc();
        if (i < 0) return -1;
        E_TY[i] = ET_MONSTER;
        E_MON[i] = type;
        E_X[i] = x; E_Y[i] = y; E_Z[i] = MON_FLOATZ[type];
        E_W[i] = MON_WIDTH[type];
        E_H[i] = MON_HEIGHT[type];
        E_RAD[i] = MON_RADIUS[type];
        E_HP[i] = Math.round(MON_HP[type] * SKILL_MONSTER_HP[skill]);
        E_BLOOD[i] = MON_BLOOD[type];
        E_SPR[i] = MON_SPR[type][0];
        E_ST[i] = MS_IDLE;
        E_CD[i] = 300 + FM.randInt(0, 700);
        return i;
    }

    function spawnItem(kind, x, y) {
        var i = entAlloc();
        if (i < 0) return -1;
        E_TY[i] = ET_ITEM;
        E_MON[i] = kind;
        E_X[i] = x; E_Y[i] = y; E_Z[i] = 0;
        E_W[i] = 0.46; E_H[i] = 0.46;
        E_RAD[i] = ITEM_RADIUS[kind];
        E_SPR[i] = ITEM_SPR[kind];
        E_GLOW[i] = (kind === IT_SOULSPHERE || kind === IT_EXIT ||
            kind === IT_KEY_BLUE || kind === IT_KEY_RED || kind === IT_KEY_YELLOW) ? 1 : 0;
        return i;
    }

    var PROJ_FIREBALL = 0, PROJ_PLASMA = 1, PROJ_ROCKET = 2;

    function spawnProjectile(x, y, z, vx, vy, dmg, kind, fromPlayer, ownerIdx) {
        var i = entAlloc();
        if (i < 0) return -1;
        E_TY[i] = ET_PROJECTILE;
        E_X[i] = x; E_Y[i] = y; E_Z[i] = z;
        E_VX[i] = vx; E_VY[i] = vy;
        E_DMG[i] = dmg;
        E_MON[i] = kind;
        E_FP[i] = fromPlayer ? 1 : 0;
        E_OWN[i] = (ownerIdx === undefined) ? -1 : ownerIdx;
        E_LIFE[i] = 6.0;
        if (kind === PROJ_FIREBALL) { E_SPR[i] = SPR_FIREBALL; E_W[i] = 0.34; E_H[i] = 0.34; E_RAD[i] = 0.12; }
        else if (kind === PROJ_PLASMA) { E_SPR[i] = SPR_PLASMA; E_W[i] = 0.32; E_H[i] = 0.32; E_RAD[i] = 0.12; }
        else { E_SPR[i] = SPR_ROCKET; E_W[i] = 0.30; E_H[i] = 0.44; E_RAD[i] = 0.16; }
        return i;
    }

    // Count live particles, optionally only those shorter than maxLife.
    function countPuffs(shortOnes) {
        var n = 0, i;
        for (i = 0; i < MAX_ENT; i++) {
            if (E_TY[i] !== ET_PUFF) continue;
            if (shortOnes && E_MLIFE[i] >= 0.4) continue;
            n++;
        }
        return n;
    }

    function spawnPuff(x, y, z) {
        if (countPuffs(true) > MAX_PUFF) return -1;
        var i = entAlloc();
        if (i < 0) return -1;
        E_TY[i] = ET_PUFF;
        E_X[i] = x; E_Y[i] = y; E_Z[i] = z;
        E_W[i] = 0.26; E_H[i] = 0.26;
        E_SPR[i] = SPR_PUFF;
        E_LIFE[i] = 0.22; E_MLIFE[i] = 0.22;
        return i;
    }

    function spawnBlood(x, y, z, col) {
        if (countPuffs(true) > MAX_BLOOD) return -1;
        var i = entAlloc();
        if (i < 0) return -1;
        E_TY[i] = ET_PUFF;
        E_X[i] = x; E_Y[i] = y; E_Z[i] = z;
        E_W[i] = 0.22; E_H[i] = 0.22;
        E_SPR[i] = SPR_BLOOD;
        E_BLOOD[i] = col;
        E_LIFE[i] = 0.30; E_MLIFE[i] = 0.30;
        return i;
    }

    // Sprite set lookup: index = view * 3 + frame
    function monSprite(type, view, frame) {
        if (view < 0) view = 0; else if (view > 2) view = 2;
        if (frame < 0) frame = 0; else if (frame > 2) frame = 2;
        return MON_SPR[type][view * 3 + frame];
    }


    // =========================================================================
    // 23. COLLISION & LINE OF SIGHT HELPERS
    // =========================================================================
    function spotFree(x, y, radius) {
        if (solidAt(x | 0, y | 0)) return false;
        if (radius <= 0) return true;
        var r = radius * 0.9;
        if (solidAt((x - r) | 0, y | 0)) return false;
        if (solidAt((x + r) | 0, y | 0)) return false;
        if (solidAt(x | 0, (y - r) | 0)) return false;
        if (solidAt(x | 0, (y + r) | 0)) return false;
        if (solidAt((x - r) | 0, (y - r) | 0)) return false;
        if (solidAt((x + r) | 0, (y - r) | 0)) return false;
        if (solidAt((x - r) | 0, (y + r) | 0)) return false;
        if (solidAt((x + r) | 0, (y + r) | 0)) return false;
        return true;
    }

    // Move a thing with wall sliding. Returns true when anything moved.
    function moveSlideXY(px, py, dx, dy, radius) {
        if (spotFree(px + dx, py + dy, radius)) return 3;
        var m = 0;
        if (dx !== 0 && spotFree(px + dx, py, radius)) m |= 1;
        if (dy !== 0 && spotFree(px, py + dy, radius)) m |= 2;
        return m;
    }

    // Stepped ray check used by monster sight and hitscan traces.
    function lineOfSight(x1, y1, x2, y2) {
        var dx = x2 - x1, dy = y2 - y1;
        var d = FM.sqrt(dx * dx + dy * dy);
        if (d < 0.001) return true;
        var steps = Math.ceil(d / 0.25);
        var sx = dx / steps, sy = dy / steps;
        var x = x1, y = y1;
        for (var i = 0; i < steps; i++) {
            x += sx; y += sy;
            if (blocksSight(x | 0, y | 0)) return false;
        }
        return true;
    }

    // Nearest live monster whose body overlaps the circle. -1 when none.
    function monsterNear(x, y, radius, ignore) {
        var i, dx, dy, r, rr;
        for (i = 0; i < MAX_ENT; i++) {
            if (E_TY[i] !== ET_MONSTER) continue;
            if (i === ignore) continue;
            if (E_ST[i] === MS_DYING || E_ST[i] === MS_DEAD) continue;
            dx = E_X[i] - x; dy = E_Y[i] - y;
            r = E_RAD[i] + radius;
            rr = r * r;
            if (dx * dx + dy * dy < rr) return i;
        }
        return -1;
    }

    // =========================================================================
    // 24. PROJECTILE / PARTICLE UPDATE
    // =========================================================================
    function updateProjectiles(dt) {
        var i, nx, ny, dx, dy, hit;
        for (i = 0; i < MAX_ENT; i++) {
            if (E_TY[i] !== ET_PROJECTILE) continue;

            nx = E_X[i] + E_VX[i] * dt;
            ny = E_Y[i] + E_VY[i] * dt;

            if (solidAt(nx | 0, ny | 0)) {
                projectileImpact(i, E_X[i], E_Y[i]);
                entKill(i);
                continue;
            }
            E_X[i] = nx; E_Y[i] = ny;

            if (!E_FP[i]) {
                // enemy shot - test against the marine
                dx = E_X[i] - Player.x; dy = E_Y[i] - Player.y;
                if (dx * dx + dy * dy < 0.09 &&
                    E_Z[i] > Player.z - 0.25 && E_Z[i] < Player.z + PLAYER_EYE + 0.4) {
                    Player_damage(E_DMG[i]);
                    projectileImpact(i, E_X[i], E_Y[i]);
                    entKill(i);
                    continue;
                }
            } else {
                hit = monsterNear(E_X[i], E_Y[i], E_RAD[i] + 0.06, -1);
                if (hit >= 0) {
                    damageMonster(hit, E_DMG[i], -1);
                    projectileImpact(i, E_X[i], E_Y[i]);
                    entKill(i);
                    continue;
                }
            }

            E_LIFE[i] -= dt;
            if (E_LIFE[i] <= 0) {
                projectileImpact(i, E_X[i], E_Y[i]);
                entKill(i);
            }
        }
    }

    function projectileImpact(i, x, y) {
        var k, t, d, pd;
        if (E_MON[i] === PROJ_ROCKET) {
            Play_sound(SND_ROCKET_HIT);
            for (k = 0; k < MAX_ENT; k++) {
                if (E_TY[k] !== ET_MONSTER) continue;
                if (E_ST[k] === MS_DEAD || E_ST[k] === MS_DYING) continue;
                d = dist2d(E_X[k], E_Y[k], x, y);
                if (d < 2.2) damageMonster(k, E_DMG[i] * (1 - d / 2.6), -1);
            }
            pd = dist2d(Player.x, Player.y, x, y);
            if (pd < 2.2) Player_damage(Math.round(18 * (1 - pd / 2.6)));
            for (k = 0; k < 6; k++) {
                spawnPuff(x + (FM.random() - 0.5) * 0.6,
                    y + (FM.random() - 0.5) * 0.6,
                    E_Z[i] + (FM.random() - 0.5) * 0.5);
            }
            Shake(5);
        } else {
            Play_sound(SND_IMPACT);
            for (k = 0; k < 3; k++) {
                spawnPuff(x + (FM.random() - 0.5) * 0.25,
                    y + (FM.random() - 0.5) * 0.25, E_Z[i]);
            }
        }
    }

    function updateParticles(dt) {
        var i;
        for (i = 0; i < MAX_ENT; i++) {
            if (E_TY[i] !== ET_PUFF) continue;
            E_LIFE[i] -= dt;
            if (E_LIFE[i] <= 0) entKill(i);
        }
    }


    // =========================================================================
    // 25. MONSTER AI
    // -------------------------------------------------------------------------
    //    IDLE -> CHASE -> ATTACK -> CHASE ... with PAIN interrupts and a
    //    DYING -> DEAD sequence that leaves a corpse behind.
    //  Monsters also fight each other when one damages another (infighting).
    // =========================================================================

    // Wake every monster that can hear a loud noise at (x, y).
    function alertMonsters(x, y, radius) {
        var i, dx, dy, r2 = radius * radius;
        for (i = 0; i < MAX_ENT; i++) {
            if (E_TY[i] !== ET_MONSTER || E_WAKE[i]) continue;
            if (E_ST[i] === MS_DYING || E_ST[i] === MS_DEAD) continue;
            dx = E_X[i] - x; dy = E_Y[i] - y;
            if (dx * dx + dy * dy < r2) {
                E_WAKE[i] = 1;
                E_ST[i] = MS_CHASE;
            }
        }
    }

    // Apply damage to a monster. src is the attacking monster index or -1.
    function damageMonster(i, amount, src) {
        if (E_TY[i] !== ET_MONSTER) return;
        if (E_ST[i] === MS_DYING || E_ST[i] === MS_DEAD) return;

        amount = Math.round(amount);
        if (amount < 1) amount = 1;
        E_HP[i] -= amount;
        E_WAKE[i] = 1;
        spawnBlood(E_X[i], E_Y[i], E_Z[i] + E_H[i] * 0.55, E_BLOOD[i]);

        // infighting - being shot by another monster makes it fight back
        if (src >= 0 && src !== i && E_TY[src] === ET_MONSTER) E_GRUDGE[i] = src;

        if (E_HP[i] <= 0) {
            E_ST[i] = MS_DYING;
            E_TT[i] = 0;
            E_SPR[i] = MON_SPR[E_MON[i]][0];
            Game_onMonsterKilled(i);
            Play_sound(SND_MONSTER_DIE);
        } else if (FM.random() < MON_PAIN[E_MON[i]]) {
            E_ST[i] = MS_PAIN;
            E_PAIN[i] = 0.18;
        }
    }

    // Pick the sprite rotation (front / profile / back) for a monster.
    function monsterView(i, px, py) {
        var ang = FM.atan2(E_Y[i] - py, E_X[i] - px);     // player -> monster
        var facing = FM.atan2(py - E_Y[i], px - E_X[i]);  // monster -> player
        var rel = normalizeAngle(facing - ang);
        if (rel < 0.9 || rel > 5.38) return 0;
        if (rel > 2.24 && rel < 4.04) return 2;
        return 1;
    }

    // Move a monster one step towards (tx, ty) with simple obstacle avoidance.
    function monsterMove(i, tx, ty, dt) {
        var dx = tx - E_X[i], dy = ty - E_Y[i];
        var d = FM.sqrt(dx * dx + dy * dy);
        if (d < 0.06) return;

        var spd = MON_SPEED[E_MON[i]] * SKILL_MONSTER_SPD[World.skill];
        var step = spd * dt;
        if (step > d) step = d;
        var mx = (dx / d) * step, my = (dy / d) * step;

        // Randomise the wander direction periodically so monsters never jam
        E_MTIME[i] += dt;
        if (E_MTIME[i] > 0.6) { E_MTIME[i] = 0; E_MDIR[i] = FM.random() * 6.283; }

        var res = moveSlideXY(E_X[i], E_Y[i], mx, my, E_RAD[i]);
        if (res & 1) E_X[i] += mx;
        if (res & 2) E_Y[i] += my;

        if (res === 0) {
            var wx = FM.cos(E_MDIR[i]) * step, wy = FM.sin(E_MDIR[i]) * step;
            res = moveSlideXY(E_X[i], E_Y[i], wx, wy, E_RAD[i]);
            if (res & 1) E_X[i] += wx;
            if (res & 2) E_Y[i] += wy;
        }

        // push apart monsters that are standing on top of each other
        var other = monsterNear(E_X[i], E_Y[i], E_RAD[i] * 0.85, i);
        if (other >= 0) {
            var ox = E_X[i] - E_X[other], oy = E_Y[i] - E_Y[other];
            var od = FM.sqrt(ox * ox + oy * oy);
            if (od > 0.01) {
                var r2 = moveSlideXY(E_X[i], E_Y[i], (ox / od) * step * 0.7, (oy / od) * step * 0.7, E_RAD[i]);
                if (r2 & 1) E_X[i] += (ox / od) * step * 0.7;
                if (r2 & 2) E_Y[i] += (oy / od) * step * 0.7;
            }
        }
    }


    // -------------------------------------------------------------------------
    //  Per frame monster update (with staggered 4-phase LOS caching)
    // -------------------------------------------------------------------------
    var aiLosTick = 0;
    var E_LOS = new Uint8Array(64);

    function updateMonsters(dt) {
        var i, m, tx, ty, tRad, tIsPlayer, dx, dy, distSq, dist, sight, view, canSee;
        var meleeRange, alive = 0, f, g;
        var px = Player.x, py = Player.y;
        aiLosTick = (aiLosTick + 1) & 3;

        for (i = 0; i < MAX_ENT; i++) {
            if (E_TY[i] !== ET_MONSTER) continue;
            m = E_MON[i];

            // ---------------- death sequence ---------------------------------
            if (E_ST[i] === MS_DYING) {
                E_TT[i] += dt;
                f = E_TT[i] / 0.55;
                if (f >= 1) {
                    E_ST[i] = MS_DEAD;
                    E_SPR[i] = MON_DEATH[m];
                    E_W[i] = MON_WIDTH[m] * 1.05;
                    E_H[i] = 0.28;
                    E_RAD[i] = 0;
                } else {
                    E_Z[i] = -MON_HEIGHT[m] * 0.30 * f;
                    E_H[i] = MON_HEIGHT[m] * (1 - 0.55 * f);
                }
                continue;
            }
            if (E_ST[i] === MS_DEAD) continue;

            alive++;

            // ---------------- pain stun --------------------------------------
            if (E_ST[i] === MS_PAIN) {
                E_PAIN[i] -= dt;
                if (E_PAIN[i] <= 0) E_ST[i] = MS_CHASE;
                continue;
            }

            // ---------------- select a target --------------------------------
            tx = px; ty = py; tRad = PLAYER_RADIUS; tIsPlayer = true;
            g = E_GRUDGE[i];
            if (g >= 0) {
                if (E_TY[g] !== ET_MONSTER || E_ST[g] === MS_DEAD || E_ST[g] === MS_DYING) {
                    E_GRUDGE[i] = -1;
                } else {
                    tx = E_X[g]; ty = E_Y[g]; tRad = E_RAD[g]; tIsPlayer = false;
                }
            }

            dx = tx - E_X[i]; dy = ty - E_Y[i];
            distSq = dx * dx + dy * dy;
            sight = MON_SIGHT[m];

            // ---------------- idle -------------------------------------------
            if (E_ST[i] === MS_IDLE) {
                if (distSq < sight * sight) {
                    if (((i + aiLosTick) & 3) === 0) {
                        E_LOS[i] = lineOfSight(E_X[i], E_Y[i], tx, ty) ? 1 : 0;
                    }
                    if (E_LOS[i]) {
                        E_WAKE[i] = 1;
                        E_ST[i] = MS_CHASE;
                    } else {
                        E_ANIM[i] += dt;
                        if (E_ANIM[i] > 0.55) { E_ANIM[i] = 0; E_AFR[i] = 1 - E_AFR[i]; }
                        E_SPR[i] = monSprite(m, monsterView(i, px, py), E_AFR[i]);
                        continue;
                    }
                } else {
                    E_LOS[i] = 0;
                    E_ANIM[i] += dt;
                    if (E_ANIM[i] > 0.55) { E_ANIM[i] = 0; E_AFR[i] = 1 - E_AFR[i]; }
                    E_SPR[i] = monSprite(m, monsterView(i, px, py), E_AFR[i]);
                    continue;
                }
            }

            dist = FM.sqrt(distSq);
            view = monsterView(i, px, py);
            if (dist < sight * 1.5) {
                if (((i + aiLosTick) & 3) === 0 || E_CD[i] <= 0) {
                    E_LOS[i] = lineOfSight(E_X[i], E_Y[i], tx, ty) ? 1 : 0;
                }
                canSee = (E_LOS[i] === 1);
            } else {
                E_LOS[i] = 0;
                canSee = false;
            }

            // ---------------- attack -----------------------------------------
            if (E_ST[i] === MS_ATTACK) {
                E_TT[i] += dt;
                if (!E_HIT[i] && E_TT[i] > 0.18) {
                    E_HIT[i] = 1;
                    monsterStrike(i, tx, ty, dist, tIsPlayer);
                }
                if (E_TT[i] >= 0.45) {
                    E_ST[i] = MS_CHASE;
                    E_CD[i] = MON_COOLDOWN[m] * (0.8 + FM.random() * 0.5);
                    E_HIT[i] = 0;
                }
                E_SPR[i] = monSprite(m, view, 2);
                continue;
            }

            // ---------------- chase ------------------------------------------
            meleeRange = E_RAD[i] + tRad + 0.75;
            E_CD[i] -= dt * 1000;

            if (E_CD[i] <= 0 && canSee &&
                ((MON_MELEE[m] && dist <= meleeRange) || (MON_RANGED[m] && dist <= 9.0))) {
                E_ST[i] = MS_ATTACK;
                E_TT[i] = 0;
                E_HIT[i] = 0;
                Play_sound(m === MON_ZOMBIE ? SND_PISTOL :
                    m === MON_SHOTGUN ? SND_SHOTGUN : SND_IMP_THROW);
                continue;
            }

            // Ranged only attackers hold their ground, melee ones charge in.
            if (MON_RANGED[m] && !MON_MELEE[m] && dist < 2.4 && g < 0) {
                monsterMove(i, E_X[i] - dx, E_Y[i] - dy, dt);
            } else {
                monsterMove(i, tx, ty, dt);
            }

            E_ANIM[i] += dt;
            if (E_ANIM[i] > 0.28) { E_ANIM[i] = 0; E_AFR[i] = (E_AFR[i] + 1) % 2; }
            E_SPR[i] = monSprite(m, view, E_AFR[i]);
        }
        Entities.aliveMonsters = alive;
    }


    // A monster lands its blow: melee slam, hitscan shot or projectile.
    function monsterStrike(i, tx, ty, dist, tIsPlayer) {
        var m = E_MON[i];
        var lo = MON_DMG_LO[m], hi = MON_DMG_HI[m];
        var meleeRange = E_RAD[i] + 0.95;
        var g = E_GRUDGE[i];
        var s, dmg, ang, spd, kind, acc, salvos;

        if (MON_MELEE[m] && dist <= meleeRange + 0.6) {
            dmg = FM.randInt(lo, hi);
            if (tIsPlayer) Player_damage(dmg);
            else if (g >= 0) damageMonster(g, dmg, i);
            Play_sound(SND_MELEE);
            return;
        }

        if (!MON_RANGED[m]) return;

        if (m === MON_ZOMBIE || m === MON_SHOTGUN) {
            acc = (m === MON_SHOTGUN) ? 0.72 : 0.80;
            salvos = (m === MON_SHOTGUN) ? 3 : 1;
            for (s = 0; s < salvos; s++) {
                if (FM.random() < acc) {
                    dmg = FM.randInt(lo, hi);
                    if (tIsPlayer) Player_damage(dmg);
                    else if (g >= 0) damageMonster(g, dmg, i);
                } else {
                    spawnPuff(E_X[i] + (tx - E_X[i]) * 0.4,
                        E_Y[i] + (ty - E_Y[i]) * 0.4, 0.5);
                }
            }
        } else {
            kind = (m === MON_IMP) ? PROJ_FIREBALL : PROJ_PLASMA;
            dmg = FM.randInt(lo, hi);
            ang = FM.atan2(ty - E_Y[i], tx - E_X[i]) + (FM.random() - 0.5) * 0.10;
            spd = (m === MON_IMP) ? 5.0 : 6.0;
            spawnProjectile(
                E_X[i] + FM.cos(ang) * 0.4,
                E_Y[i] + FM.sin(ang) * 0.4,
                E_Z[i] + E_H[i] * 0.62,
                FM.cos(ang) * spd, FM.sin(ang) * spd,
                dmg, kind, false, i);
        }
        Play_sound(m === MON_IMP ? SND_IMP_THROW : SND_BARON);
    }


    // =========================================================================
    // 26. HARDWARE 3D ENGINE CONTROLLER  (Kryon3D Native C++ Integration)
    // -------------------------------------------------------------------------
    //  All 3D geometric transformations, backface culling, depth sorting, and
    //  rasterization are handled natively by the ESP32 kernel.
    // =========================================================================
    var RS = 1;
    var RW = VIEW_W;
    var RH = VIEW_H;

    function Renderer_setup() {
        RS = CFG.renderScale | 0;
        if (RS < 1) RS = 1;
        if (RS > 3) RS = 3;
        RW = Math.ceil(VIEW_W / RS);
        RH = Math.ceil(VIEW_H / RS);
        if (G3D && G3D.setViewport) {
            try { G3D.setViewport(0, 0, SCREEN_W, VIEW_H); } catch (e) { }
        }
        if (G3D && G3D.setLight) {
            try { G3D.setLight(0.5, 1.0, -0.7, 0.35, 0.65); } catch (e2) { }
        }
        if (G3D && G3D.setFog) {
            try { G3D.setFog(true, PAL[C_INK], 6.0, 18.0); } catch (e3) { }
        }
    }

    var camDirX = 0, camDirZ = -1;

    function Renderer_setupCamera() {
        if (!G3D || !G3D.setCamera) return;
        var ang = Player.angle + Player.shakeAngle;
        var cx = Player.x;
        var cz = -Player.y;
        var cy = 0.5 + (Player.bobCos * 0.08) + (Player.shakeY * 0.02);
        camDirX = FM.cos(ang);
        camDirZ = -FM.sin(ang);
        var tx = cx + camDirX * 4.0;
        var ty = cy;
        var tz = cz + camDirZ * 4.0;
        var fov = IS_LANDSCAPE ? 72 : 62;
        G3D.setCamera(cx, cy, cz, tx, ty, tz, fov);
    }


    // =========================================================================
    // 27. HARDWARE LEVEL 3D GEOMETRY PIPELINE  (Kryon3D Native C++ Engine)
    // -------------------------------------------------------------------------
    //  Pre-computes exposed 3D wall cubes and exposed face bitmasks during
    //  level load. Submits the entire scene (walls, doors, billboards) in a
    //  single Kryon3D.drawScene() C++ call per frame for 60+ FPS performance.
    // =========================================================================

    var TEX_PRIMARY_COL = [
        C_GRAY,      // 0: unused
        C_GRAY,      // 1: T_STONE
        C_DKGRAY,    // 2: T_STONE_D
        C_OFFWH,     // 3: T_MARBLE
        C_SILVER,    // 4: T_METAL
        C_NAVY,      // 5: T_TECH
        C_LEATHER,   // 6: T_RUST
        C_BROWN,     // 7: T_WOOD
        C_DKGRAY,    // 8: T_SUPPORT
        C_BLUE,      // 9: T_COMP
        C_GOLD,      // 10: T_LAMP
        C_MAROON,    // 11: T_BLOOD
        C_TAN,       // 12: T_SKULL
        C_ORANGE,    // 13: T_HAZARD
        C_DKGRAY,    // 14: T_GRATE
        C_RED,       // 15: T_BRICK
        C_DKGREEN,   // 16: T_MOSS
        C_GREEN,     // 17: T_SLIME
        C_MAROON,    // 18: T_GORE
        C_BRIGHTRED, // 19: T_EXIT
        C_DKGRAY,    // 20: T_SECRET
        C_CREAM,     // 21: T_BONE
        C_PINK,      // 22: T_FLESH
        C_SILVER,    // 23: T_DOOR
        C_BLUE,      // 24: T_DOOR_B
        C_RED,       // 25: T_DOOR_R
        C_GOLD       // 26: T_DOOR_Y
    ];

    // Bitmask of exposed cube faces in Kryon3D world space (wz = -(my + 0.5)):
    // 0x01 = Front (-Z, South my+1)
    // 0x02 = Back  (+Z, North my-1)
    // 0x04 = Left  (-X, West  mx-1)
    // 0x08 = Right (+X, East  mx+1)
    function wallFaceMask(mx, my) {
        var m = World.map;
        var mask = 0;
        if (my < MAP_H - 1 && m[(my + 1) * MAP_W + mx] !== CELL_SOLID) mask |= 0x01;
        if (my > 0         && m[(my - 1) * MAP_W + mx] !== CELL_SOLID) mask |= 0x02;
        if (mx > 0         && m[my * MAP_W + (mx - 1)] !== CELL_SOLID) mask |= 0x04;
        if (mx < MAP_W - 1 && m[my * MAP_W + (mx + 1)] !== CELL_SOLID) mask |= 0x08;
        return mask;
    }

    var STATIC_DOORS_RAW = new Float32Array(32 * 4); // Max 32 doors * 4 floats

    var LevelMesh = {
        cubes: [],          // array of [x, y, z, color, faceMask] for static walls
        flatWalls: null,    // Float32Array stride-5 [x, y, z, color, faceMask, ...] for G3D.drawScene
        count: 0,
        doors: [],          // array of [mapIdx, mx, my, doorIdx]
        doorCount: 0,

        build: function () {
            this.cubes = [];
            this.doors = [];
            if (!World.map) return;

            var mx, my, idx, cell, tex, cCol, mask, wx, wz;
            var tempWalls = [];
            for (my = 0; my < MAP_H; my++) {
                for (mx = 0; mx < MAP_W; mx++) {
                    idx = my * MAP_W + mx;
                    cell = World.map[idx];
                    if (cell === CELL_SOLID) {
                        mask = wallFaceMask(mx, my);
                        if (mask !== 0) {
                            tex = World.wallTex[idx];
                            cCol = PAL[TEX_PRIMARY_COL[tex] || C_GRAY];
                            wx = mx + 0.5;
                            wz = -(my + 0.5);
                            this.cubes.push([wx, 0.5, wz, cCol, mask]);
                            tempWalls.push(wx, 0.5, wz, cCol, mask);
                        }
                    } else if (cell === CELL_DOOR) {
                        this.doors.push([idx, mx, my, World.doorAt[idx]]);
                    }
                }
            }
            this.count = this.cubes.length;
            this.doorCount = this.doors.length;
            this.flatWalls = new Float32Array(tempWalls);
        },

        render: function (cx, cz) {
            if (!G3D) return;

            var i, dr, d, doorY, dKind, dCol;
            var maxDistSq = 144; // 12 tiles visibility radius

            // Fast native batch path: submit all walls, active doors, and billboards in 1 C++ call
            if (G3D.drawScene) {
                var dCount = 0;
                for (i = 0; i < this.doorCount; i++) {
                    dr = this.doors[i];
                    d = World.doors[dr[3]];
                    if (d && d.openness < 0.98) {
                        var ddx = dr[1] + 0.5 - cx;
                        var ddz = -(dr[2] + 0.5) - cz;
                        if (ddx * ddx + ddz * ddz > maxDistSq) continue;
                        doorY = 0.5 + d.openness * 1.0;
                        dKind = (d.kind !== undefined) ? d.kind : d.type;
                        dCol = (dKind === DOOR_BLUE) ? PAL[C_BLUE] :
                               (dKind === DOOR_RED) ? PAL[C_RED] :
                               (dKind === DOOR_YELLOW) ? PAL[C_GOLD] : PAL[C_SILVER];
                        var dBase = dCount * 4;
                        STATIC_DOORS_RAW[dBase]     = dr[1] + 0.5;
                        STATIC_DOORS_RAW[dBase + 1] = doorY;
                        STATIC_DOORS_RAW[dBase + 2] = -(dr[2] + 0.5);
                        STATIC_DOORS_RAW[dBase + 3] = dCol;
                        dCount++;
                    }
                }

                var activeDoors = STATIC_DOORS_RAW.subarray(0, dCount * 4);
                var activeBillboards = Renderer_collectBillboards(cx, cz, maxDistSq);
                G3D.drawScene(this.flatWalls, activeDoors, activeBillboards, maxDistSq);
                return;
            }

            if (!G3D.drawCube) return;

            // Fallback per-cube path for environments without G3D.drawScene
            var c, dx, dz;
            var cdx = camDirX, cdz = camDirZ;

            for (i = 0; i < this.count; i++) {
                c = this.cubes[i];
                dx = c[0] - cx;
                dz = c[2] - cz;
                if (dx * dx + dz * dz > maxDistSq) continue;
                if ((dx * cdx + dz * cdz) < -0.8) continue;

                G3D.drawCube(c[0], c[1], c[2], 1.0, 1.0, 1.0, 0, 0, 0, c[3], true, c[4]);
            }

            for (i = 0; i < this.doorCount; i++) {
                dr = this.doors[i];
                d = World.doors[dr[3]];
                if (d && d.openness < 0.98) {
                    dx = dr[1] + 0.5 - cx;
                    dz = -(dr[2] + 0.5) - cz;
                    if (dx * dx + dz * dz > maxDistSq) continue;
                    if ((dx * cdx + dz * cdz) < -0.8) continue;

                    doorY = 0.5 + d.openness * 1.0;
                    dKind = (d.kind !== undefined) ? d.kind : d.type;
                    dCol = (dKind === DOOR_BLUE) ? PAL[C_BLUE] :
                           (dKind === DOOR_RED) ? PAL[C_RED] :
                           (dKind === DOOR_YELLOW) ? PAL[C_GOLD] : PAL[C_SILVER];
                    G3D.drawCube(dr[1] + 0.5, doorY, -(dr[2] + 0.5), 1.0, 1.0, 1.0, 0, 0, 0, dCol, true, 0x2F);
                }
            }
        }
    };


    // =========================================================================
    // 28. HARDWARE BILLBOARD PIPELINE  (Kryon3D Native C++ Billboard Engine)
    // -------------------------------------------------------------------------
    //  Monsters, pickups, projectiles, and particle puffs are collected into a
    //  flat stride-6 array for Kryon3D.drawScene() (or submitted via
    //  Kryon3D.drawBillboard() as fallback). Camera-facing rotation, depth
    //  sorting, and distance scaling are performed natively in C++.
    // =========================================================================

    // Pre-allocated static scratch typed array to eliminate garbage collection at 60 FPS
    var STATIC_BILLBOARDS_RAW = new Float32Array(MAX_ENT * 6);
    var STATIC_BILLBOARD_COUNT = 0;

    function Renderer_initSpriteList() { }
    function Renderer_buildSpriteList() { }

    function Renderer_collectBillboards(cx, cz, maxDistSq) {
        var count = 0;
        var i, ex, ez, ey, w, h, col, mType, dx, dz, dSq;
        var cdx = camDirX, cdz = camDirZ;

        for (i = 0; i < MAX_ENT; i++) {
            if (E_TY[i] === ET_NONE) continue;
            ex = E_X[i];
            ez = -E_Y[i];

            dx = ex - cx;
            dz = ez - cz;
            dSq = dx * dx + dz * dz;
            if (dSq > maxDistSq || dSq < 0.04) continue;
            if ((dx * cdx + dz * cdz) < -0.5) continue;

            ey = 0.5 + E_Z[i];
            w = E_W[i] || 0.7;
            h = E_H[i] || 0.85;

            col = PAL[C_GREEN];
            if (E_TY[i] === ET_MONSTER) {
                mType = E_MON[i];
                col = (mType === MON_CACO) ? PAL[C_RED] :
                      (mType === MON_BARON) ? PAL[C_BROWN] :
                      (mType === MON_DEMON) ? PAL[C_PINK] :
                      (mType === MON_SHOTGUN) ? PAL[C_BROWN] : PAL[C_MAROON];
            } else if (E_TY[i] === ET_ITEM) {
                col = PAL[C_LTBLUE];
            } else if (E_TY[i] === ET_PROJECTILE) {
                col = PAL[C_ORANGE];
            } else if (E_TY[i] === ET_PUFF) {
                col = PAL[C_LTGRAY];
            }

            var base = count * 6;
            STATIC_BILLBOARDS_RAW[base]     = ex;
            STATIC_BILLBOARDS_RAW[base + 1] = ey;
            STATIC_BILLBOARDS_RAW[base + 2] = ez;
            STATIC_BILLBOARDS_RAW[base + 3] = w;
            STATIC_BILLBOARDS_RAW[base + 4] = h;
            STATIC_BILLBOARDS_RAW[base + 5] = col;
            count++;
        }
        STATIC_BILLBOARD_COUNT = count;
        return STATIC_BILLBOARDS_RAW.subarray(0, count * 6);
    }

    function Renderer_drawSprites() {
        // When G3D.drawScene is available, billboards are already rendered in LevelMesh.render()
        if (!G3D || G3D.drawScene || !G3D.drawBillboard) return;

        var list = Renderer_collectBillboards(Player.x, -Player.y, 144);
        for (var i = 0; i + 5 < list.length; i += 6) {
            G3D.drawBillboard(list[i], list[i + 1], list[i + 2], list[i + 3], list[i + 4], list[i + 5]);
        }
    }


    // =========================================================================
    // 29. GENERIC SCALED SPRITE BLITTER
    //     Used by the weapon overlay, the status bar face and menu icons.
    // =========================================================================
    // High-performance run-length batched sprite blitter: merges adjacent texels
    // of identical colour into single fillRect spans, cutting draw calls by 85-90%.
    function drawSpriteScaled(spr, dstX, dstY, dstW, dstH, shadeBase) {
        var sw = spr.w, sh = spr.h, d = spr.d;
        var kx = dstW / sw, ky = dstH / sh;
        var hasShade = (shadeBase !== undefined && shadeBase !== null);
        var sy, sx, c, cy0, cy1, x, x2, col;
        var runStartX, runEndX, runCol;

        for (sy = 0; sy < sh; sy++) {
            cy0 = Math.round(dstY + sy * ky);
            cy1 = Math.round(dstY + (sy + 1) * ky);
            if (cy1 <= cy0) cy1 = cy0 + 1;
            if (cy1 <= 0 || cy0 >= SCREEN_H) continue;
            if (cy0 < 0) cy0 = 0;
            if (cy1 > SCREEN_H) cy1 = SCREEN_H;

            runStartX = -1;
            runEndX = -1;
            runCol = -1;

            for (sx = 0; sx < sw; sx++) {
                c = d[sy * sw + sx];
                if (c === SPR_TRANS) {
                    if (runStartX >= 0) {
                        System.fillRect(runStartX, cy0, runEndX - runStartX, cy1 - cy0, runCol);
                        runStartX = -1;
                    }
                    continue;
                }
                x = Math.round(dstX + sx * kx);
                x2 = Math.round(dstX + (sx + 1) * kx);
                if (x2 <= x) x2 = x + 1;
                if (x2 <= 0 || x >= SCREEN_W) {
                    if (runStartX >= 0) {
                        System.fillRect(runStartX, cy0, runEndX - runStartX, cy1 - cy0, runCol);
                        runStartX = -1;
                    }
                    continue;
                }
                if (x < 0) x = 0;
                if (x2 > SCREEN_W) x2 = SCREEN_W;
                col = hasShade ? SHADE[shadeBase + c] : PAL[c];

                if (runStartX < 0) {
                    runStartX = x;
                    runEndX = x2;
                    runCol = col;
                } else if (col === runCol && x <= runEndX) {
                    if (x2 > runEndX) runEndX = x2;
                } else {
                    System.fillRect(runStartX, cy0, runEndX - runStartX, cy1 - cy0, runCol);
                    runStartX = x;
                    runEndX = x2;
                    runCol = col;
                }
            }
            if (runStartX >= 0) {
                System.fillRect(runStartX, cy0, runEndX - runStartX, cy1 - cy0, runCol);
            }
        }
    }

    // =========================================================================
    // 30. FIRST PERSON WEAPON OVERLAY (High-Performance Vector Composition)
    // =========================================================================
    var WPN_DRAW_W = 150;
    var WPN_DRAW_H = 122;

    // Replaces software texel loops with hardware fillRect blocks.
    function Renderer_drawWeapon() {
        var wpn = Player.weapon;
        var bobX = Math.round(Player.bobSin * 4);
        var bobY = Math.round(Player.bobCos * 3);
        var cx = (VIEW_W >> 1) + bobX + Player.kickX;
        var cy = VIEW_H + bobY + Player.kickY;

        if (wpn === WEAPON_FIST) {
            System.fillRect(cx - 30, cy - 22, 28, 22, PAL[C_TAN]);
            System.fillRect(cx - 26, cy - 20, 20, 10, PAL[C_CREAM]);
            System.fillRect(cx - 28, cy - 24, 24, 4, PAL[C_LEATHER]);
        } else if (wpn === WEAPON_PISTOL) {
            System.fillRect(cx - 7, cy - 44, 14, 30, PAL[C_DKGRAY]);
            System.fillRect(cx - 5, cy - 42, 10, 26, PAL[C_GRAY]);
            System.fillRect(cx - 3, cy - 46, 6, 6, PAL[C_BLACK]);
            System.fillRect(cx - 10, cy - 18, 20, 18, PAL[C_TAN]);
        } else if (wpn === WEAPON_SHOTGUN) {
            System.fillRect(cx - 12, cy - 54, 10, 38, PAL[C_DKGRAY]);
            System.fillRect(cx + 2, cy - 54, 10, 38, PAL[C_DKGRAY]);
            System.fillRect(cx - 10, cy - 52, 6, 34, PAL[C_GRAY]);
            System.fillRect(cx + 4, cy - 52, 6, 34, PAL[C_GRAY]);
            System.fillRect(cx - 14, cy - 24, 28, 14, PAL[C_BROWN]);
            System.fillRect(cx - 18, cy - 14, 36, 14, PAL[C_TAN]);
        } else if (wpn === WEAPON_CHAINGUN) {
            System.fillRect(cx - 15, cy - 52, 30, 36, PAL[C_GRAY]);
            System.fillRect(cx - 11, cy - 56, 22, 8, PAL[C_DKGRAY]);
            System.fillRect(cx - 6, cy - 58, 12, 6, PAL[C_SILVER]);
            System.fillRect(cx - 18, cy - 22, 36, 22, PAL[C_DKGRAY]);
        } else if (wpn === WEAPON_ROCKET) {
            System.fillRect(cx - 20, cy - 56, 40, 42, PAL[C_DKGREEN]);
            System.fillRect(cx - 14, cy - 58, 28, 8, PAL[C_GREEN]);
            System.fillRect(cx - 9, cy - 62, 18, 8, PAL[C_BLACK]);
            System.fillRect(cx - 24, cy - 18, 48, 18, PAL[C_DKGRAY]);
        } else if (wpn === WEAPON_PLASMA) {
            System.fillRect(cx - 18, cy - 52, 36, 38, PAL[C_NAVY]);
            System.fillRect(cx - 12, cy - 56, 24, 8, PAL[C_BLUE]);
            System.fillRect(cx - 6, cy - 60, 12, 6, PAL[C_LTBLUE]);
            System.fillRect(cx - 14, cy - 36, 28, 4, PAL[C_LTBLUE]);
            System.fillRect(cx - 22, cy - 18, 44, 18, PAL[C_INK]);
        }

        if (Player.muzzleTimer > 0) {
            System.fillRect(cx - 14, cy - 64, 28, 14, PAL[C_LTGOLD]);
            System.fillRect(cx - 7, cy - 68, 14, 22, PAL[C_WHITE]);
        }
    }

    // =========================================================================
    // 31. FULL FRAME COMPOSITION
    // =========================================================================
    var viewFlashRed = 0;
    var viewFlashYellow = 0;

    function drawViewBorder(t, col) {
        System.fillRect(0, 0, VIEW_W, t, col);
        System.fillRect(0, VIEW_H - t, VIEW_W, t, col);
        System.fillRect(0, 0, t, VIEW_H, col);
        System.fillRect(VIEW_W - t, 0, t, VIEW_H, col);
    }

    function Renderer_drawViewEffects() {
        if (viewFlashRed > 0) {
            drawViewBorder(7, COL_BRED);
            drawViewBorder(3, PAL[C_RED]);
            drawViewBorder(1, PAL[C_MAROON]);
        } else if (viewFlashYellow > 0) {
            drawViewBorder(4, COL_GOLD);
            drawViewBorder(1, COL_CREAM);
        }
    }

    // =========================================================================
    // 31. PURE HARDWARE 3D SCENE COMPOSITION  (Kryon3D Native C++ Pipeline)
    // -------------------------------------------------------------------------
    //  Transforms camera, renders 3D level geometry and billboards in hardware,
    //  then composites the 2D weapon overlay directly into the PSRAM buffer.
    // =========================================================================
    function Renderer_drawView() {
        if (G3D && G3D.clear) G3D.clear(PAL[C_INK], PAL[C_DKGRAY]);

        // 1. Hardware 3D Camera Setup
        Renderer_setupCamera();

        // 2. Hardware Level Geometry & Billboards (submitted via G3D.drawScene)
        LevelMesh.render(Player.x, -Player.y);

        // 3. Fallback Billboards (if G3D.drawScene is not present)
        Renderer_drawSprites();

        // 4. Composite 2D Weapon & View Tint Flashes (auto-flushes 3D queue first)
        Renderer_drawWeapon();
        Renderer_drawViewEffects();
    }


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


    // =========================================================================
    // 38. STATUS BAR / HUD
    // =========================================================================
    var SB_Y = VIEW_H;                  // top of the status bar
    var PANEL_Y = SB_Y + 2;
    var PANEL_H = 40;
    var PANEL_BODY, PANEL_LIGHT, PANEL_DARK;
    var PAN_FACE, PAN_HEALTH, PAN_ARMOR, PAN_WEAPON, PAN_AMMO, PAN_KEYS;

    var Hud = {
        message: "",
        messageTimer: 0,
        rampageTimer: 0,
        rampageKills: 0,
        lastFace: -1
    };

    function Game_setMessage(s) {
        Hud.message = s;
        Hud.messageTimer = 2.6;
    }

    function HUD_layout() {
        SB_Y = VIEW_H;
        PANEL_Y = SB_Y + 1;
        PANEL_BODY = PAL[C_DKGRAY];
        PANEL_LIGHT = PAL[C_GRAY];
        PANEL_DARK = PAL[C_INK];

        if (IS_LANDSCAPE) {
            // LilyGO T-Deck Plus (320x240 widescreen layout)
            PANEL_H = Math.max(30, STATUS_H - 2);
            PAN_HEALTH = [2, PANEL_Y, 60, PANEL_H];
            PAN_ARMOR  = [64, PANEL_Y, 60, PANEL_H];
            PAN_FACE   = [126, PANEL_Y, 34, PANEL_H];
            PAN_WEAPON = [162, PANEL_Y, 44, PANEL_H];
            PAN_AMMO   = [208, PANEL_Y, 66, PANEL_H];
            PAN_KEYS   = [276, PANEL_Y, 42, PANEL_H];
            WPN_DRAW_W = 120;
            WPN_DRAW_H = 98;
        } else {
            // Portrait board (240x320 layout)
            PANEL_H = (STATUS_H >= 140) ? 62 : 40;
            PAN_FACE   = [2, PANEL_Y, 36, PANEL_H];
            PAN_HEALTH = [40, PANEL_Y, 52, PANEL_H];
            PAN_ARMOR  = [94, PANEL_Y, 52, PANEL_H];
            PAN_WEAPON = [148, PANEL_Y, 38, PANEL_H];
            PAN_AMMO   = [188, PANEL_Y, 50, PANEL_H];
            PAN_KEYS   = null;
            if (VIEW_H < 200) { WPN_DRAW_W = 118; WPN_DRAW_H = 96; }
            else { WPN_DRAW_W = 150; WPN_DRAW_H = 122; }
        }

        HUD_layoutButtons();
    }

    function statPanel(p, label, value, valueCol, valueFont) {
        bevelPanel(p[0], p[1], p[2], p[3], PANEL_BODY, PANEL_LIGHT, PANEL_DARK);
        drawTextC(label, p[0] + (p[2] >> 1), p[1] + 2, PAL[C_LTGRAY], 1);
        var fSize = valueFont || (p[3] <= 34 ? 2 : 4);
        var yOff = (p[3] <= 34) ? 14 : ((PANEL_H >= 56) ? 22 : 13);
        drawTextC(value, p[0] + (p[2] >> 1), p[1] + yOff, valueCol, fSize);
    }

    var lastSbHealth = -999, lastSbArmor = -999, lastSbWeapon = -999, lastSbAmmo = -999;
    var lastSbKeys = -1, sbDirty = true;

    function HUD_markDirty() {
        sbDirty = true;
    }

    function HUD_drawStatusBar() {
        // Check if values changed before re-blitting static panels
        var curAmmo = Player.ammo[WEAPON_AMMO_TYPE[Player.weapon]] || 0;
        var curKeys = (Player.keys ? (Player.keys[0] ? 1 : 0) | (Player.keys[1] ? 2 : 0) | (Player.keys[2] ? 4 : 0) : 0);

        if (!sbDirty && Player.health === lastSbHealth && Player.armour === lastSbArmor &&
            Player.weapon === lastSbWeapon && curAmmo === lastSbAmmo && curKeys === lastSbKeys) {
            return;
        }

        sbDirty = false;
        hudPushedThisFrame = true;
        lastSbHealth = Player.health;
        lastSbArmor = Player.armour;
        lastSbWeapon = Player.weapon;
        lastSbAmmo = curAmmo;
        lastSbKeys = curKeys;

        // ---- background plate ---------------------------------------------
        System.fillRect(0, SB_Y, SCREEN_W, STATUS_H, PAL[C_INK]);
        System.fillRect(0, SB_Y, SCREEN_W, 1, PAL[C_GRAY]);

        // ---- face -----------------------------------------------------------
        var f = PAN_FACE;
        var fs = faceForPlayer(Player.health, Hud.rampageTimer > 0 ? 1 : 0);
        if (fs !== Hud.lastFace) {
            bevelPanel(f[0], f[1], f[2], f[3], PANEL_BODY, PANEL_LIGHT, PANEL_DARK);
            var fsz = (PANEL_H <= 34) ? 28 : ((PANEL_H >= 56) ? 40 : 32);
            drawSpriteScaled(FACE_SPR[fs], f[0] + ((f[2] - fsz) >> 1), f[1] + ((f[3] - fsz) >> 1), fsz, fsz);
            Hud.lastFace = fs;
        }

        // ---- health ----------------------------------------------------------
        var hCol = COL_LTGREEN;
        if (Player.health <= 20) hCol = COL_BRED;
        else if (Player.health <= 40) hCol = COL_RED;
        else if (Player.health <= 60) hCol = COL_YELLOW;
        else if (Player.health > 100) hCol = COL_LTBLUE;
        statPanel(PAN_HEALTH, "HEALTH", pad(Player.health, 3), hCol, PANEL_H <= 34 ? 2 : 4);

        // ---- armour ----------------------------------------------------------
        var aCol = COL_LTGREEN;
        if (Player.armour <= 0) aCol = COL_DKGRAY;
        else if (Player.armour <= 40) aCol = COL_RED;
        else if (Player.armour <= 80) aCol = COL_YELLOW;
        statPanel(PAN_ARMOR, "ARMOUR", pad(Player.armour, 3), aCol, PANEL_H <= 34 ? 2 : 4);

        // ---- weapon ----------------------------------------------------------
        var w = Player.weapon;
        var wp = PAN_WEAPON;
        bevelPanel(wp[0], wp[1], wp[2], wp[3], PANEL_BODY, PANEL_LIGHT, PANEL_DARK);
        drawTextC("WEAPON", wp[0] + (wp[2] >> 1), wp[1] + 2, PAL[C_LTGRAY], 1);
        drawTextC("" + (w + 1), wp[0] + (wp[2] >> 1),
            wp[1] + (PANEL_H <= 34 ? 14 : ((PANEL_H >= 56) ? 22 : 13)), COL_WHITE, PANEL_H <= 34 ? 2 : 4);

        // ---- ammo -------------------------------------------------------------
        var at = WEAPON_AMMO_TYPE[w];
        var aVal, aLab, aAmCol = COL_GOLD;
        if (at < 0) { aVal = "--"; aLab = "FIST"; }
        else {
            aVal = "" + Player.ammo[at];
            aLab = AMMO_NAME[at];
            if (Player.ammo[at] <= 0) aAmCol = COL_RED;
            else if (Player.ammo[at] < 10) aAmCol = COL_ORANGE;
        }
        var ap = PAN_AMMO;
        bevelPanel(ap[0], ap[1], ap[2], ap[3], PANEL_BODY, PANEL_LIGHT, PANEL_DARK);
        drawTextC(aLab, ap[0] + (ap[2] >> 1), ap[1] + 2, PAL[C_LTGRAY], 1);
        drawTextC(aVal, ap[0] + (ap[2] >> 1),
            ap[1] + (PANEL_H <= 34 ? 14 : ((PANEL_H >= 56) ? 30 : 17)), aAmCol, 2);

        // ---- landscape keys panel --------------------------------------------
        if (IS_LANDSCAPE && PAN_KEYS) {
            var kp = PAN_KEYS;
            bevelPanel(kp[0], kp[1], kp[2], kp[3], PANEL_BODY, PANEL_LIGHT, PANEL_DARK);
            drawTextC("KEYS", kp[0] + (kp[2] >> 1), kp[1] + 2, PAL[C_LTGRAY], 1);
            var kx = kp[0] + 8;
            if (Player.keys && Player.keys[0]) System.fillRect(kx, kp[1] + 15, 6, 10, PAL[C_BLUE]);
            if (Player.keys && Player.keys[1]) System.fillRect(kx + 9, kp[1] + 15, 6, 10, PAL[C_GOLD]);
            if (Player.keys && Player.keys[2]) System.fillRect(kx + 18, kp[1] + 15, 6, 10, PAL[C_RED]);
        }
    }


    // =========================================================================
    // 39. ON-SCREEN CONTROL DECK
    // =========================================================================
    var BTN_TURN_L = 0, BTN_TURN_R = 1, BTN_FIRE = 2, BTN_USE = 3;
    var BTN_WPN = 4, BTN_MAP = 5, BTN_MENU = 6, NUM_BUTTONS = 7;

    var BTN = new Array(NUM_BUTTONS);
    var Btn = { held: [false, false, false, false, false, false, false] };

    function HUD_layoutButtons() {
        if (IS_LANDSCAPE) {
            // T-Deck Plus landscape: quick touch pads on right edge
            for (var k = 0; k < NUM_BUTTONS; k++) BTN[k] = [0, 0, 0, 0, ""];
            BTN[BTN_WPN]  = [162, PANEL_Y, 44, PANEL_H, "WPN"];
            BTN[BTN_MAP]  = [276, PANEL_Y, 20, PANEL_H, "M"];
            BTN[BTN_MENU] = [298, PANEL_Y, 20, PANEL_H, "P"];
            return;
        }

        var y = PANEL_Y + PANEL_H + 2;
        var h = SCREEN_H - y - 2;
        if (h < 20) h = 20;
        var hh = Math.floor(h / 2) - 1;
        BTN[BTN_TURN_L] = [2, y, 40, h, "<"];
        BTN[BTN_TURN_R] = [46, y, 40, h, ">"];
        BTN[BTN_FIRE]   = [90, y, 62, h, "FIRE"];
        BTN[BTN_USE]    = [156, y, 40, hh, "USE"];
        BTN[BTN_WPN]    = [200, y, 38, hh, "WPN"];
        BTN[BTN_MAP]    = [156, y + hh + 2, 40, h - hh - 2, "MAP"];
        BTN[BTN_MENU]   = [200, y + hh + 2, 38, h - hh - 2, "MENU"];
    }

    function HUD_drawButton(i, pressed) {
        var b = BTN[i];
        if (!b || b[2] <= 0 || b[3] <= 0) return;
        var body = pressed ? PAL[C_GOLD] : PAL[C_GRAY];
        var light = pressed ? PAL[C_CREAM] : PAL[C_LTGRAY];
        var dark = pressed ? PAL[C_BROWN] : PAL[C_DKGRAY];
        var txt = pressed ? PAL[C_BLACK] : PAL[C_WHITE];
        if (i === BTN_FIRE) {
            body = pressed ? PAL[C_BRIGHTRED] : PAL[C_MAROON];
            light = pressed ? PAL[C_PINK] : PAL[C_RED];
            dark = PAL[C_DKRED];
        }
        bevelPanel(b[0], b[1], b[2], b[3], body, light, dark);
        var f = (i === BTN_FIRE) ? 2 : (b[2] < 40 ? 1 : 2);
        var th = (f === 2) ? 14 : 8;
        drawTextC(b[4], b[0] + (b[2] >> 1), b[1] + ((b[3] - th) >> 1), txt, f);
    }

    var lastBtnHeld = [false, false, false, false, false, false, false];
    var ctrlDirty = true;

    function HUD_drawControls() {
        if (IS_LANDSCAPE) return; // Landscape status bar already has full controls
        var i, changed = ctrlDirty;
        if (!changed) {
            for (i = 0; i < NUM_BUTTONS; i++) {
                if (Btn.held[i] !== lastBtnHeld[i]) { changed = true; break; }
            }
        }
        if (!changed) return;
        ctrlDirty = false;
        hudPushedThisFrame = true;
        for (i = 0; i < NUM_BUTTONS; i++) {
            lastBtnHeld[i] = Btn.held[i];
            HUD_drawButton(i, Btn.held[i]);
        }
    }

    function HUD_buttonAt(x, y) {
        for (var i = 0; i < NUM_BUTTONS; i++) {
            var b = BTN[i];
            if (b && b[2] > 0 && b[3] > 0 && pointInRect(x, y, b[0], b[1], b[2], b[3])) return i;
        }
        return -1;
    }

    // =========================================================================
    // 40. GAMEPLAY INPUT ROUTING (Keyboard + Trackball + Touch)
    // =========================================================================
    var GameInput = {
        fireDown: false,
        usePressed: false,
        turnLeft: false,
        turnRight: false,
        turnDelta: 0,
        moveFwd: 0,
        moveSide: 0,
        weaponSelect: -1,
        weaponCycle: 0,
        mapToggle: false,
        menuRequest: false
    };
    var prevBtn = -1;

    function HUD_updateInput() {
        var i;
        for (i = 0; i < NUM_BUTTONS; i++) Btn.held[i] = false;
        GameInput.turnLeft = false;
        GameInput.turnRight = false;
        GameInput.fireDown = false;
        GameInput.moveFwd = 0;
        GameInput.moveSide = 0;

        // 1. Modern Keyboard HAL (T-Deck Plus / Hardware Keyboard)
        if (typeof Keyboard !== "undefined" && Keyboard.getKey) {
            var k = Keyboard.getKey();
            while (k !== null) {
                if (k === "w" || k === "W") GameInput.moveFwd = 1.0;
                else if (k === "s" || k === "S") GameInput.moveFwd = -1.0;
                else if (k === "a" || k === "A") GameInput.moveSide = -1.0;
                else if (k === "d" || k === "D") GameInput.moveSide = 1.0;
                else if (k === " " || k === "\r" || k === "\n") GameInput.fireDown = true;
                else if (k === "e" || k === "E") GameInput.usePressed = true;
                else if (k === "q" || k === "Q") GameInput.weaponCycle = 1;
                else if (k === "m" || k === "M" || k === "\t") GameInput.mapToggle = true;
                else if (k === "p" || k === "P" || k === "\x1b") GameInput.menuRequest = true;
                else if (k >= "1" && k <= "5") GameInput.weaponSelect = (k.charCodeAt(0) - 49);
                k = Keyboard.getKey();
            }
        }

        // 2. Modern Trackball HAL (T-Deck Plus 5-way Trackball Aiming & Shooting)
        if (typeof Trackball !== "undefined" && Trackball.getDelta) {
            var delta = Trackball.getDelta();
            if (delta && delta.dx !== 0) {
                GameInput.turnDelta += delta.dx * 0.05 * CFG.sensitivity;
            }
            if (delta && delta.dy !== 0) {
                GameInput.moveFwd += (delta.dy < 0 ? 0.9 : -0.9);
            }
            if (Trackball.isClicked && Trackball.isClicked()) {
                GameInput.fireDown = true;
            }
        }

        // 3. Touch Screen Controls
        var pressed = Touch.down && Touch.py >= SB_Y;
        var b = -1;
        if (pressed) b = HUD_buttonAt(Touch.px, Touch.py);

        if (b >= 0) {
            Btn.held[b] = true;
            if (b === BTN_TURN_L) GameInput.turnLeft = true;
            else if (b === BTN_TURN_R) GameInput.turnRight = true;
            else if (b === BTN_FIRE) GameInput.fireDown = true;
            else if (b !== prevBtn) {
                if (b === BTN_USE) GameInput.usePressed = true;
                else if (b === BTN_WPN) GameInput.weaponCycle = 1;
                else if (b === BTN_MAP) GameInput.mapToggle = true;
                else if (b === BTN_MENU) GameInput.menuRequest = true;
            }
            prevBtn = b;
        } else {
            prevBtn = -1;
        }

        // Tapping the weapon or ammo panel also cycles the weapon
        if (tapNow && PAN_WEAPON && pointInRect(tapX, tapY, PAN_WEAPON[0], PAN_WEAPON[1], PAN_WEAPON[2], PAN_WEAPON[3])) {
            GameInput.weaponCycle = 1;
        } else if (tapNow && PAN_AMMO && pointInRect(tapX, tapY, PAN_AMMO[0], PAN_AMMO[1], PAN_AMMO[2], PAN_AMMO[3])) {
            GameInput.weaponCycle = 1;
        }
    }

    // Menu / map buttons work in every in-game state, so they are handled once
    // per frame before the frame is drawn.
    function Game_handleMenuButtons() {
        if (!World.loaded) return;

        if (GameInput.mapToggle) {
            GameInput.mapToggle = false;
            sbDirty = true;
            ctrlDirty = true;
            if (Game_state === ST_PLAY) Game_state = ST_MAP;
            else if (Game_state === ST_MAP) Game_state = ST_PLAY;
        }
        if (GameInput.menuRequest) {
            GameInput.menuRequest = false;
            sbDirty = true;
            ctrlDirty = true;
            if (Game_state === ST_PLAY) Game_state = ST_PAUSE;
            else if (Game_state === ST_MAP) Game_state = ST_PAUSE;
            else if (Game_state === ST_PAUSE) Game_state = ST_PLAY;
            else if (Game_state === ST_OPTS_PAUSE) Game_state = ST_PAUSE;
        }
        // tapping anywhere on the automap resumes play
        if (Game_state === ST_MAP && tapNow && HUD_buttonAt(tapX, tapY) < 0) {
            sbDirty = true;
            ctrlDirty = true;
            Game_state = ST_PLAY;
        }
    }


    // =========================================================================
    // 41. VIEWPORT OVERLAY  (keycards, messages, crosshair, stick, FPS)
    // =========================================================================
    var fpsValue = 0, fpsAccum = 0, fpsFrames = 0;

    function HUD_drawKeycards() {
        var k, col, x = 3, y = 3;
        for (k = 0; k < 3; k++) {
            col = (k === 0) ? PAL[C_LTBLUE] : (k === 1) ? PAL[C_BRIGHTRED] : PAL[C_LTGOLD];
            System.fillRect(x, y, 10, 14, Player.keys[k] ? col : PAL[C_DKGRAY]);
            System.drawRect(x, y, 10, 14, Player.keys[k] ? PAL[C_WHITE] : PAL[C_INK]);
            System.fillRect(x + 2, y + 4, 6, 6, Player.keys[k] ? PAL[C_BLACK] : PAL[C_INK]);
            x += 12;
        }
    }

    function HUD_drawCrosshair() {
        var cx = VIEW_W >> 1, cy = VIEW_H >> 1;
        var col = PAL[C_LTGRAY];
        System.drawFastHLine(cx - 5, cy, 3, col);
        System.drawFastHLine(cx + 3, cy, 3, col);
        System.drawFastVLine(cx, cy - 5, 3, col);
        System.drawFastVLine(cx, cy + 3, 3, col);
    }

    function HUD_drawStick() {
        if (Touch.zone !== 1 || !Touch.down) return;
        var cx = Touch.ox, cy = Touch.oy;
        System.drawCircle(cx, cy, TOUCH_STICK_MAX, PAL[C_DKGRAY]);
        var kx = cx + Math.round(Touch.moveSide * TOUCH_STICK_MAX);
        var ky = cy - Math.round(Touch.moveFwd * TOUCH_STICK_MAX);
        System.fillCircle(kx, ky, 9, PAL[C_LTGRAY]);
        System.fillCircle(kx, ky, 6, PAL[C_WHITE]);
    }

    function HUD_drawMessage() {
        if (Hud.messageTimer <= 0 || Hud.message.length === 0) return;
        var w = strWidth(Hud.message, 1) + 8;
        if (w > 190) w = 190;
        var x = 99 - (w >> 1);
        if (x < 2) x = 2;
        System.fillRect(x, VIEW_H - 30, w, 13, PAL[C_BLACK]);
        System.drawRect(x, VIEW_H - 30, w, 13, PAL[C_GRAY]);
        drawText(Hud.message, x + 4, VIEW_H - 27, PAL[C_CREAM], 1);
    }

    function HUD_drawViewOverlay() {
        HUD_drawKeycards();
        HUD_drawCrosshair();
        HUD_drawStick();
        HUD_drawMessage();
        if (CFG.showFps) {
            drawText(fpsValue + " FPS", 3, VIEW_H - 11, PAL[C_LTGREEN], 1);
        }
    }

    function HUD_tickTimers(dt) {
        if (Hud.messageTimer > 0) Hud.messageTimer -= dt;
        if (viewFlashRed > 0) {
            viewFlashRed -= dt;
            if (viewFlashRed < 0) viewFlashRed = 0;
        }
        if (viewFlashYellow > 0) {
            viewFlashYellow -= dt;
            if (viewFlashYellow < 0) viewFlashYellow = 0;
        }
        if (Hud.rampageTimer > 0) {
            Hud.rampageTimer -= dt;
            if (Hud.rampageTimer <= 0) Hud.rampageKills = 0;
        }
        if (Hud.bannerTimer > 0) Hud.bannerTimer -= dt;
    }


    // =========================================================================
    // 42. AUTOMAP
    // =========================================================================
    var MAP_CELL_PX = 4;
    var mapMarkTick = 0;

    function Automap_init() {
        World.seen = new Uint8Array(MAP_CELLS);
    }

    // Cheap visibility marking - 24 rays swept from the marine.
    function Automap_markSeen() {
        var a, s, ax, ay, cx, cy, i;
        var seen = World.seen;
        var ox = Player.x, oy = Player.y;
        seen[(oy | 0) * MAP_W + (ox | 0)] = 1;
        for (a = 0; a < 24; a++) {
            var ang = (a / 24) * TWO_PI;
            ax = FM.cos(ang); ay = FM.sin(ang);
            for (s = 0.4; s < 14; s += 0.4) {
                cx = (ox + ax * s) | 0;
                cy = (oy + ay * s) | 0;
                if (cx < 0 || cy < 0 || cx >= MAP_W || cy >= MAP_H) break;
                i = cy * MAP_W + cx;
                seen[i] = 1;
                if (solidAt(cx, cy)) break;
            }
        }
    }

    function Automap_draw() {
        var mw = MAP_W * MAP_CELL_PX, mh = MAP_H * MAP_CELL_PX;
        var ox = (SCREEN_W - mw) >> 1, oy = (SCREEN_H - mh) >> 1;
        if (ox < 0) ox = 0;
        if (oy < 0) oy = 0;

        System.fillRect(0, 0, SCREEN_W, SCREEN_H, PAL[C_BLACK]);
        System.fillRect(ox - 2, oy - 2, mw + 4, mh + 4, PAL[C_INK]);
        System.drawRect(ox - 2, oy - 2, mw + 4, mh + 4, PAL[C_GRAY]);

        var x, y, i, c, col;
        for (y = 0; y < MAP_H; y++) {
            for (x = 0; x < MAP_W; x++) {
                i = y * MAP_W + x;
                if (!World.seen[i]) continue;
                c = World.map[i];
                if (c === CELL_SOLID) col = PAL[C_DKGRAY];
                else if (c === CELL_DOOR) {
                    var d = World.doors[World.doorAt[i]];
                    if (d.kind === DOOR_BLUE) col = PAL[C_BLUE];
                    else if (d.kind === DOOR_RED) col = PAL[C_RED];
                    else if (d.kind === DOOR_YELLOW) col = PAL[C_LTGOLD];
                    else if (d.kind === DOOR_SECRET) col = PAL[C_PURPLE];
                    else col = PAL[C_BROWN];
                } else col = PAL[C_DKGREEN];
                System.fillRect(ox + x * MAP_CELL_PX, oy + y * MAP_CELL_PX,
                    MAP_CELL_PX - 1, MAP_CELL_PX - 1, col);
            }
        }

        // items and monsters still alive
        var k;
        for (k = 0; k < MAX_ENT; k++) {
            if (E_TY[k] === ET_NONE) continue;
            x = (E_X[k] | 0); y = (E_Y[k] | 0);
            if (x < 0 || y < 0 || x >= MAP_W || y >= MAP_H) continue;
            if (!World.seen[y * MAP_W + x]) continue;
            c = E_TY[k];
            if (c === ET_MONSTER) {
                if (E_ST[k] === MS_DEAD || E_ST[k] === MS_DYING) continue;
                col = PAL[C_BRIGHTRED];
            } else if (c === ET_ITEM) {
                col = (E_MON[k] === IT_EXIT) ? PAL[C_LTGREEN] : PAL[C_LTGOLD];
            } else continue;
            System.fillRect(ox + x * MAP_CELL_PX, oy + y * MAP_CELL_PX,
                MAP_CELL_PX - 1, MAP_CELL_PX - 1, col);
        }

        // the marine
        var px = ox + Player.x * MAP_CELL_PX;
        var py = oy + Player.y * MAP_CELL_PX;
        System.fillCircle(px, py, 3, PAL[C_WHITE]);
        System.drawLine(px, py,
            px + FM.cos(Player.angle) * 9, py + FM.sin(Player.angle) * 9, PAL[C_LTGREEN]);

        // header + footer
        System.fillRect(0, 0, SCREEN_W, 15, PAL[C_BLACK]);
        drawTextC("AUTOMAP - " + World.name, SCREEN_W >> 1, 3, PAL[C_LTGOLD], 1);
        System.fillRect(0, SCREEN_H - 15, SCREEN_W, 15, PAL[C_BLACK]);
        drawTextC("KILLS " + Player.kills + "/" + World.totalMonsters +
            "  ITEMS " + Player.items + "/" + World.totalItems +
            "  SECRETS " + Player.secrets + "/" + World.totalSecrets,
            SCREEN_W >> 1, SCREEN_H - 12, PAL[C_LTGRAY], 1);
        drawTextC("TAP TO RESUME", SCREEN_W >> 1, 18, PAL[C_GRAY], 1);
    }


// =========================================================================
// 43. USER INTERFACE HELPERS
// =========================================================================
var tapNow = false, tapX = 0, tapY = 0;
var lastUiClickMs = 0;

function UI_update() {
    tapNow = Touch.consumeTap();
    tapX = Touch.px;
    tapY = Touch.py;
}

function uiButton(x, y, w, h, label, enabled, font) {
    var f = font || 2;
    var pressed = Touch.down && pointInRect(Touch.px, Touch.py, x, y, w, h);
    var body = pressed ? PAL[C_GOLD] : (enabled ? PAL[C_GRAY] : PAL[C_INK]);
    var light = pressed ? PAL[C_CREAM] : (enabled ? PAL[C_LTGRAY] : PAL[C_DKGRAY]);
    var dark = pressed ? PAL[C_BROWN] : PAL[C_DKGRAY];
    bevelPanel(x, y, w, h, body, light, dark);
    var th = (f === 4) ? 24 : (f === 2) ? 14 : 8;
    drawTextC(label, x + (w >> 1), y + ((h - th) >> 1),
        enabled ? (pressed ? PAL[C_BLACK] : PAL[C_WHITE]) : PAL[C_DKGRAY], f);
}

// Single-click trigger with 200ms hardware debounce and instant tap consumption.
// Prevents double-presses and contact bounce on physical touch screens and keyboards.
function uiClicked(x, y, w, h) {
    if (!tapNow) return false;
    var t = nowMs();
    if (t - lastUiClickMs < 200) return false;
    if (pointInRect(tapX, tapY, x, y, w, h)) {
        tapNow = false;             // Consume tap so no other button or frame re-entry triggers
        lastUiClickMs = t;
        if (Touch.clearLatches) Touch.clearLatches();
        return true;
    }
    return false;
}

function uiPanel(x, y, w, h, title) {
    bevelPanel(x, y, w, h, PAL[C_DKGRAY], PAL[C_GRAY], PAL[C_BLACK]);
    System.fillRect(x + 2, y + 2, w - 4, 15, PAL[C_MAROON]);
    System.fillRect(x + 2, y + 2, w - 4, 1, PAL[C_RED]);
    if (title) drawTextC(title, x + (w >> 1), y + 5, PAL[C_CREAM], 1);
}

// Big blocky "DOOM" title made from filled rectangles.
function UI_drawDoomLogo(cx, cy, sc) {
    var m = PAL[C_RED], h = PAL[C_BRIGHTRED], s = PAL[C_DKGRAY];
    // D
    System.fillRect(cx - 60 * sc, cy - 20 * sc, 14 * sc, 40 * sc, m);
    System.fillRect(cx - 60 * sc, cy - 20 * sc, 30 * sc, 6 * sc, m);
    System.fillRect(cx - 60 * sc, cy + 14 * sc, 30 * sc, 6 * sc, m);
    System.fillRect(cx - 36 * sc, cy - 14 * sc, 6 * sc, 28 * sc, m);
    System.fillRect(cx - 44 * sc, cy - 12 * sc, 8 * sc, 6 * sc, h);
    // two O's
    System.fillRect(cx - 24 * sc, cy - 20 * sc, 22 * sc, 6 * sc, m);
    System.fillRect(cx - 24 * sc, cy + 14 * sc, 22 * sc, 6 * sc, m);
    System.fillRect(cx - 24 * sc, cy - 20 * sc, 6 * sc, 40 * sc, m);
    System.fillRect(cx - 8 * sc, cy - 20 * sc, 6 * sc, 40 * sc, m);
    System.fillRect(cx - 16 * sc, cy - 10 * sc, 10 * sc, 10 * sc, s);
    System.fillRect(cx + 4 * sc, cy - 20 * sc, 22 * sc, 6 * sc, m);
    System.fillRect(cx + 4 * sc, cy + 14 * sc, 22 * sc, 6 * sc, m);
    System.fillRect(cx + 4 * sc, cy - 20 * sc, 6 * sc, 40 * sc, m);
    System.fillRect(cx + 20 * sc, cy - 20 * sc, 6 * sc, 40 * sc, m);
    System.fillRect(cx + 12 * sc, cy - 10 * sc, 10 * sc, 10 * sc, s);
    // M
    System.fillRect(cx + 30 * sc, cy - 20 * sc, 6 * sc, 40 * sc, m);
    System.fillRect(cx + 52 * sc, cy - 20 * sc, 6 * sc, 40 * sc, m);
    System.fillRect(cx + 30 * sc, cy - 20 * sc, 28 * sc, 5 * sc, m);
    System.fillRect(cx + 38 * sc, cy - 16 * sc, 6 * sc, 14 * sc, m);
    System.fillRect(cx + 44 * sc, cy - 16 * sc, 6 * sc, 14 * sc, m);
}

// =========================================================================
// 44. TITLE SCREEN
// =========================================================================
function Screen_title(dt) {
    System.fillRect(0, 0, SCREEN_W, SCREEN_H, PAL[C_INK]);
    var y, cx = SCREEN_W >> 1;
    for (y = 0; y < SCREEN_H; y += 8) {
        System.fillRect(0, y, SCREEN_W, 4, (y & 16) ? PAL[C_MAROON] : PAL[C_DKRED]);
    }

    var btnW = Math.min(220, SCREEN_W - 30);
    var btnX = (SCREEN_W - btnW) >> 1;

    if (IS_LANDSCAPE) {
        // LilyGO T-Deck Plus (320x240 landscape)
        System.fillRect(0, 30, SCREEN_W, 190, PAL[C_BLACK]);
        System.fillRect(0, 30, SCREEN_W, 2, PAL[C_MAROON]);
        UI_drawDoomLogo(cx, 44, 1);
        drawTextC("K R Y O N O S   E D I T I O N", cx, 74, PAL[C_LTGOLD], 1);
        System.fillRect(cx - 70, 84, 140, 1, PAL[C_MAROON]);

        uiButton(btnX, 94, btnW, 28, "NEW GAME", true, 2);
        uiButton(btnX, 126, btnW, 26, "SKILL: " + SKILL_NAME[Save.data.skill], true, 1);

        var halfW = (btnW - 6) >> 1;
        uiButton(btnX, 156, halfW, 26, "OPTIONS", true, 1);
        uiButton(btnX + halfW + 6, 156, halfW, 26, "HI-SCORES", true, 1);
        uiButton(btnX, 186, btnW, 26, "EXIT TO KRYONOS", true, 1);

        if (uiClicked(btnX, 94, btnW, 28)) { Play_sound(SND_MENU); return "LEVELS"; }
        if (uiClicked(btnX, 126, btnW, 26)) { Play_sound(SND_MENU); return "SKILL"; }
        if (uiClicked(btnX, 156, halfW, 26)) { Play_sound(SND_MENU); return "OPTIONS"; }
        if (uiClicked(btnX + halfW + 6, 156, halfW, 26)) { Play_sound(SND_MENU); return "SCORES"; }
        if (uiClicked(btnX, 186, btnW, 26)) { Play_sound(SND_MENU); return "EXIT"; }
    } else {
        // Portrait Board (240x320)
        System.fillRect(0, 60, SCREEN_W, 200, PAL[C_BLACK]);
        System.fillRect(0, 60, SCREEN_W, 2, PAL[C_MAROON]);
        UI_drawDoomLogo(cx, 92, 1);
        drawTextC("K R Y O N O S   E D I T I O N", cx, 126, PAL[C_LTGOLD], 1);
        System.fillRect(cx - 60, 140, 120, 1, PAL[C_MAROON]);

        uiButton(btnX, 156, btnW, 34, "NEW GAME", true, 2);
        uiButton(btnX, 196, btnW, 34, "SKILL: " + SKILL_NAME[Save.data.skill], true, 1);
        var hW = (btnW - 8) >> 1;
        uiButton(btnX, 234, hW, 30, "OPTIONS", true, 1);
        uiButton(btnX + hW + 8, 234, hW, 30, "HI-SCORES", true, 1);
        uiButton(btnX, 274, btnW, 34, "EXIT TO KRYONOS", true, 1);

        if (uiClicked(btnX, 156, btnW, 34)) { Play_sound(SND_MENU); return "LEVELS"; }
        if (uiClicked(btnX, 196, btnW, 34)) { Play_sound(SND_MENU); return "SKILL"; }
        if (uiClicked(btnX, 234, hW, 30)) { Play_sound(SND_MENU); return "OPTIONS"; }
        if (uiClicked(btnX + hW + 8, 234, hW, 30)) { Play_sound(SND_MENU); return "SCORES"; }
        if (uiClicked(btnX, 274, btnW, 34)) { Play_sound(SND_MENU); return "EXIT"; }
    }

    // Keyboard & Trackball menu navigation
    if (typeof Keyboard !== "undefined" && Keyboard.getKey) {
        var mk = Keyboard.getKey();
        if (mk === " " || mk === "\r" || mk === "\n") { Play_sound(SND_MENU); return "LEVELS"; }
        if (mk === "o" || mk === "O") { Play_sound(SND_MENU); return "OPTIONS"; }
        if (mk === "s" || mk === "S") { Play_sound(SND_MENU); return "SKILL"; }
        if (mk === "\x1b" || mk === "q" || mk === "Q") { Play_sound(SND_MENU); return "EXIT"; }
    }
    if (typeof Trackball !== "undefined" && Trackball.isClicked && Trackball.isClicked()) {
        Play_sound(SND_MENU); return "LEVELS";
    }
    return null;
}

// =========================================================================
// 45. SKILL SELECT
// =========================================================================
function Screen_skill(dt) {
    System.fillRect(0, 0, SCREEN_W, SCREEN_H, PAL[C_BLACK]);
    var panW = Math.min(290, SCREEN_W - 12);
    var panX = (SCREEN_W - panW) >> 1;
    var btnW = Math.min(260, SCREEN_W - 24);
    var btnX = (SCREEN_W - btnW) >> 1;

    if (IS_LANDSCAPE) {
        uiPanel(panX, 4, panW, 26, "CHOOSE YOUR SKILL");
        var i, y, bH = 26;
        for (i = 0; i < 5; i++) {
            y = 36 + i * 32;
            uiButton(btnX, y, btnW, bH, SKILL_NAME[i], true, 1);
            if (Save.data.skill === i) {
                System.drawRect(btnX - 2, y - 2, btnW + 4, bH + 4, PAL[C_LTGOLD]);
            }
            if (uiClicked(btnX, y, btnW, bH)) {
                Save.data.skill = i;
                Save.save();
                Play_sound(SND_MENU);
                return "TITLE";
            }
        }
        uiButton(btnX, 202, 100, 26, "< BACK", true, 1);
        if (uiClicked(btnX, 202, 100, 26)) { Play_sound(SND_MENU); return "TITLE"; }
    } else {
        uiPanel(panX, 8, panW, 56, "CHOOSE YOUR SKILL");
        var i, y;
        for (i = 0; i < 5; i++) {
            y = 74 + i * 38;
            uiButton(btnX, y, btnW, 32, SKILL_NAME[i], true, 1);
            if (Save.data.skill === i) {
                System.drawRect(btnX - 2, y - 2, btnW + 4, 36, PAL[C_LTGOLD]);
            }
            if (uiClicked(btnX, y, btnW, 32)) {
                Save.data.skill = i;
                Save.save();
                Play_sound(SND_MENU);
                return "TITLE";
            }
        }
        uiButton(btnX, 276, 100, 30, "< BACK", true, 1);
        if (uiClicked(btnX, 276, 100, 30)) { Play_sound(SND_MENU); return "TITLE"; }
    }

    if (typeof Keyboard !== "undefined" && Keyboard.getKey) {
        var sk = Keyboard.getKey();
        if (sk === "\x1b" || sk === "\b" || sk === "b" || sk === "B") { Play_sound(SND_MENU); return "TITLE"; }
        if (sk >= "1" && sk <= "5") {
            Save.data.skill = (sk.charCodeAt(0) - 49);
            Save.save();
            Play_sound(SND_MENU);
            return "TITLE";
        }
    }
    return null;
}


    // =========================================================================
    // 46. LEVEL SELECT
    // =========================================================================
    function Screen_levels(dt) {
        System.fillRect(0, 0, SCREEN_W, SCREEN_H, PAL[C_BLACK]);
        var cx = SCREEN_W >> 1;
        var panW = Math.min(300, SCREEN_W - 16);
        var panX = (SCREEN_W - panW) >> 1;

        if (IS_LANDSCAPE) {
            uiPanel(panX, 4, panW, 26, "SELECT MISSION");
            drawTextC("SKILL: " + SKILL_NAME[Save.data.skill], cx, 18, PAL[C_GRAY], 1);

            var i, y, unlocked;
            for (i = 0; i < NUM_LEVELS; i++) {
                y = 34 + i * 52;
                unlocked = (i <= Save.data.unlockedLevel);
                uiPanel(panX, y, panW, 46, null);
                System.fillRect(panX + 2, y + 2, panW - 4, 13, unlocked ? PAL[C_MAROON] : PAL[C_INK]);
                drawText("E1M" + (i + 1) + "  " + LEVELS[i].name, panX + 6, y + 4,
                    unlocked ? PAL[C_CREAM] : PAL[C_DKGRAY], 1);
                if (unlocked) {
                    drawText("PAR " + LEVELS[i].par + "s   BEST " +
                        ((Save.data.bestTime[i] > 0) ? (Save.data.bestTime[i] + "s") : "--"),
                        panX + 6, y + 18, PAL[C_LTGRAY], 1);
                    drawText("KILLS " + Save.data.maxKills[i] + "/" + LEVELS[i].monsters.length +
                        "  ITEMS " + Save.data.maxItems[i] + "/" + LEVELS[i].items.length,
                        panX + 6, y + 30, PAL[C_GREEN], 1);
                } else {
                    drawText("LOCKED - CLEAR PREVIOUS MISSION", panX + 6, y + 22, PAL[C_DKRED], 1);
                }
                if (unlocked && uiClicked(panX, y, panW, 46)) {
                    Play_sound(SND_MENU);
                    return "START:" + i;
                }
            }

            uiButton(panX, 198, 100, 26, "< BACK", true, 1);
            if (uiClicked(panX, 198, 100, 26)) { Play_sound(SND_MENU); return "TITLE"; }
        } else {
            uiPanel(panX, 8, panW, 46, "SELECT MISSION");
            drawTextC("SKILL: " + SKILL_NAME[Save.data.skill], cx, 40, PAL[C_GRAY], 1);

            var i, y, unlocked;
            for (i = 0; i < NUM_LEVELS; i++) {
                y = 60 + i * 60;
                unlocked = (i <= Save.data.unlockedLevel);
                uiPanel(panX, y, panW, 52, null);
                System.fillRect(panX + 2, y + 2, panW - 4, 15, unlocked ? PAL[C_MAROON] : PAL[C_INK]);
                drawText("E1M" + (i + 1) + "  " + LEVELS[i].name, panX + 6, y + 6,
                    unlocked ? PAL[C_CREAM] : PAL[C_DKGRAY], 1);
                if (unlocked) {
                    drawText("PAR " + LEVELS[i].par + "s   BEST " +
                        ((Save.data.bestTime[i] > 0) ? (Save.data.bestTime[i] + "s") : "--"),
                        panX + 6, y + 20, PAL[C_LTGRAY], 1);
                    drawText("KILLS " + Save.data.maxKills[i] + "/" + LEVELS[i].monsters.length +
                        "  ITEMS " + Save.data.maxItems[i] + "/" + LEVELS[i].items.length,
                        panX + 6, y + 34, PAL[C_GREEN], 1);
                } else {
                    drawText("LOCKED - CLEAR THE PREVIOUS MISSION", panX + 6, y + 24, PAL[C_DKRED], 1);
                }
                if (unlocked && uiClicked(panX, y, panW, 52)) {
                    Play_sound(SND_MENU);
                    return "START:" + i;
                }
            }

            uiButton(panX, 262, 100, 30, "< BACK", true, 1);
            if (uiClicked(panX, 262, 100, 30)) { Play_sound(SND_MENU); return "TITLE"; }
        }

        if (typeof Keyboard !== "undefined" && Keyboard.getKey) {
            var lk = Keyboard.getKey();
            if (lk === "\x1b" || lk === "\b" || lk === "b" || lk === "B") { Play_sound(SND_MENU); return "TITLE"; }
            if (lk >= "1" && lk <= "3") {
                var lIdx = (lk.charCodeAt(0) - 49);
                if (lIdx <= Save.data.unlockedLevel) { Play_sound(SND_MENU); return "START:" + lIdx; }
            }
        }
        return null;
    }

    // =========================================================================
    // 47. OPTIONS
    // =========================================================================
    function Screen_options(dt) {
        System.fillRect(0, 0, SCREEN_W, SCREEN_H, PAL[C_BLACK]);
        var cx = SCREEN_W >> 1;
        var panW = Math.min(300, SCREEN_W - 16);
        var panX = (SCREEN_W - panW) >> 1;
        var btnRightX = panX + panW - 90;
        var btnMinusX = panX + panW - 90;
        var btnPlusX  = panX + panW - 44;
        var valX      = panX + panW - 105;

        var y = IS_LANDSCAPE ? 28 : 46;
        var yStep = IS_LANDSCAPE ? 25 : 30;

        uiPanel(panX, 4, panW, IS_LANDSCAPE ? 22 : 30, "OPTIONS");

        drawText("RENDER QUALITY", panX + 8, y + 5, PAL[C_LTGRAY], 1);
        drawTextC("" + CFG.renderScale, valX, y + 4, PAL[C_LTGOLD], 2);
        uiButton(btnMinusX, y, 40, 22, "-", CFG.renderScale > 1, 2);
        uiButton(btnPlusX, y, 40, 22, "+", CFG.renderScale < 3, 2);
        if (uiClicked(btnMinusX, y, 40, 22) && CFG.renderScale > 1) {
            CFG.renderScale--;
            Renderer_setup();
            Save.save();
            Play_sound(SND_MENU);
        }
        if (uiClicked(btnPlusX, y, 40, 22) && CFG.renderScale < 3) {
            CFG.renderScale++;
            Renderer_setup();
            Save.save();
            Play_sound(SND_MENU);
        }
        y += yStep;

        drawText("SOUND FX", panX + 8, y + 5, PAL[C_LTGRAY], 1);
        uiButton(btnRightX, y, 86, 22, CFG.sfx ? "ON" : "OFF", true, 2);
        if (uiClicked(btnRightX, y, 86, 22)) {
            CFG.sfx = !CFG.sfx;
            if (!CFG.sfx) Sound.stop();
            Save.save();
            Play_sound(SND_MENU);
        }
        y += yStep;

        drawText("LOOK SPEED", panX + 8, y + 5, PAL[C_LTGRAY], 1);
        drawTextC(CFG.sensitivity.toFixed(1), valX, y + 4, PAL[C_LTGOLD], 2);
        uiButton(btnMinusX, y, 40, 22, "-", CFG.sensitivity > 0.4, 2);
        uiButton(btnPlusX, y, 40, 22, "+", CFG.sensitivity < 2.4, 2);
        if (uiClicked(btnMinusX, y, 40, 22) && CFG.sensitivity > 0.4) {
            CFG.sensitivity = Math.round((CFG.sensitivity - 0.2) * 10) / 10;
            Save.save();
            Play_sound(SND_MENU);
        }
        if (uiClicked(btnPlusX, y, 40, 22) && CFG.sensitivity < 2.4) {
            CFG.sensitivity = Math.round((CFG.sensitivity + 0.2) * 10) / 10;
            Save.save();
            Play_sound(SND_MENU);
        }
        y += yStep;

        drawText("SCREEN SHAKE", panX + 8, y + 5, PAL[C_LTGRAY], 1);
        uiButton(btnRightX, y, 86, 22, CFG.screenShake ? "ON" : "OFF", true, 2);
        if (uiClicked(btnRightX, y, 86, 22)) {
            CFG.screenShake = !CFG.screenShake;
            if (!CFG.screenShake && typeof Player !== "undefined") {
                Player.shakeAngle = 0;
                Player.shakeY = 0;
            }
            Save.save();
            Play_sound(SND_MENU);
        }
        y += yStep;

        drawText("SHOW FPS", panX + 8, y + 5, PAL[C_LTGRAY], 1);
        uiButton(btnRightX, y, 86, 22, CFG.showFps ? "ON" : "OFF", true, 2);
        if (uiClicked(btnRightX, y, 86, 22)) {
            CFG.showFps = !CFG.showFps;
            Save.save();
            Play_sound(SND_MENU);
        }
        y += yStep + 2;

        // hardware readout
        var info = null;
        try { if (System.getInfo) info = System.getInfo(); } catch (e) { info = null; }
        if (info) {
            drawText("FREE RAM " + Math.round(info.freeRAM / 1024) + "K   CPU " + info.cpuFreqMHz + "MHz", panX + 8, y, PAL[C_GREEN], 1);
            y += 11;
            drawText("CHIP " + info.chipModel + "  MODE " + (DISPLAY_MODE === MODE_FULL ? "KRYON3D" : DISPLAY_MODE === MODE_SPRITE ? "SPRITE" : "DIRECT"), panX + 8, y, PAL[C_GREEN], 1);
        } else {
            drawText("BUFFER MODE: " + (DISPLAY_MODE === MODE_FULL ? "KRYON3D" : DISPLAY_MODE === MODE_SPRITE ? "SPRITE DMA" : "DIRECT"), panX + 8, y, PAL[C_ORANGE], 1);
        }

        var backY = IS_LANDSCAPE ? 204 : 276;
        var backH = IS_LANDSCAPE ? 26 : 30;
        uiButton(panX, backY, 180, backH, "< BACK", true, 1);
        if (uiClicked(panX, backY, 180, backH)) { Save.save(); Play_sound(SND_MENU); return "BACK"; }

        if (typeof Keyboard !== "undefined" && Keyboard.getKey) {
            var ok = Keyboard.getKey();
            if (ok === "\x1b" || ok === "\b" || ok === "b" || ok === "B") { Save.save(); Play_sound(SND_MENU); return "BACK"; }
        }
        return null;
    }


    // =========================================================================
    // 48. SERVICE RECORD SCREEN
    // =========================================================================
    function Screen_scores(dt) {
        var i, y;
        System.fillRect(0, 0, SCREEN_W, SCREEN_H, PAL[C_BLACK]);
        var panW = Math.min(300, SCREEN_W - 16);
        var panX = (SCREEN_W - panW) >> 1;

        if (IS_LANDSCAPE) {
            uiPanel(panX, 4, panW, 22, "SERVICE RECORD");
            for (i = 0; i < NUM_LEVELS; i++) {
                y = 28 + i * 42;
                uiPanel(panX, y, panW, 38, null);
                drawText("E1M" + (i + 1) + " " + LEVELS[i].name, panX + 6, y + 4, PAL[C_CREAM], 1);
                drawText("KILLS " + Save.data.maxKills[i] + "/" + LEVELS[i].monsters.length +
                    "  ITEMS " + Save.data.maxItems[i] + "/" + LEVELS[i].items.length,
                    panX + 6, y + 16, PAL[C_LTGRAY], 1);
                drawText("BEST TIME " + ((Save.data.bestTime[i] > 0) ?
                    (Save.data.bestTime[i] + "s") : "--"), panX + 6, y + 27, PAL[C_LTGOLD], 1);
            }
            drawText("TOTAL KILLS " + Save.data.totalKills + "  DEATHS " + Save.data.totalDeaths + "  SECRETS " + Save.data.secretsFound, panX + 4, 160, PAL[C_GREEN], 1);
            uiButton(panX, 198, 100, 26, "< BACK", true, 1);
            if (uiClicked(panX, 198, 100, 26)) { Play_sound(SND_MENU); return "TITLE"; }
        } else {
            uiPanel(panX, 8, panW, 30, "SERVICE RECORD");
            for (i = 0; i < NUM_LEVELS; i++) {
                y = 46 + i * 58;
                uiPanel(panX, y, panW, 50, null);
                drawText("E1M" + (i + 1) + " " + LEVELS[i].name, panX + 6, y + 8, PAL[C_CREAM], 1);
                drawText("KILLS " + Save.data.maxKills[i] + "/" + LEVELS[i].monsters.length +
                    "  ITEMS " + Save.data.maxItems[i] + "/" + LEVELS[i].items.length,
                    panX + 6, y + 21, PAL[C_LTGRAY], 1);
                drawText("BEST TIME " + ((Save.data.bestTime[i] > 0) ?
                    (Save.data.bestTime[i] + "s") : "--"), panX + 6, y + 33, PAL[C_LTGOLD], 1);
            }
            drawText("TOTAL KILLS " + Save.data.totalKills + "   DEATHS " + Save.data.totalDeaths +
                "   RUNS " + Save.data.gamesPlayed, panX + 4, 230, PAL[C_GREEN], 1);
            drawText("SECRETS DISCOVERED " + Save.data.secretsFound, panX + 4, 246, PAL[C_PURPLE], 1);

            uiButton(panX, 276, 120, 30, "< BACK", true, 1);
            if (uiClicked(panX, 276, 120, 30)) { Play_sound(SND_MENU); return "TITLE"; }
        }

        if (typeof Keyboard !== "undefined" && Keyboard.getKey) {
            var scKey = Keyboard.getKey();
            if (scKey === "\x1b" || scKey === "\b" || scKey === "b" || scKey === "B") { Play_sound(SND_MENU); return "TITLE"; }
        }
        return null;
    }


    // =========================================================================
    // 49. PAUSE / INTERMISSION / DEATH / VICTORY SCREENS
    // =========================================================================
    function Screen_pause() {
        var cx = SCREEN_W >> 1;
        var panW = Math.min(260, SCREEN_W - 20);
        var panX = (SCREEN_W - panW) >> 1;
        var btnW = panW - 24;
        var btnX = panX + 12;

        if (IS_LANDSCAPE) {
            uiPanel(panX, 8, panW, 194, "PAUSED");
            drawTextC(World.name + "  " + SKILL_NAME[World.skill], cx, 24, PAL[C_LTGRAY], 1);
            uiButton(btnX, 38, btnW, 26, "RESUME", true, 2);
            uiButton(btnX, 68, btnW, 26, "OPTIONS", true, 2);
            uiButton(btnX, 98, btnW, 26, "RESTART LEVEL", true, 1);
            uiButton(btnX, 128, btnW, 26, "QUIT TO TITLE", true, 1);
            drawTextC("KILLS " + Player.kills + "/" + World.totalMonsters +
                "  ITEMS " + Player.items + "/" + World.totalItems, cx, 160, PAL[C_GREEN], 1);
            drawTextC("SECRETS " + Player.secrets + "/" + World.totalSecrets, cx, 172, PAL[C_LTGOLD], 1);

            if (uiClicked(btnX, 38, btnW, 26)) { Play_sound(SND_MENU); return "RESUME"; }
            if (uiClicked(btnX, 68, btnW, 26)) { Play_sound(SND_MENU); return "OPTIONS"; }
            if (uiClicked(btnX, 98, btnW, 26)) { Play_sound(SND_MENU); return "RESTART"; }
            if (uiClicked(btnX, 128, btnW, 26)) { Play_sound(SND_MENU); return "QUIT"; }
        } else {
            uiPanel(panX, 50, panW, 210, "PAUSED");
            drawTextC(World.name + "  " + SKILL_NAME[World.skill], cx, 66, PAL[C_LTGRAY], 1);
            uiButton(btnX, 84, btnW, 32, "RESUME", true, 2);
            uiButton(btnX, 122, btnW, 32, "OPTIONS", true, 2);
            uiButton(btnX, 160, btnW, 32, "RESTART LEVEL", true, 1);
            uiButton(btnX, 198, btnW, 30, "QUIT TO TITLE", true, 1);

            drawTextC("KILLS " + Player.kills + "/" + World.totalMonsters +
                "   ITEMS " + Player.items + "/" + World.totalItems +
                "   SECRETS " + Player.secrets + "/" + World.totalSecrets,
                cx, 234, PAL[C_GREEN], 1);

            if (uiClicked(btnX, 84, btnW, 32)) { Play_sound(SND_MENU); return "RESUME"; }
            if (uiClicked(btnX, 122, btnW, 32)) { Play_sound(SND_MENU); return "OPTIONS"; }
            if (uiClicked(btnX, 160, btnW, 32)) { Play_sound(SND_MENU); return "RESTART"; }
            if (uiClicked(btnX, 198, btnW, 30)) { Play_sound(SND_MENU); return "QUIT"; }
        }

        if (typeof Keyboard !== "undefined" && Keyboard.getKey) {
            var pk = Keyboard.getKey();
            if (pk === " " || pk === "\r" || pk === "\n" || pk === "p" || pk === "P") { Play_sound(SND_MENU); return "RESUME"; }
            if (pk === "o" || pk === "O") { Play_sound(SND_MENU); return "OPTIONS"; }
            if (pk === "r" || pk === "R") { Play_sound(SND_MENU); return "RESTART"; }
            if (pk === "\x1b" || pk === "q" || pk === "Q") { Play_sound(SND_MENU); return "QUIT"; }
        }
        return null;
    }

    function statRow(label, value, y, col) {
        var cx = SCREEN_W >> 1;
        drawText(label, cx - 90, y, PAL[C_LTGRAY], 1);
        drawTextC(value, cx + 50, y, col, 2);
    }

    function Screen_intermission() {
        System.fillRect(0, 0, SCREEN_W, SCREEN_H, PAL[C_BLACK]);
        var cx = SCREEN_W >> 1;
        var panW = Math.min(280, SCREEN_W - 16);
        var panX = (SCREEN_W - panW) >> 1;
        var btnW = Math.min(220, panW);
        var btnX = (SCREEN_W - btnW) >> 1;

        uiPanel(panX, 6, panW, 36, null);
        drawTextC("MISSION COMPLETE", cx, 12, PAL[C_LTGOLD], 2);
        drawTextC("E1M" + (World.levelIndex + 1) + "  " + World.name, cx, 28, PAL[C_CREAM], 1);

        var kp = Math.round(Player.kills * 100 / Math.max(1, World.totalMonsters));
        var ip = Math.round(Player.items * 100 / Math.max(1, World.totalItems));
        var sp = Math.round(Player.secrets * 100 / Math.max(1, World.totalSecrets));
        var t = Math.round(Player.levelTime);

        var cardY = 46;
        var cardH = IS_LANDSCAPE ? 96 : 130;
        uiPanel(panX, cardY, panW, cardH, null);
        statRow("KILLS", Player.kills + "/" + World.totalMonsters + " (" + kp + "%)", cardY + 12, COL_LTGREEN);
        statRow("ITEMS", Player.items + "/" + World.totalItems + " (" + ip + "%)", cardY + 34, COL_GOLD);
        statRow("SECRETS", Player.secrets + "/" + World.totalSecrets + " (" + sp + "%)", cardY + 56, COL_PURPLE);
        statRow("TIME", t + "s  PAR " + World.par + "s", cardY + 76, (t <= World.par) ? COL_LTGREEN : COL_ORANGE);

        var bNextY = IS_LANDSCAPE ? 148 : 200;
        var bQuitY = IS_LANDSCAPE ? 178 : 240;
        var bH = IS_LANDSCAPE ? 26 : 32;

        uiButton(btnX, bNextY, btnW, bH, "NEXT MISSION", true, 2);
        uiButton(btnX, bQuitY, btnW, bH, "QUIT TO TITLE", true, 1);

        if (uiClicked(btnX, bNextY, btnW, bH)) { Play_sound(SND_MENU); return "NEXT"; }
        if (uiClicked(btnX, bQuitY, btnW, bH)) { Play_sound(SND_MENU); return "QUIT"; }

        if (typeof Keyboard !== "undefined" && Keyboard.getKey) {
            var ik = Keyboard.getKey();
            if (ik === " " || ik === "\r" || ik === "\n") { Play_sound(SND_MENU); return "NEXT"; }
            if (ik === "\x1b" || ik === "q" || ik === "Q") { Play_sound(SND_MENU); return "QUIT"; }
        }
        return null;
    }

    function Screen_death() {
        System.fillRect(0, 0, SCREEN_W, SCREEN_H, PAL[C_BLACK]);
        var cx = SCREEN_W >> 1;
        var y;
        for (y = 0; y < SCREEN_H; y += 8) {
            System.fillRect(0, y, SCREEN_W, 3, PAL[C_DKRED]);
        }

        var panW = Math.min(260, SCREEN_W - 20);
        var panX = (SCREEN_W - panW) >> 1;
        var btnW = panW - 20;
        var btnX = panX + 10;

        var boxY = IS_LANDSCAPE ? 30 : 60;
        var boxH = IS_LANDSCAPE ? 90 : 120;
        System.fillRect(0, boxY, SCREEN_W, boxH, PAL[C_BLACK]);
        drawTextC("YOU DIED", cx, boxY + 14, PAL[C_BRED], 4);
        drawTextC("THE DEMONS LAUGH AT YOUR CORPSE", cx, boxY + 46, PAL[C_MAROON], 1);
        drawTextC("E1M" + (World.levelIndex + 1) + " " + World.name + "  KILLS " + Player.kills + "/" + World.totalMonsters, cx, boxY + 62, PAL[C_LTGRAY], 1);

        var rBtnY = IS_LANDSCAPE ? 134 : 200;
        var qBtnY = IS_LANDSCAPE ? 168 : 240;
        var bH = IS_LANDSCAPE ? 28 : 34;

        uiButton(btnX, rBtnY, btnW, bH, "TRY AGAIN", true, 2);
        uiButton(btnX, qBtnY, btnW, bH, "QUIT TO TITLE", true, 1);

        if (uiClicked(btnX, rBtnY, btnW, bH)) { Play_sound(SND_MENU); return "RETRY"; }
        if (uiClicked(btnX, qBtnY, btnW, bH)) { Play_sound(SND_MENU); return "QUIT"; }

        if (typeof Keyboard !== "undefined" && Keyboard.getKey) {
            var dk = Keyboard.getKey();
            if (dk === " " || dk === "\r" || dk === "\n" || dk === "r" || dk === "R") { Play_sound(SND_MENU); return "RETRY"; }
            if (dk === "\x1b" || dk === "q" || dk === "Q") { Play_sound(SND_MENU); return "QUIT"; }
        }
        return null;
    }

    function Screen_victory() {
        System.fillRect(0, 0, SCREEN_W, SCREEN_H, PAL[C_BLACK]);
        var cx = SCREEN_W >> 1;
        var y;
        for (y = 0; y < SCREEN_H; y += 10) {
            System.fillRect(0, y, SCREEN_W, 5, PAL[C_DKGREEN]);
        }

        var panW = Math.min(270, SCREEN_W - 20);
        var panX = (SCREEN_W - panW) >> 1;
        var btnW = panW - 20;
        var btnX = panX + 10;

        var boxY = IS_LANDSCAPE ? 16 : 40;
        System.fillRect(0, boxY, SCREEN_W, IS_LANDSCAPE ? 46 : 60, PAL[C_BLACK]);
        drawTextC("HELL IS SILENT", cx, boxY + 8, PAL[C_LTGREEN], 4);
        drawTextC("ALL THREE SECTORS HAVE BEEN CLEANSED", cx, boxY + 36, PAL[C_GREEN], 1);

        var total = Save.data.bestTime[0] + Save.data.bestTime[1] + Save.data.bestTime[2];
        var statY = boxY + (IS_LANDSCAPE ? 52 : 68);
        uiPanel(panX, statY, panW, IS_LANDSCAPE ? 52 : 74, null);
        drawText("KILLS " + Player.kills + "   ITEMS " + Player.items, panX + 10, statY + 8, PAL[C_LTGRAY], 1);
        drawText("SCORE " + Game_score + "   RUN TIME " + total + "s", panX + 10, statY + 24, PAL[C_LTGOLD], 2);

        var pBtnY = statY + (IS_LANDSCAPE ? 60 : 86);
        var qBtnY = pBtnY + (IS_LANDSCAPE ? 30 : 40);
        var bH = IS_LANDSCAPE ? 26 : 32;

        uiButton(btnX, pBtnY, btnW, bH, "PLAY AGAIN", true, 2);
        uiButton(btnX, qBtnY, btnW, bH, "QUIT TO TITLE", true, 1);

        if (uiClicked(btnX, pBtnY, btnW, bH)) { Play_sound(SND_MENU); return "RETRY"; }
        if (uiClicked(btnX, qBtnY, btnW, bH)) { Play_sound(SND_MENU); return "QUIT"; }

        if (typeof Keyboard !== "undefined" && Keyboard.getKey) {
            var vk = Keyboard.getKey();
            if (vk === " " || vk === "\r" || vk === "\n") { Play_sound(SND_MENU); return "RETRY"; }
            if (vk === "\x1b" || vk === "q" || vk === "Q") { Play_sound(SND_MENU); return "QUIT"; }
        }
        return null;
    }

    // Small red overlay used while the marine bleeds out.
    function drawFadeOverlay(t) {
        var n = Math.round(t * 9);
        for (var i = 0; i < n; i++) {
            System.fillRect(0, i * 8, SCREEN_W, 4, PAL[C_DKRED]);
        }
    }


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


    // =========================================================================
    // 51. PER FRAME LOGIC
    // =========================================================================
    function Game_updateWorld(dt) {
        Player_update(dt);
        updateMonsters(dt);
        updateProjectiles(dt);
        updateParticles(dt);
        updateDoors(dt);
        updateShake(dt);
        Automap_markTick(dt);
    }

    function Automap_markTick(dt) {
        mapMarkTick += dt;
        if (mapMarkTick >= 0.2) {
            mapMarkTick = 0;
            Automap_markSeen();
        }
    }

    // Intro banner shown for the first couple of seconds of a level.
    function drawIntroBanner() {
        var w = Math.min(260, SCREEN_W - 20), x = (SCREEN_W - w) >> 1, y = IS_LANDSCAPE ? 16 : 40;
        System.fillRect(x, y, w, 56, PAL[C_BLACK]);
        System.drawRect(x, y, w, 56, PAL[C_MAROON]);
        System.drawRect(x + 1, y + 1, w - 2, 54, PAL[C_DKRED]);
        drawTextC("E1M" + (World.levelIndex + 1) + "  " + World.name, SCREEN_W >> 1,
            y + 10, PAL[C_RED], 2);
        drawTextC(SKILL_NAME[World.skill], SCREEN_W >> 1, y + 30, PAL[C_LTGOLD], 1);
        drawTextC("KILLS 0/" + World.totalMonsters + "   ITEMS 0/" + World.totalItems +
            "   SECRETS 0/" + World.totalSecrets, SCREEN_W >> 1, y + 42, PAL[C_LTGRAY], 1);
    }

    function Main_iterate(dt) {
        var ms = dt * 1000;
        Touch.update(ms);
        UI_update();
        HUD_tickTimers(dt);

        // in-game buttons are handled once per frame, before anything is drawn
        if (World.loaded) {
            HUD_updateInput();
            Game_handleMenuButtons();
        }

        if (Game_state === ST_DYING) {
            Game_dyingTimer -= dt;
            if (Game_dyingTimer <= 0) Game_state = ST_DEAD;
        }

        // drawFrame performs a single unified rendering pass inside the double buffer
        // and returns any triggered action without duplicate screen evaluations.
        var act = drawFrame(dt);
        handleAction(act);
    }

    function handleAction(act) {
        var i;
        if (!act) return;

        if (act === "TITLE") { Game_state = ST_TITLE; return; }
        if (act === "SKILL") { Game_state = ST_SKILL; return; }
        if (act === "LEVELS") { Game_state = ST_LEVELS; return; }
        if (act === "SCORES") { Game_state = ST_SCORES; return; }
        if (act === "OPTIONS") { Game_returnState = ST_TITLE; Game_state = ST_OPTIONS; return; }
        if (act === "BACK") {
            Game_state = (Game_returnState === ST_PAUSE) ? ST_PAUSE : ST_TITLE;
            return;
        }
        if (act === "EXIT") { running = false; return; }
        if (act === "QUIT") {
            if (World.loaded) World_free();
            Entities_clear();
            Game_runActive = false;
            Game_score = 0;
            Game_state = ST_TITLE;
            return;
        }
        if (act === "RESUME") { sbDirty = true; ctrlDirty = true; Game_state = ST_PLAY; return; }
        if (act === "RESTART" || act === "RETRY") {
            Game_score = 0;
            Game_runActive = true;
            Save.data.gamesPlayed++;
            Play_sound(SND_MENU);
            Game_startLevel(World.loaded ? World.levelIndex : 0, true);
            return;
        }
        if (act === "NEXT") {
            Game_startLevel(World.levelIndex + 1, false);
            return;
        }
        if (act.indexOf("START:") === 0) {
            i = parseInt(act.substring(6), 10);
            if (isNaN(i)) i = 0;
            Game_score = 0;
            Game_runActive = true;
            Save.data.gamesPlayed++;
            Game_startLevel(i, true);
            return;
        }
    }


    // =========================================================================
    // 52. FRAME PRESENTATION
    // =========================================================================
    function stateUsesWorld() {
        return (Game_state === ST_PLAY || Game_state === ST_PAUSE ||
            Game_state === ST_OPTS_PAUSE || Game_state === ST_MAP ||
            Game_state === ST_DYING || Game_state === ST_DEAD);
    }

    function Game_updateMenuState(dt) {
        GameInput.fireDown = false;
        GameInput.usePressed = false;
        GameInput.turnLeft = false;
        GameInput.turnRight = false;
        GameInput.weaponCycle = 0;
        GameInput.weaponSelect = -1;
        updateShake(dt);
    }

    function drawFrame(dt) {
        Display_beginFrame();

        var inWorld = (World.loaded && stateUsesWorld());
        var act = null;

        if (inWorld) {
            if (Game_state === ST_PLAY || Game_state === ST_DYING) {
                Game_updateWorld(dt);
            } else {
                Game_updateMenuState(dt);
            }

            if (Game_state === ST_MAP) {
                Automap_draw();
            } else {
                Renderer_drawView();
                HUD_drawViewOverlay();
                if (Game_introTimer > 0 && Game_state === ST_PLAY) drawIntroBanner();
                if (Game_state === ST_DYING) drawFadeOverlay(1.0 - Game_dyingTimer / 1.4);
            }
        } else {
            System.fillRect(0, 0, SCREEN_W, VIEW_H, PAL[C_BLACK]);
        }

        // ---------------- hand over to the HUD -------------------------------
        Display_beginHud();

        if (inWorld) {
            HUD_drawStatusBar();
            HUD_drawControls();
            if (Game_state === ST_PAUSE) act = Screen_pause();
            else if (Game_state === ST_OPTS_PAUSE) act = Screen_options(dt);
            else if (Game_state === ST_DEAD) {
                HUD_drawStatusBar();
                act = Screen_death();
            }
        } else {
            System.fillRect(0, 0, SCREEN_W, SCREEN_H, PAL[C_BLACK]);
            if (Game_state === ST_TITLE) act = Screen_title(dt);
            else if (Game_state === ST_SKILL) act = Screen_skill(dt);
            else if (Game_state === ST_LEVELS) act = Screen_levels(dt);
            else if (Game_state === ST_SCORES) act = Screen_scores(dt);
            else if (Game_state === ST_OPTIONS) act = Screen_options(dt);
            else if (Game_state === ST_INTERMISSION) act = Screen_intermission();
            else if (Game_state === ST_VICTORY) act = Screen_victory();
        }

        Display_present();
        return act;
    }

    // =========================================================================
    // 53. MAIN LOOP
    // =========================================================================
    var FRAME_MS = Math.round(1000 / DOOM_FPS);
    var gcTick = 0;

    function Main_run() {
        var last = nowMs();
        var fpsAccum2 = 0, fpsCount = 0;

        while (running) {
            var t0 = nowMs();
            var dt = (t0 - last) / 1000;
            last = t0;
            if (dt > 0.12) dt = 0.12;
            if (dt < 0.004) dt = 0.004;

            Main_iterate(dt);

            // fps readout
            fpsAccum2 += dt;
            fpsCount++;
            if (fpsAccum2 >= 0.5) {
                fpsValue = Math.round(fpsCount / fpsAccum2);
                fpsAccum2 = 0;
                fpsCount = 0;
            }
            if (Game_introTimer > 0) Game_introTimer -= dt;

            var used = nowMs() - t0;
            if (used < FRAME_MS) {
                System.delay(FRAME_MS - used);
            } else {
                // Yield to kernel GC periodically rather than every single overloaded frame
                gcTick++;
                if ((gcTick & 3) === 0) System.delay(1);
            }
        }
        App_shutdown();
    }


    // =========================================================================
    // 54. APPLICATION ENTRY POINT
    // =========================================================================
    function App_init() {
        // 1. display first - it decides the viewport height everything else
        //    is laid out against
        Display_init();

        // 2. core systems
        Entities_init();
        Renderer_initSpriteList();
        HUD_layout();
        Sound.init();

        // 3. persistent settings
        Save.load();
        CFG.renderScale = FM.clamp(CFG.renderScale | 0, 1, 3);
        if (CFG.renderScale < 2) CFG.renderScale = 2; // Optimal 2x fast scaling default on MCU
        Renderer_setup();

        System.fillRect(0, 0, SCREEN_W, SCREEN_H, PAL[C_BLACK]);

        // splash so the user sees something while the level art is built
        drawTextC("KRYONOS DOOM", SCREEN_W >> 1, 130, PAL[C_RED], 4);
        drawTextC("PREPARING RENDERER...", SCREEN_W >> 1, 166, PAL[C_LTGRAY], 1);
        System.delay(60);

        Game_state = ST_TITLE;
        Play_sound(SND_MENU);
    }

    function App_shutdown() {
        World_free();
        Entities_clear();
        Display_close();
        Sound.stop();
        Save.save();
        if (typeof System !== "undefined") {
            if (System.fillScreen) System.fillScreen(PAL[C_BLACK]);
            if (System.exit) { System.exit(); }
        }
    }

    App_init();
    Main_run();
    App_shutdown();

})();
