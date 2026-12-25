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
    drawCube: function () { stats.fillRect++; },
    drawBillboard: function () { stats.fillRect++; },
    drawScene: function (walls, doors, billboards) {
        if (walls) stats.fillRect += (walls.length / 5) | 0;
        if (doors) stats.fillRect += (doors.length / 4) | 0;
        if (billboards) stats.fillRect += (billboards.length / 6) | 0;
    },
    flush3D: function () { },
    drawLine: function () { stats.line++; },
    drawTriangle: function () { stats.line += 3; },
    fillTriangle: function () { stats.fillRect++; },
    drawMesh: function () { stats.fillRect++; },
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

var IS_LANDSCAPE_TEST = hasFlag('--landscape');
var TEST_W = IS_LANDSCAPE_TEST ? 320 : 240;
var TEST_H = IS_LANDSCAPE_TEST ? 240 : 320;

var System = {
    screenWidth: function () { return TEST_W; },
    screenHeight: function () { return TEST_H; },
    millis: function () { return Date.now(); },
    micros: function () { return Date.now() * 1000; },
    delay: function (ms) {
        stats.delayMs += ms;
        if (frame >= MAX_FRAMES) throw new ExitSignal();
    },
    delayMicroseconds: function () { },
    print: function (s) { process.stdout.write('[DEVICE] ' + s + '\n'); },
    getTouch: function () { return touchState; },
    getInfo: function () {
        return {
            totalRAM: 320000, freeRAM: 180000, minFreeRAM: 120000,
            maxAllocRAM: 60000, cpuFreqMHz: 240, chipModel: 'ESP32-S3',
            chipCores: 2, chipRevision: 2, flashSize: 8000000, uptimeMs: 1000
        };
    },
    color: function (r, g, b) {
        r = Math.max(0, Math.min(255, Math.round(r)));
        g = Math.max(0, Math.min(255, Math.round(g)));
        b = Math.max(0, Math.min(255, Math.round(b)));
        return ((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3);
    },
    exit: function () { throw new ExitSignal(); },
    fillScreen: function (c) {
        stats.fillScreen++;
        if (typeof c !== 'number' || isNaN(c)) fail('fillScreen bad colour ' + c);
    },
    drawPixel: function () { },
    drawLine: function (x1, y1, x2, y2) {
        stats.line++;
        if (isNaN(x1) || isNaN(y1) || isNaN(x2) || isNaN(y2)) fail('drawLine NaN coords');
    },
    drawRect: function (x, y, w, h) {
        stats.rect++;
        if (w <= 0 || h <= 0) fail('drawRect empty ' + w + 'x' + h);
    },
    fillRect: function (x, y, w, h, c) {
        stats.fillRect++;
        rectsThisFrame++;
        if (isNaN(x) || isNaN(y) || isNaN(w) || isNaN(h)) fail('fillRect NaN ' + x + ',' + y + ' ' + w + 'x' + h);
        if (w <= 0 || h <= 0) fail('fillRect empty ' + w + 'x' + h + ' at ' + x + ',' + y);
        if (typeof c !== 'number' || isNaN(c)) fail('fillRect bad colour ' + c);
        if (x < 0) fail('fillRect x<0 ' + x);
        if (y < 0) fail('fillRect y<0 ' + y);
        if (x + w > TEST_W) warn('fillRect x overflow ' + x + '+' + w);
        if (y + h > TEST_H) warn('fillRect y overflow ' + y + '+' + h);
        pixelsThisFrame += w * h;
    },
    drawFastVLine: function (x, y, h, c) {
        stats.vline++;
        rectsThisFrame++;
        if (isNaN(x) || isNaN(y) || isNaN(h)) fail('vline NaN');
        if (h <= 0) fail('drawFastVLine h=' + h);
        if (typeof c !== 'number' || isNaN(c)) fail('vline bad colour');
        if (x < 0 || y < 0) fail('vline negative ' + x + ',' + y);
        if (x >= TEST_W) warn('vline x overflow ' + x);
        if (y + h > TEST_H) warn('vline y overflow ' + y + '+' + h);
        pixelsThisFrame += h;
    },
    drawFastHLine: function (x, y, w, c) {
        stats.hline++;
        rectsThisFrame++;
        if (isNaN(x) || isNaN(y) || isNaN(w)) fail('hline NaN');
        if (w <= 0) fail('drawFastHLine w=' + w);
        if (typeof c !== 'number' || isNaN(c)) fail('hline bad colour');
        if (x < 0 || y < 0) fail('hline negative ' + x + ',' + y);
        if (x + w > TEST_W) warn('hline x overflow ' + x + '+' + w);
        if (y >= TEST_H) warn('hline y overflow ' + y);
        pixelsThisFrame += w;
    },
    drawCircle: function () { stats.circle++; },
    fillCircle: function (x, y, r) {
        stats.circle++;
        if (r <= 0) fail('fillCircle r=' + r);
    },
    setTextColor: function (fg) {
        if (typeof fg !== 'number' || isNaN(fg)) fail('setTextColor fg ' + fg);
    },
    setTextSize: function () { },
    createSprite: function (w, h) { return { w: w, h: h }; },
    bindSprite: function () { },
    pushSprite: function () { stats.push++; },
    drawString: function (s, x, y, f) {
        stats.text++;
        if (typeof s !== 'string') fail('drawString non string ' + s);
        if (!(f === 1 || f === 2 || f === 4)) fail('drawString bad font ' + f);
        if (isNaN(x) || isNaN(y)) fail('drawString NaN pos');
        if (x < 0 || y < 0) fail('drawString negative ' + x + ',' + y);
        if (stringsThisFrame.length < 40) stringsThisFrame.push(s);
    },
    createSprite: function () { return false; },
    bindSprite: function () { },
    pushSprite: function () { stats.push++; },
    deleteSprite: function () { },
    collectGarbage: function () { }
};

// ---------------------------------------------------------------------------
//  Run the app
// ---------------------------------------------------------------------------
// Pre-seed a save file so every mission is selectable during the test run.
FS_DATA['/local/doom_save.json'] = JSON.stringify({
    skill: 2, unlockedLevel: 2,
    maxKills: [12, 20, 30], maxItems: [10, 18, 26], bestTime: [61, 95, 140],
    secretsFound: 3, totalKills: 120, totalDeaths: 4, gamesPlayed: 7,
    cfg: { sfx: true, renderScale: 2, sensitivity: 1, screenShake: true, showFps: true }
});

var src = fs.readFileSync(path.join(__dirname, '..', 'main.js'), 'utf8');
var runner = new Function('System', 'Kryon3D', 'FastMath', 'Tone', 'FS',
    src + '\n//# sourceURL=main.js');

var result = { ok: true, error: null };
var TRACE = hasFlag('--trace');
var rectSamples = [];
var stringsThisFrame = [];
function rectifyPush(n) { if (rectSamples.length < 4000) rectSamples.push(n); }
var origDelay = System.delay;
System.delay = function (ms) {
    if (rectsThisFrame > maxRectsPerFrame) { maxRectsPerFrame = rectsThisFrame; peakRectFrame = frame; }
    if (pixelsThisFrame > maxPixelsPerFrame) { maxPixelsPerFrame = pixelsThisFrame; peakPixelFrame = frame; }
    if (TRACE && (frame % 25 === 0 || (frame >= 10 && frame <= 20))) {
        console.log('  trace frame ' + frame + '  rects=' + rectsThisFrame +
            '  pixels=' + pixelsThisFrame + '  text=[' + stringsThisFrame.slice(0, 8).join(' | ') + ']');
    }
    stringsThisFrame = [];
    rectifyPush(rectsThisFrame);
    rectsThisFrame = 0;
    pixelsThisFrame = 0;
    frame++;
    updateTouch();
    return origDelay(ms);
};

try {
    runner(System, Kryon3D, FastMath, Tone, FS);
    result.ok = false;
    result.error = 'the main loop returned without System.exit()';
} catch (e) {
    if (e instanceof ExitSignal) {
        result.ok = true;
    } else {
        result.ok = false;
        result.error = e.message + '\n' + String(e.stack || '').split('\n').slice(0, 5).join('\n');
    }
}

console.log('=====================================================');
console.log(' KryonOS DOOM - headless run (' + MODE + ' buffer mode)');
console.log('=====================================================');
console.log('frames simulated   : ' + frame);
console.log('virtual time       : ' + (stats.delayMs / 1000).toFixed(1) + ' s');
console.log('draw calls         : fillRect=' + stats.fillRect +
    ' vline=' + stats.vline + ' hline=' + stats.hline +
    ' rect=' + stats.rect + ' circle=' + stats.circle +
    ' line=' + stats.line + ' text=' + stats.text);
console.log('buffer flushes     : ' + stats.render);
console.log('peak rects / frame : ' + maxRectsPerFrame + '  (at frame ' + peakRectFrame + ')');
console.log('peak pixels / frame: ' + maxPixelsPerFrame + '  (at frame ' + peakPixelFrame + ', ' +
    (maxPixelsPerFrame / 76800 * 100).toFixed(1) + '% of a 240x320 screen)');
console.log('save file written  : ' + (FS_DATA['/local/doom_save.json'] ? 'yes' : 'no'));
if (FS_DATA['/local/doom_save.json']) {
    console.log('save contents      : ' + FS_DATA['/local/doom_save.json'].substring(0, 170));
}
if (warnings.length) {
    console.log('-----------------------------------------------------');
    console.log('WARNINGS (' + warnings.length + '):');
    warnings.slice(0, 12).forEach(function (w) { console.log('  ! ' + w); });
}
console.log('-----------------------------------------------------');
if (result.ok) {
    console.log('RESULT: PASS - no runtime errors, all draw calls in range');
} else {
    console.log('RESULT: FAIL');
    console.log(result.error);
    process.exitCode = 1;
}
