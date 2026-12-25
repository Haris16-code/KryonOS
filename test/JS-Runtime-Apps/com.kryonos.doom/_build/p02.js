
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
