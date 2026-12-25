// ============================================================================
//  KryonOS DOOM - headless validation harness
//  Stubs the KryonOS JS runtime so main.js can be executed under Node.js with
//  a scripted touch input. Every draw call is validated for bounds errors.
//
//  Usage:  node test.js [--direct] [--view160] [--frames=900]
// ============================================================================
var fs = require('fs');
var path = require('path');

var args = process.argv.slice(2);
function hasFlag(f) { return args.indexOf(f) >= 0; }
function argVal(f, dflt) {
    for (var i = 0; i < args.length; i++) {
        if (args[i].indexOf(f) === 0) return args[i].substring(f.length);
    }
    return dflt;
}

var MAX_FRAMES = parseInt(argVal('--frames=', '900'), 10);
var MODE = hasFlag('--direct') ? 'direct' : (hasFlag('--view160') ? 'view160' : 'full');

var stats = {
    fillRect: 0, fillScreen: 0, text: 0, vline: 0, hline: 0, circle: 0,
    rect: 0, line: 0, render: 0, push: 0, delayMs: 0
};
var warnings = [];
var frame = 0;
var maxRectsPerFrame = 0;
var peakRectFrame = -1;
var peakPixelFrame = -1;
var rectsThisFrame = 0;
var pixelsThisFrame = 0;
var maxPixelsPerFrame = 0;

function warn(msg) {
    if (warnings.length < 60) warnings.push('frame ' + frame + ': ' + msg);
}
function fail(msg) {
    throw new Error('frame ' + frame + ': ' + msg);
}

// ---------------------------------------------------------------------------
//  Touch script (title -> level select -> E1M1 -> walk, shoot, doors, map)
// ---------------------------------------------------------------------------
var script = [];
function press(f, x, y) { script.push({ f: f, x: x, y: y, t: true }); }
function release(f) { script.push({ f: f, x: 0, y: 0, t: false }); }
function tap(f, x, y) { press(f, x, y); release(f + 1); }
function stick(f, x0, y0, x1, y1, frames) {
    for (var i = 0; i <= frames; i++) {
        var t = i / frames;
        press(f + i, Math.round(x0 + (x1 - x0) * t), Math.round(y0 + (y1 - y0) * t));
    }
    release(f + frames + 1);
}

tap(4, 120, 173);            // NEW GAME
tap(12, 120, 86);            // E1M1
for (var k = 0; k < 8; k++) play(40 + k * 60);

// pause -> quit to title
tap(600, 220, 303);          // MENU
tap(608, 120, 229);          // QUIT TO TITLE

// E1M2
tap(616, 120, 173);          // NEW GAME
tap(624, 120, 146);          // E1M2
for (var k2 = 0; k2 < 8; k2++) play(640 + k2 * 60);

// pause -> options -> back -> resume -> quit
tap(1120, 220, 303);         // MENU
tap(1128, 120, 154);         // OPTIONS
tap(1140, 116, 295);         // BACK
tap(1150, 120, 116);         // RESUME
tap(1160, 220, 303);         // MENU
tap(1168, 120, 229);         // QUIT TO TITLE

// E1M3
tap(1176, 120, 173);         // NEW GAME
tap(1184, 120, 206);         // E1M3
for (var k3 = 0; k3 < 10; k3++) play(1200 + k3 * 60);

// map, then restart, then quit
tap(1800, 175, 303);         // MAP
tap(1810, 175, 303);         // MAP off
tap(1820, 220, 303);         // MENU
tap(1828, 120, 192);         // RESTART LEVEL
for (var k4 = 0; k4 < 6; k4++) play(1840 + k4 * 60);

function play(f) {
    stick(f, 80, 190, 80, 150, 18);
    tap(f + 22, 120, 285);                 // FIRE
    tap(f + 25, 120, 285);
    stick(f + 28, 70, 160, 30, 160, 6);    // strafe
    tap(f + 32, 175, 268);                 // USE
    tap(f + 34, 220, 268);                 // WPN
    tap(f + 36, 120, 218);                 // TRY AGAIN (if dead) / harmless
    stick(f + 40, 80, 150, 80, 190, 14);   // back up
    tap(f + 56, 175, 303);                 // MAP on
    tap(f + 58, 175, 303);                 // MAP off
}

var touchState = { x: 0, y: 0, touched: false };
function updateTouch() {
    for (var i = 0; i < script.length; i++) {
        if (script[i].f === frame) {
            touchState.x = script[i].x;
            touchState.y = script[i].y;
            touchState.touched = script[i].t;
            return;
        }
    }
    touchState.touched = false;
}

// ---------------------------------------------------------------------------
//  Runtime stubs
// ---------------------------------------------------------------------------
function ExitSignal() { }
var started = Date.now();

var Kryon3D = {
    begin: function (w, h, d) {
        if (MODE === 'direct') return false;
        if (MODE === 'view160') return (w === 240 && h === 208) ? false : true;
        return true;
    },
    clear: function () { },
    setViewport: function () { },
    setCamera: function () { },
    setLight: function () { },
    setFog: function () { },
    directDraw: function () { },
    render: function () { stats.render++; },
    flush: function () { stats.render++; },
    end: function () { }
};

var FastMath = {
    PI: Math.PI, TWO_PI: Math.PI * 2,
    sin: Math.sin, cos: Math.cos, tan: Math.tan,
    atan2: Math.atan2, sqrt: Math.sqrt,
    random: Math.random,
    randomRange: function (a, b) { return a + Math.random() * (b - a); },
    clamp: function (v, lo, hi) { return v < lo ? lo : (v > hi ? hi : v); },
    lerp: function (a, b, t) { return a + (b - a) * t; },
    hypot: function (a, b) { return Math.sqrt(a * a + b * b); }
};

var Tone = { begin: function () { }, play: function () { }, stop: function () { } };

var FS_DATA = {};
var FS = {
    exists: function (p) { return !!FS_DATA[p]; },
    readTextFile: function (p) { return FS_DATA[p] || null; },
    writeTextFile: function (p, c) { FS_DATA[p] = c; return true; }
};
